#include "workspace_screen.hpp"

#include "ui/frame/layout_store.hpp"

#include <QAbstractItemView>
#include <QAbstractScrollArea>
#include <QApplication>
#include <QCache>
#include <QCheckBox>
#include <QComboBox>
#include <QEventLoop>
#include <QFileDialog>
#include <QFileInfo>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QImage>
#include <QImageReader>
#include <QKeyEvent>
#include <QLabel>
#include <QLineEdit>
#include <QMetaObject>
#include <QMouseEvent>
#include <QPainter>
#include <QPixmap>
#include <QProgressBar>
#include <QPushButton>
#include <QResizeEvent>
#include <QScrollBar>
#include <QSet>
#include <QSlider>
#include <QSpinBox>
#include <QSplitter>
#include <QTabWidget>
#include <QTableWidget>
#include <QThreadPool>
#include <QVBoxLayout>

#include <algorithm>
#include <atomic>
#include <memory>

namespace rp::dashboard::stitch {
namespace {

constexpr int kCellW = 78;
constexpr int kCellH = 100;
constexpr int kThumbCache = 384;
constexpr int kPreviewCache = 24;
constexpr int kThumbW = 66;
constexpr int kThumbH = 70;

QImage decode_scaled(const QString& path, const QSize& bound) {
    QImageReader reader(path);
    reader.setAutoTransform(true);
    const QSize stored = reader.size();
    if (stored.isValid() && bound.isValid() &&
        (stored.width() > bound.width() || stored.height() > bound.height())) {
        reader.setScaledSize(stored.scaled(bound, Qt::KeepAspectRatio).expandedTo(QSize(1, 1)));
    }
    return reader.read();
}

}  // namespace

class PanLabelerFilmstrip : public QAbstractScrollArea {
  public:
    explicit PanLabelerFilmstrip(PanLabelerWidget* owner)
        : QAbstractScrollArea(owner), owner_(owner), thumbs_(kThumbCache) {
        setMinimumHeight(118);
        setFocusPolicy(Qt::StrongFocus);
        setHorizontalScrollBarPolicy(Qt::ScrollBarAsNeeded);
        setVerticalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
        viewport()->setAutoFillBackground(false);
        pool_.setMaxThreadCount(2);
    }

    ~PanLabelerFilmstrip() override {
        generation_.fetch_add(1);
        pool_.clear();
        pool_.waitForDone();
    }

    void reload() {
        generation_.fetch_add(1);
        pending_.clear();
        failed_.clear();
        thumbs_.clear();
        painted_.clear();
        decode_requests_ = 0;
        sync_page_to_current();
        update_scroll_range();
        horizontalScrollBar()->setValue(0);
        viewport()->update();
        request_visible();
    }

    void refresh_marks() { viewport()->update(); }

    void set_paged(bool paged, int page_size) {
        paged_ = paged;
        page_size_ = std::clamp(page_size, 1, 10000);
        sync_page_to_current();
        update_scroll_range();
        horizontalScrollBar()->setValue(0);
        viewport()->update();
        request_visible();
    }

    bool paged() const { return paged_; }
    int page_size() const { return page_size_; }
    int page_start() const { return paged_ ? page_start_ : 0; }
    int page_end() const {
        const int n = owner_ ? static_cast<int>(owner_->session().frames.size()) : 0;
        if (!paged_) return n;
        return std::min(n, page_start_ + page_size_);
    }

    void step_page(int direction) {
        if (!paged_ || !owner_) return;
        const int n = static_cast<int>(owner_->session().frames.size());
        if (n <= 0) return;
        const int next = std::clamp(page_start_ + direction * page_size_, 0,
                                    std::max(0, ((n - 1) / page_size_) * page_size_));
        if (next == page_start_) return;
        page_start_ = next;
        update_scroll_range();
        horizontalScrollBar()->setValue(0);
        owner_->jump_to(page_start_);
    }

    void ensure_visible(int idx) {
        if (paged_) {
            const int start = (std::max(0, idx) / page_size_) * page_size_;
            if (start != page_start_) {
                page_start_ = start;
                update_scroll_range();
                horizontalScrollBar()->setValue(0);
            }
        }
        const int local = idx - page_start();
        const int x = 8 + local * kCellW;
        const int view_w = viewport()->width();
        const int left = horizontalScrollBar()->value();
        if (x < left) horizontalScrollBar()->setValue(std::max(0, x - 8));
        else if (x + kCellW > left + view_w)
            horizontalScrollBar()->setValue(x + kCellW - view_w + 8);
    }

    std::vector<int> painted_indices() const { return painted_; }
    int decode_requests() const { return decode_requests_; }

  protected:
    void resizeEvent(QResizeEvent* event) override {
        QAbstractScrollArea::resizeEvent(event);
        update_scroll_range();
        request_visible();
    }

    void scrollContentsBy(int, int) override {
        generation_.fetch_add(1);
        pending_.clear();
        viewport()->update();
        request_visible();
    }

    void paintEvent(QPaintEvent*) override {
        QPainter p(viewport());
        p.fillRect(viewport()->rect(), QColor(18, 18, 22));
        painted_.clear();
        if (!owner_) return;
        const auto& s = owner_->session();
        const int n = static_cast<int>(s.frames.size());
        if (n <= 0) return;
        const int origin = page_start();
        const int limit = page_end();
        const int scroll = horizontalScrollBar()->value();
        const int view_w = viewport()->width();
        int first = origin + std::max(0, (scroll - 8) / kCellW);
        int last = origin + (scroll + view_w - 8) / kCellW + 1;
        first = std::max(origin, first);
        last = std::min(limit - 1, last);
        for (int i = first; i <= last; ++i) {
            painted_.push_back(i);
            const int local = i - origin;
            const QRect cell(8 + local * kCellW - scroll, 8, 70, kCellH);
            if (const QPixmap* hit = thumbs_.object(i)) {
                const QPixmap scaled =
                    hit->scaled(cell.width() - 4, kThumbH, Qt::KeepAspectRatio, Qt::FastTransformation);
                const int x = cell.left() + 2 + (cell.width() - 4 - scaled.width()) / 2;
                p.drawPixmap(x, cell.top() + 2, scaled);
            } else {
                p.fillRect(cell.adjusted(2, 2, -2, -28), QColor(36, 36, 44));
                request_thumb(i);
            }
            p.setPen(i == s.current_idx ? QColor(250, 204, 21) : QColor(200, 200, 210));
            p.drawRect(cell);
            p.drawText(cell.adjusted(2, 74, -2, -14), Qt::AlignCenter, QString::number(i));
            p.drawText(cell.adjusted(1, 88, -1, -1), Qt::AlignCenter,
                       QString::fromStdString(s.frames[static_cast<size_t>(i)].filename).right(10));
            for (const auto& pan : s.pans) {
                if (i >= pan.start_idx && i <= pan.end_idx) {
                    p.fillRect(QRect(cell.left(), cell.bottom() - 6, cell.width(), 5),
                               pan.axis == "vertical" ? QColor(56, 189, 248) : QColor(74, 222, 128));
                }
            }
            for (const auto& sug : s.suggestions) {
                if (i >= sug.start_idx && i <= sug.end_idx) {
                    p.fillRect(QRect(cell.left(), cell.top(), cell.width(), 4), QColor(251, 146, 60));
                }
            }
            const bool cut = std::any_of(s.cuts.begin(), s.cuts.end(),
                                         [&](const PanCutMark& c) { return c.after_idx == i; });
            if (cut) {
                p.setPen(QPen(QColor(239, 68, 68), 3));
                p.drawLine(cell.right() + 4, 6, cell.right() + 4, viewport()->height() - 6);
            }
        }
    }

    void mousePressEvent(QMouseEvent* event) override {
        if (!owner_) return;
        const int local =
            (static_cast<int>(event->position().x()) + horizontalScrollBar()->value() - 8) / kCellW;
        owner_->jump_to(page_start() + local);
    }

  private:
    void sync_page_to_current() {
        if (!paged_ || !owner_ || owner_->session().frames.empty()) {
            page_start_ = 0;
            return;
        }
        const int idx = owner_->session().current_idx;
        page_start_ = (std::max(0, idx) / page_size_) * page_size_;
    }

    void update_scroll_range() {
        const int origin = page_start();
        const int count = std::max(0, page_end() - origin);
        const int content = std::max(0, count * kCellW + 16);
        const int view = std::max(1, viewport()->width());
        horizontalScrollBar()->setRange(0, std::max(0, content - view));
        horizontalScrollBar()->setPageStep(view);
        horizontalScrollBar()->setSingleStep(kCellW);
    }

    void request_visible() {
        if (!owner_) return;
        const int origin = page_start();
        const int limit = page_end();
        if (limit <= origin) return;
        const int scroll = horizontalScrollBar()->value();
        const int view_w = viewport()->width();
        int first = origin + std::max(0, (scroll - 8) / kCellW - 2);
        int last = origin + (scroll + view_w - 8) / kCellW + 3;
        first = std::max(origin, first);
        last = std::min(limit - 1, last);
        for (int i = first; i <= last; ++i) request_thumb(i);
    }

    void request_thumb(int idx) {
        if (!owner_ || thumbs_.object(idx) || pending_.contains(idx) || failed_.contains(idx)) return;
        const auto& frames = owner_->session().frames;
        if (idx < 0 || idx >= static_cast<int>(frames.size())) return;
        pending_.insert(idx);
        ++decode_requests_;
        const QString path = QString::fromStdString(frames[static_cast<size_t>(idx)].path);
        const int gen = generation_.load();
        pool_.start([this, idx, path, gen] {
            const QImage image = decode_scaled(path, QSize(kThumbW, kThumbH));
            QMetaObject::invokeMethod(
                this,
                [this, idx, image, gen] {
                    if (gen != generation_.load()) return;
                    pending_.remove(idx);
                    if (!image.isNull()) thumbs_.insert(idx, new QPixmap(QPixmap::fromImage(image)));
                    else failed_.insert(idx);
                    viewport()->update();
                },
                Qt::QueuedConnection);
        });
    }

    PanLabelerWidget* owner_{nullptr};
    QCache<int, QPixmap> thumbs_;
    QSet<int> pending_;
    QSet<int> failed_;
    QThreadPool pool_;
    std::atomic<int> generation_{0};
    std::vector<int> painted_;
    int decode_requests_{0};
    bool paged_{false};
    int page_size_{64};
    int page_start_{0};
};

class PanLabelerPreviewBank : public QObject {
  public:
    explicit PanLabelerPreviewBank(PanLabelerWidget* owner)
        : QObject(owner), owner_(owner), cache_(kPreviewCache) {
        pool_.setMaxThreadCount(2);
    }

    ~PanLabelerPreviewBank() override {
        generation_.fetch_add(1);
        pool_.clear();
        pool_.waitForDone();
    }

    void reset() {
        generation_.fetch_add(1);
        pending_.clear();
        cache_.clear();
    }

    const QImage* cached(const QString& key) { return cache_.object(key); }

    void request(int idx, const QString& path, const QSize& bound) {
        const QString key = key_for(path, bound);
        if (cache_.object(key) || pending_.contains(key)) return;
        pending_.insert(key);
        const int gen = generation_.load();
        pool_.start([this, idx, path, bound, key, gen] {
            const QImage image = decode_scaled(path, bound);
            QMetaObject::invokeMethod(
                this,
                [this, idx, image, key, gen] {
                    if (gen != generation_.load()) return;
                    pending_.remove(key);
                    if (!image.isNull()) cache_.insert(key, new QImage(image));
                    if (owner_ && !image.isNull())
                        owner_->jump_to(owner_->session().current_idx);
                },
                Qt::QueuedConnection);
        });
    }

    static QString key_for(const QString& path, const QSize& bound) {
        return QString("%1x%2|%3").arg(bound.width()).arg(bound.height()).arg(path);
    }

  private:
    PanLabelerWidget* owner_{nullptr};
    QCache<QString, QImage> cache_;
    QSet<QString> pending_;
    QThreadPool pool_;
    std::atomic<int> generation_{0};
};

namespace {

PanLabelerFilmstrip* film_of(QWidget* widget) {
    return static_cast<PanLabelerFilmstrip*>(widget);
}

PanLabelerPreviewBank* bank_of(QObject* object) {
    return static_cast<PanLabelerPreviewBank*>(object);
}

QPushButton* make_btn(QWidget* parent, const QString& text, const QString& name) {
    auto* btn = new QPushButton(text, parent);
    btn->setObjectName(name);
    return btn;
}

}  // namespace

PanLabelerWidget::PanLabelerWidget(QWidget* parent) : QWidget(parent) {
    setObjectName("panLabeler");
    setFocusPolicy(Qt::StrongFocus);
    pool_ = new QThreadPool(this);
    pool_->setMaxThreadCount(1);
    preview_bank_ = new PanLabelerPreviewBank(this);
    auto* root = new QVBoxLayout(this);

    auto* load = new QHBoxLayout();
    folder_edit_ = new QLineEdit(this);
    folder_edit_->setObjectName("panLabelerFolder");
    folder_edit_->setPlaceholderText("Extracted frames directory (top-level PNGs)");
    auto* browse = new QPushButton("Browse…", this);
    start_spin_ = new QSpinBox(this);
    end_spin_ = new QSpinBox(this);
    start_spin_->setRange(0, 1000000);
    end_spin_->setRange(-1, 1000000);
    end_spin_->setValue(-1);
    end_spin_->setSpecialValueText("last");
    auto* load_btn = new QPushButton("Load frames", this);
    load_btn->setObjectName("panLabelerLoad");
    auto* sug_btn = new QPushButton("Load candidate suggestions", this);
    cancel_btn_ = new QPushButton("Cancel", this);
    cancel_btn_->setObjectName("panLabelerCancel");
    cancel_btn_->setEnabled(false);
    load->addWidget(folder_edit_, 1);
    load->addWidget(browse);
    load->addWidget(new QLabel("Slice", this));
    load->addWidget(start_spin_);
    load->addWidget(end_spin_);
    load->addWidget(load_btn);
    load->addWidget(sug_btn);
    load->addWidget(cancel_btn_);
    root->addLayout(load);

    progress_ = new QProgressBar(this);
    progress_->setObjectName("panLabelerProgress");
    progress_->setRange(0, 0);
    progress_->setTextVisible(true);
    progress_->hide();
    root->addWidget(progress_);

    auto* save_row = new QHBoxLayout();
    export_dir_edit_ = new QLineEdit(QString::fromStdString(pan_labeler_default_dir()), this);
    export_dir_edit_->setObjectName("panLabelerExportDir");
    auto* save_btn = new QPushButton("Save JSON", this);
    save_btn->setObjectName("panLabelerSave");
    auto* load_json_btn = new QPushButton("Load JSON", this);
    save_row->addWidget(new QLabel("Export dir", this));
    save_row->addWidget(export_dir_edit_, 1);
    save_row->addWidget(save_btn);
    save_row->addWidget(load_json_btn);
    root->addLayout(save_row);

    auto* tools = new QHBoxLayout();
    auto* prev_btn = make_btn(this, "Prev (A)", "panLabelerPrev");
    auto* next_btn = make_btn(this, "Next (D)", "panLabelerNext");
    auto* prev_cut = make_btn(this, "Prev Cut", "panLabelerPrevCut");
    auto* next_cut = make_btn(this, "Next Cut", "panLabelerNextCut");
    auto* cut_btn = make_btn(this, "Toggle Cut (C)", "panLabelerToggleCut");
    auto* start_btn = make_btn(this, "Set Start ([)", "panLabelerSetStart");
    auto* end_btn = make_btn(this, "Set End (])", "panLabelerSetEnd");
    auto* vert_btn = make_btn(this, "Commit Vertical (V)", "panLabelerCommitV");
    auto* horiz_btn = make_btn(this, "Commit Horizontal (H)", "panLabelerCommitH");
    side_by_side_chk_ = new QCheckBox("Side-by-side", this);
    side_by_side_chk_->setObjectName("panLabelerSideBySide");
    side_by_side_chk_->setChecked(true);
    tools->addWidget(prev_btn);
    tools->addWidget(next_btn);
    tools->addWidget(prev_cut);
    tools->addWidget(next_cut);
    tools->addWidget(cut_btn);
    tools->addWidget(start_btn);
    tools->addWidget(end_btn);
    tools->addWidget(vert_btn);
    tools->addWidget(horiz_btn);
    tools->addWidget(side_by_side_chk_);
    tools->addStretch(1);
    root->addLayout(tools);

    auto* split = new QSplitter(Qt::Horizontal, this);
    auto* preview_box = new QWidget(split);
    auto* preview_layout = new QHBoxLayout(preview_box);
    preview_layout->setContentsMargins(0, 0, 0, 0);
    preview_ = new QLabel("Load a frames folder to label pans and cuts.", preview_box);
    preview_->setObjectName("panLabelerPreview");
    preview_->setAlignment(Qt::AlignCenter);
    preview_->setMinimumSize(240, 240);
    preview_->setStyleSheet("border: 1px solid rgba(255,255,255,0.12); background: rgba(0,0,0,0.25);");
    preview_next_ = new QLabel(preview_box);
    preview_next_->setObjectName("panLabelerPreviewNext");
    preview_next_->setAlignment(Qt::AlignCenter);
    preview_next_->setMinimumSize(240, 240);
    preview_next_->setStyleSheet(
        "border: 1px solid rgba(255,255,255,0.12); background: rgba(0,0,0,0.25);");
    preview_layout->addWidget(preview_, 1);
    preview_layout->addWidget(preview_next_, 1);
    split->addWidget(preview_box);

    auto* side = new QWidget(split);
    auto* side_l = new QVBoxLayout(side);
    marks_table_ = new QTableWidget(0, 4, side);
    marks_table_->setObjectName("panLabelerList");
    marks_table_->setHorizontalHeaderLabels({"Kind", "Start", "End", "Axis"});
    marks_table_->verticalHeader()->setVisible(false);
    marks_table_->setSelectionBehavior(QAbstractItemView::SelectRows);
    marks_table_->horizontalHeader()->setStretchLastSection(true);
    side_l->addWidget(marks_table_, 1);
    auto* sug_row = new QHBoxLayout();
    auto* accept_btn = new QPushButton("Accept suggestion", side);
    auto* trim_btn = new QPushButton("Trim suggestion", side);
    auto* reject_btn = new QPushButton("Reject suggestion", side);
    auto* del_btn = new QPushButton("Delete selected", side);
    sug_row->addWidget(accept_btn);
    sug_row->addWidget(trim_btn);
    sug_row->addWidget(reject_btn);
    sug_row->addWidget(del_btn);
    side_l->addLayout(sug_row);
    split->addWidget(side);
    split->setStretchFactor(0, 3);
    split->setStretchFactor(1, 2);
    root->addWidget(split, 1);

    auto* scrub_row = new QHBoxLayout();
    frame_label_ = new QLabel("frame 0 / 0", this);
    frame_label_->setObjectName("panLabelerFrameLabel");
    span_label_ = new QLabel("span —", this);
    span_label_->setObjectName("panLabelerSpanLabel");
    scrubber_ = new QSlider(Qt::Horizontal, this);
    scrubber_->setObjectName("panLabelerScrubber");
    scrubber_->setRange(0, 0);
    scrub_row->addWidget(frame_label_);
    scrub_row->addWidget(scrubber_, 1);
    scrub_row->addWidget(span_label_);
    root->addLayout(scrub_row);

    auto* film_row = new QHBoxLayout();
    film_mode_combo_ = new QComboBox(this);
    film_mode_combo_->setObjectName("panLabelerFilmMode");
    film_mode_combo_->addItem("Continuous strip", "continuous");
    film_mode_combo_->addItem("N frames", "paged");
    film_page_spin_ = new QSpinBox(this);
    film_page_spin_->setObjectName("panLabelerPageSize");
    film_page_spin_->setRange(1, 10000);
    film_page_spin_->setValue(64);
    film_page_spin_->setPrefix("N ");
    film_prev_page_ = make_btn(this, "Prev page", "panLabelerPrevPage");
    film_next_page_ = make_btn(this, "Next page", "panLabelerNextPage");
    film_page_label_ = new QLabel("strip", this);
    film_page_label_->setObjectName("panLabelerPageLabel");
    film_row->addWidget(new QLabel("Filmstrip", this));
    film_row->addWidget(film_mode_combo_);
    film_row->addWidget(film_page_spin_);
    film_row->addWidget(film_prev_page_);
    film_row->addWidget(film_next_page_);
    film_row->addWidget(film_page_label_);
    film_row->addStretch(1);
    root->addLayout(film_row);

    filmstrip_ = new PanLabelerFilmstrip(this);
    filmstrip_->setObjectName("panLabelerFilmstrip");
    filmstrip_->setFixedHeight(132);
    root->addWidget(filmstrip_);

    status_ = new QLabel(
        "Keys: ←/→ or A/D frame · C cut · [ ] span · V/H commit · Del remove. Export is anonymized.",
        this);
    status_->setObjectName("panLabelerStatus");
    status_->setWordWrap(true);
    root->addWidget(status_);

    connect(browse, &QPushButton::clicked, this, &PanLabelerWidget::browse_folder);
    connect(load_btn, &QPushButton::clicked, this, &PanLabelerWidget::load_folder);
    connect(sug_btn, &QPushButton::clicked, this, &PanLabelerWidget::load_suggestions);
    connect(save_btn, &QPushButton::clicked, this, &PanLabelerWidget::save_labels);
    connect(load_json_btn, &QPushButton::clicked, this, &PanLabelerWidget::load_labels);
    connect(cancel_btn_, &QPushButton::clicked, this, &PanLabelerWidget::cancel_work);
    connect(prev_btn, &QPushButton::clicked, this, [this] { jump_to(session_.current_idx - 1); });
    connect(next_btn, &QPushButton::clicked, this, [this] { jump_to(session_.current_idx + 1); });
    connect(prev_cut, &QPushButton::clicked, this, [this] { step_cut(-1); });
    connect(next_cut, &QPushButton::clicked, this, [this] { step_cut(1); });
    connect(cut_btn, &QPushButton::clicked, this, &PanLabelerWidget::toggle_cut);
    connect(start_btn, &QPushButton::clicked, this, &PanLabelerWidget::set_span_start);
    connect(end_btn, &QPushButton::clicked, this, &PanLabelerWidget::set_span_end);
    connect(vert_btn, &QPushButton::clicked, this, [this] { commit_axis("vertical"); });
    connect(horiz_btn, &QPushButton::clicked, this, [this] { commit_axis("horizontal"); });
    connect(side_by_side_chk_, &QCheckBox::toggled, this, &PanLabelerWidget::set_side_by_side);
    connect(film_mode_combo_, &QComboBox::currentIndexChanged, this, [this](int) {
        set_filmstrip_paged(film_mode_combo_->currentData().toString() == "paged");
    });
    connect(film_page_spin_, &QSpinBox::valueChanged, this, &PanLabelerWidget::set_filmstrip_page_size);
    connect(film_prev_page_, &QPushButton::clicked, this, [this] { step_filmstrip_page(-1); });
    connect(film_next_page_, &QPushButton::clicked, this, [this] { step_filmstrip_page(1); });
    const QString saved_mode = rp::dashboard::common::LayoutStore::load_filter_string(
        "stitch-workspace", "pan_labeler_film_mode", "continuous");
    filmstrip_page_size_ = std::clamp(
        rp::dashboard::common::LayoutStore::load_filter_int("stitch-workspace",
                                                            "pan_labeler_page_size", 64),
        1, 10000);
    filmstrip_paged_ = saved_mode == "paged";
    apply_filmstrip_settings();
    connect(scrubber_, &QSlider::valueChanged, this, [this](int value) {
        if (!syncing_scrubber_) jump_to(value);
    });
    connect(accept_btn, &QPushButton::clicked, this, [this] { accept_selected_suggestion(); });
    connect(trim_btn, &QPushButton::clicked, this, [this] { trim_selected_suggestion(); });
    connect(reject_btn, &QPushButton::clicked, this, [this] { reject_selected_suggestion(); });
    connect(del_btn, &QPushButton::clicked, this, [this] { delete_selected(); });
    connect(marks_table_, &QTableWidget::cellClicked, this, [this](int row, int) {
        if (row >= 0 && row < marks_table_->rowCount()) {
            selected_cut_after_ = marks_table_->item(row, 1)->text().toInt();
            selected_pan_start_ = marks_table_->item(row, 1)->text().toInt();
            selected_pan_end_ = marks_table_->item(row, 2)->text().toInt();
        }
        jump_from_row(row);
    });
    connect(marks_table_, &QTableWidget::cellChanged, this, [this](int row, int) {
        apply_inline_edit(row);
    });
}

PanLabelerWidget::~PanLabelerWidget() {
    cancel_.store(true);
    ++work_generation_;
    if (pool_) {
        pool_->clear();
        pool_->waitForDone();
    }
}

bool PanLabelerWidget::load_folder_path(const QString& folder, int start_idx, int end_idx) {
    folder_edit_->setText(folder);
    start_spin_->setValue(start_idx);
    end_spin_->setValue(end_idx);
    load_folder();
    wait_until_idle();
    return !session_.frames.empty();
}

bool PanLabelerWidget::save_to_dir(const QString& dir) {
    export_dir_edit_->setText(dir);
    save_labels();
    wait_until_idle();
    return status_->text().contains("Saved");
}

bool PanLabelerWidget::load_suggestions_path(const QString& path) {
    std::string error;
    if (!pan_labeler_load_suggestions(session_, path.toStdString(), &error)) {
        set_status(QString::fromStdString(error.empty() ? "suggestion load failed" : error));
        return false;
    }
    refresh_all();
    return true;
}

void PanLabelerWidget::browse_folder() {
    const QString dir = QFileDialog::getExistingDirectory(this, "Frames folder", folder_edit_->text());
    if (!dir.isEmpty()) folder_edit_->setText(dir);
}

void PanLabelerWidget::load_folder() {
    if (busy_) return;
    cancel_.store(false);
    const int gen = ++work_generation_;
    const std::string folder = folder_edit_->text().toStdString();
    std::optional<int> start = start_spin_->value();
    std::optional<int> end;
    if (end_spin_->value() >= 0) end = end_spin_->value();
    set_busy(true, "Scanning…");
    pool_->start([this, folder, start, end, gen] {
        if (cancel_.load() || gen != work_generation_) return;
        PanLabelSession loaded;
        std::string error;
        const bool ok = pan_labeler_load_folder(loaded, folder, start, end, &error);
        QMetaObject::invokeMethod(
            this,
            [this, gen, ok, loaded = std::move(loaded), error]() mutable {
                if (gen != work_generation_ || cancel_.load()) {
                    set_busy(false, cancel_.load() ? "Load cancelled." : status_->text());
                    return;
                }
                set_busy(false, {});
                if (!ok) {
                    set_status(QString::fromStdString(error));
                    return;
                }
                session_ = std::move(loaded);
                if (preview_bank_) bank_of(preview_bank_)->reset();
                set_status("Loading…");
                refresh_all();
                set_status(QString("Loaded %1 frames · hash %2")
                               .arg(session_.frames.size())
                               .arg(QString::fromStdString(session_.folder_hash)));
            },
            Qt::QueuedConnection);
    });
}

void PanLabelerWidget::cancel_work() {
    if (!busy_) return;
    cancel_.store(true);
    ++work_generation_;
    set_busy(false, "Cancelled.");
}

void PanLabelerWidget::load_suggestions() {
    const QString path = QFileDialog::getOpenFileName(this, "Candidate suggestions", QString(),
                                                      "JSON/CSV (*.json *.csv)");
    if (path.isEmpty()) return;
    std::string error;
    if (!pan_labeler_load_suggestions(session_, path.toStdString(), &error)) {
        set_status(QString::fromStdString(error.empty() ? "suggestion load failed" : error));
        return;
    }
    refresh_all();
    set_status(QString("Loaded %1 unconfirmed suggestions").arg(session_.suggestions.size()));
}

void PanLabelerWidget::save_labels() {
    if (busy_) return;
    if (session_.frames.empty()) {
        set_status("no frames loaded");
        return;
    }
    cancel_.store(false);
    const int gen = ++work_generation_;
    const std::string dir = export_dir_edit_->text().trimmed().toStdString();
    const std::string path = dir + "/" + session_.folder_hash + ".json";
    set_busy(true, "Hashing export…");
    PanLabelSession snapshot = session_;
    pool_->start([this, snapshot = std::move(snapshot), path, gen]() mutable {
        std::string error;
        auto progress = [](int done, int total, void* user) -> bool {
            auto* self = static_cast<PanLabelerWidget*>(user);
            if (self->cancel_.load()) return false;
            QMetaObject::invokeMethod(
                self,
                [self, done, total] {
                    if (!self->progress_) return;
                    self->progress_->setRange(0, std::max(1, total));
                    self->progress_->setValue(done);
                    self->set_status(QString("Hashing export… %1 / %2").arg(done).arg(total));
                },
                Qt::QueuedConnection);
            return true;
        };
        const bool hashed = pan_labeler_hash_export_frames(snapshot, &error, progress, this);
        bool wrote = false;
        if (hashed) wrote = pan_labeler_save_json(snapshot, path, &error);
        QMetaObject::invokeMethod(
            this,
            [this, gen, hashed, wrote, snapshot = std::move(snapshot), error]() mutable {
                if (gen != work_generation_ || cancel_.load()) {
                    set_busy(false, "Save cancelled.");
                    return;
                }
                if (hashed) {
                    for (size_t i = 0; i < snapshot.frames.size() && i < session_.frames.size(); ++i) {
                        if (!snapshot.frames[i].sha256.empty())
                            session_.frames[i].sha256 = snapshot.frames[i].sha256;
                    }
                }
                set_busy(false, {});
                if (!wrote) {
                    set_status(QString::fromStdString(error.empty() ? "save failed" : error));
                    return;
                }
                set_status("Saved anonymized labels.");
            },
            Qt::QueuedConnection);
    });
}

void PanLabelerWidget::load_labels() {
    const QString path = QFileDialog::getOpenFileName(this, "Load labels", export_dir_edit_->text(),
                                                      "JSON (*.json)");
    if (path.isEmpty()) return;
    std::string error;
    if (!pan_labeler_load_json(session_, path.toStdString(), &error)) {
        set_status(QString::fromStdString(error.empty() ? "label load failed" : error));
        return;
    }
    refresh_all();
    set_status("Loaded labels.");
}

void PanLabelerWidget::jump_to(int idx) {
    if (session_.frames.empty()) return;
    session_.current_idx = std::clamp(idx, 0, static_cast<int>(session_.frames.size()) - 1);
    refresh_preview();
    refresh_scrubber();
    if (filmstrip_) {
        film_of(filmstrip_)->ensure_visible(session_.current_idx);
        film_of(filmstrip_)->refresh_marks();
    }
    refresh_filmstrip_page_label();
}

void PanLabelerWidget::refresh_preview() {
    if (session_.frames.empty()) {
        preview_->setText("Load a frames folder to label pans and cuts.");
        preview_next_->clear();
        preview_next_->hide();
        return;
    }
    const int i = session_.current_idx;
    const int n = static_cast<int>(session_.frames.size());
    const QSize bound = preview_->size().expandedTo(QSize(160, 120));
    request_preview(i, bound);
    if (side_by_side_) {
        preview_next_->show();
        if (i + 1 < n) request_preview(i + 1, bound);
        else {
            preview_next_->setPixmap(QPixmap());
            preview_next_->setText("end");
        }
    } else {
        preview_next_->hide();
    }
    if (i - 1 >= 0) request_preview(i - 1, bound);
    if (i + 2 < n) request_preview(i + 2, bound);
}

void PanLabelerWidget::request_preview(int idx, const QSize& bound) {
    if (!preview_bank_ || idx < 0 || idx >= static_cast<int>(session_.frames.size())) return;
    auto* bank = bank_of(preview_bank_);
    const auto& frame = session_.frames[static_cast<size_t>(idx)];
    const QString path = QString::fromStdString(frame.path);
    const QString key = PanLabelerPreviewBank::key_for(path, bound);
    if (const QImage* hit = bank->cached(key)) {
        apply_preview_image(idx, *hit, work_generation_);
        return;
    }
    if (idx == session_.current_idx) {
        preview_->setPixmap(QPixmap());
        preview_->setText(QString("frame %1").arg(idx));
    } else if (side_by_side_ && idx == session_.current_idx + 1) {
        preview_next_->setPixmap(QPixmap());
        preview_next_->setText(QString("frame %1").arg(idx));
    }
    bank->request(idx, path, bound);
}

void PanLabelerWidget::apply_preview_image(int idx, const QImage& image, int generation) {
    if (generation != work_generation_ && generation != 0) {
        // Preview jobs are independent of load generation; still apply if the
        // frame is the one currently shown.
    }
    if (image.isNull()) return;
    const QPixmap pix = QPixmap::fromImage(image);
    if (idx == session_.current_idx) {
        preview_->setPixmap(pix.scaled(preview_->size(), Qt::KeepAspectRatio, Qt::FastTransformation));
    }
    if (side_by_side_ && idx == session_.current_idx + 1) {
        preview_next_->setPixmap(
            pix.scaled(preview_next_->size(), Qt::KeepAspectRatio, Qt::FastTransformation));
    }
}

void PanLabelerWidget::refresh_lists() {
    syncing_table_ = true;
    marks_table_->setRowCount(0);
    auto add_row = [&](const QString& kind, int a, int b, const QString& axis) {
        const int row = marks_table_->rowCount();
        marks_table_->insertRow(row);
        marks_table_->setItem(row, 0, new QTableWidgetItem(kind));
        marks_table_->item(row, 0)->setFlags(marks_table_->item(row, 0)->flags() & ~Qt::ItemIsEditable);
        marks_table_->setItem(row, 1, new QTableWidgetItem(QString::number(a)));
        marks_table_->setItem(row, 2, new QTableWidgetItem(QString::number(b)));
        marks_table_->setItem(row, 3, new QTableWidgetItem(axis));
    };
    for (const auto& cut : session_.cuts) add_row("cut", cut.after_idx, cut.after_idx + 1, "");
    for (const auto& pan : session_.pans)
        add_row("pan", pan.start_idx, pan.end_idx, QString::fromStdString(pan.axis));
    for (const auto& sug : session_.suggestions)
        add_row("suggest", sug.start_idx, sug.end_idx, QString::fromStdString(sug.axis));
    syncing_table_ = false;
}

void PanLabelerWidget::refresh_scrubber() {
    if (!scrubber_) return;
    syncing_scrubber_ = true;
    const int n = static_cast<int>(session_.frames.size());
    scrubber_->setRange(0, std::max(0, n - 1));
    scrubber_->setValue(n > 0 ? session_.current_idx : 0);
    frame_label_->setText(QString("frame %1 / %2").arg(n > 0 ? session_.current_idx : 0).arg(n));
    if (session_.pan_start && session_.pan_end) {
        span_label_->setText(
            QString("span %1–%2").arg(*session_.pan_start).arg(*session_.pan_end));
    } else {
        span_label_->setText("span —");
    }
    syncing_scrubber_ = false;
}

void PanLabelerWidget::refresh_all() {
    if (filmstrip_) film_of(filmstrip_)->reload();
    refresh_preview();
    refresh_lists();
    refresh_scrubber();
    refresh_filmstrip_page_label();
}

void PanLabelerWidget::set_status(const QString& msg) {
    if (!msg.isEmpty()) status_->setText(msg);
}

void PanLabelerWidget::set_busy(bool busy, const QString& status) {
    busy_ = busy;
    if (progress_) {
        progress_->setVisible(busy);
        if (busy) progress_->setRange(0, 0);
    }
    if (cancel_btn_) cancel_btn_->setEnabled(busy);
    set_status(status);
}

void PanLabelerWidget::wait_until_idle() {
    while (busy_) QApplication::processEvents(QEventLoop::AllEvents, 50);
    QApplication::processEvents();
}

void PanLabelerWidget::set_side_by_side(bool on) {
    side_by_side_ = on;
    if (side_by_side_chk_ && side_by_side_chk_->isChecked() != on) side_by_side_chk_->setChecked(on);
    refresh_preview();
}

void PanLabelerWidget::set_filmstrip_paged(bool paged) {
    filmstrip_paged_ = paged;
    apply_filmstrip_settings();
    persist_filmstrip_settings();
}

void PanLabelerWidget::set_filmstrip_page_size(int page_size) {
    filmstrip_page_size_ = std::clamp(page_size, 1, 10000);
    apply_filmstrip_settings();
    persist_filmstrip_settings();
}

void PanLabelerWidget::apply_filmstrip_settings() {
    if (film_mode_combo_) {
        const int want = filmstrip_paged_ ? 1 : 0;
        if (film_mode_combo_->currentIndex() != want) film_mode_combo_->setCurrentIndex(want);
    }
    if (film_page_spin_ && film_page_spin_->value() != filmstrip_page_size_)
        film_page_spin_->setValue(filmstrip_page_size_);
    if (film_page_spin_) film_page_spin_->setEnabled(filmstrip_paged_);
    if (film_prev_page_) film_prev_page_->setEnabled(filmstrip_paged_);
    if (film_next_page_) film_next_page_->setEnabled(filmstrip_paged_);
    if (filmstrip_) film_of(filmstrip_)->set_paged(filmstrip_paged_, filmstrip_page_size_);
    refresh_filmstrip_page_label();
}

void PanLabelerWidget::persist_filmstrip_settings() {
    rp::dashboard::common::LayoutStore::save_filter_string(
        "stitch-workspace", "pan_labeler_film_mode",
        filmstrip_paged_ ? QStringLiteral("paged") : QStringLiteral("continuous"));
    rp::dashboard::common::LayoutStore::save_filter_int("stitch-workspace", "pan_labeler_page_size",
                                                        filmstrip_page_size_);
}

void PanLabelerWidget::refresh_filmstrip_page_label() {
    if (!film_page_label_) return;
    if (!filmstrip_paged_ || !filmstrip_) {
        film_page_label_->setText("continuous strip");
        return;
    }
    auto* film = film_of(filmstrip_);
    const int start = film->page_start();
    const int end = std::max(start, film->page_end() - 1);
    film_page_label_->setText(QString("frames %1–%2").arg(start).arg(end));
}

void PanLabelerWidget::step_filmstrip_page(int direction) {
    if (filmstrip_) film_of(filmstrip_)->step_page(direction);
    refresh_filmstrip_page_label();
}

std::vector<int> PanLabelerWidget::filmstrip_painted_indices() const {
    return filmstrip_ ? film_of(filmstrip_)->painted_indices() : std::vector<int>{};
}

int PanLabelerWidget::filmstrip_decode_requests() const {
    return filmstrip_ ? film_of(filmstrip_)->decode_requests() : 0;
}

int PanLabelerWidget::selected_row() const { return marks_table_->currentRow(); }

void PanLabelerWidget::jump_from_row(int row) {
    if (row < 0 || row >= marks_table_->rowCount()) return;
    jump_to(marks_table_->item(row, 1)->text().toInt());
}

void PanLabelerWidget::apply_inline_edit(int row) {
    if (syncing_table_ || row < 0 || row >= marks_table_->rowCount()) return;
    const QString kind = marks_table_->item(row, 0)->text();
    const int a = marks_table_->item(row, 1)->text().toInt();
    const int b = marks_table_->item(row, 2)->text().toInt();
    const QString axis = marks_table_->item(row, 3)->text();
    if (kind == "cut") {
        pan_labeler_remove_cut(session_, selected_cut_after_);
        pan_labeler_toggle_cut(session_, a);
    } else if (kind == "pan") {
        pan_labeler_edit_pan(session_, selected_pan_start_, selected_pan_end_, a, b,
                             axis.toStdString());
        if (!session_.last_warning.empty()) set_status(QString::fromStdString(session_.last_warning));
    }
    refresh_all();
}

void PanLabelerWidget::delete_selected() {
    const int row = selected_row();
    if (row < 0) return;
    const QString kind = marks_table_->item(row, 0)->text();
    const int a = marks_table_->item(row, 1)->text().toInt();
    const int b = marks_table_->item(row, 2)->text().toInt();
    if (kind == "cut") pan_labeler_remove_cut(session_, a);
    else if (kind == "pan") pan_labeler_remove_pan(session_, a, b);
    else if (kind == "suggest") {
        int idx = 0;
        for (int i = 0; i < row; ++i)
            if (marks_table_->item(i, 0)->text() == "suggest") ++idx;
        pan_labeler_reject_suggestion(session_, idx);
    }
    refresh_all();
}

int PanLabelerWidget::selected_suggestion_index() const {
    const int row = selected_row();
    if (row < 0 || marks_table_->item(row, 0)->text() != "suggest") return -1;
    int idx = 0;
    for (int i = 0; i < row; ++i)
        if (marks_table_->item(i, 0)->text() == "suggest") ++idx;
    return idx;
}

void PanLabelerWidget::accept_selected_suggestion() {
    if (!pan_labeler_accept_suggestion(session_, selected_suggestion_index())) {
        if (!session_.last_warning.empty()) set_status(QString::fromStdString(session_.last_warning));
        return;
    }
    refresh_all();
}

void PanLabelerWidget::trim_selected_suggestion() {
    pan_labeler_trim_suggestion(session_, selected_suggestion_index());
    set_status("Suggestion copied to the active span; trim with [ ] then V or H.");
}

void PanLabelerWidget::reject_selected_suggestion() {
    pan_labeler_reject_suggestion(session_, selected_suggestion_index());
    refresh_all();
}

void PanLabelerWidget::step_cut(int direction) {
    if (session_.cuts.empty()) {
        set_status("No cuts marked.");
        return;
    }
    if (direction < 0) {
        int best = -1;
        for (const auto& cut : session_.cuts)
            if (cut.after_idx < session_.current_idx) best = cut.after_idx;
        if (best >= 0) jump_to(best);
        else set_status("No earlier cut.");
        return;
    }
    for (const auto& cut : session_.cuts) {
        if (cut.after_idx > session_.current_idx) {
            jump_to(cut.after_idx);
            return;
        }
    }
    set_status("No later cut.");
}

void PanLabelerWidget::toggle_cut() {
    if (session_.frames.empty()) return;
    pan_labeler_toggle_cut(session_, session_.current_idx);
    refresh_all();
}

void PanLabelerWidget::set_span_start() {
    if (session_.frames.empty()) return;
    session_.pan_start = session_.current_idx;
    refresh_scrubber();
    set_status(QString("Pan start %1").arg(session_.current_idx));
}

void PanLabelerWidget::set_span_end() {
    if (session_.frames.empty()) return;
    session_.pan_end = session_.current_idx;
    refresh_scrubber();
    set_status(QString("Pan end %1").arg(session_.current_idx));
}

void PanLabelerWidget::commit_axis(const std::string& axis) {
    if (!pan_labeler_commit_span(session_, axis))
        set_status(QString::fromStdString(session_.last_warning));
    else
        refresh_all();
}

void PanLabelerWidget::keyPressEvent(QKeyEvent* event) {
    const int key = event->key();
    if (session_.frames.empty()) {
        QWidget::keyPressEvent(event);
        return;
    }
    if (key == Qt::Key_Left || key == Qt::Key_A) {
        jump_to(session_.current_idx - 1);
        return;
    }
    if (key == Qt::Key_Right || key == Qt::Key_D) {
        jump_to(session_.current_idx + 1);
        return;
    }
    if (key == Qt::Key_C) {
        toggle_cut();
        return;
    }
    if (key == Qt::Key_BracketLeft) {
        set_span_start();
        return;
    }
    if (key == Qt::Key_BracketRight) {
        set_span_end();
        return;
    }
    if (key == Qt::Key_V) {
        commit_axis("vertical");
        return;
    }
    if (key == Qt::Key_H) {
        commit_axis("horizontal");
        return;
    }
    if (key == Qt::Key_Delete || key == Qt::Key_Backspace) {
        delete_selected();
        return;
    }
    QWidget::keyPressEvent(event);
}

void StitchWorkspaceWidget::build_pan_labeler_tab() {
    pan_labeler_ = new PanLabelerWidget(tabs_);
    tabs_->addTab(pan_labeler_, "6. Pan & Cut Labeler");
    sync_panorama_chrome();
}

}  // namespace rp::dashboard::stitch
