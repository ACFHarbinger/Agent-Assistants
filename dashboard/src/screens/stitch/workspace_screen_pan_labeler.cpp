#include "workspace_screen.hpp"

#include <QAbstractItemView>
#include <QFileDialog>
#include <QFileInfo>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QImage>
#include <QKeyEvent>
#include <QLabel>
#include <QLineEdit>
#include <QMouseEvent>
#include <QPainter>
#include <QPixmap>
#include <QPushButton>
#include <QScrollArea>
#include <QSpinBox>
#include <QSplitter>
#include <QTabWidget>
#include <QTableWidget>
#include <QVBoxLayout>

#include <algorithm>

namespace rp::dashboard::stitch {

class PanLabelerFilmstrip : public QWidget {
  public:
    explicit PanLabelerFilmstrip(PanLabelerWidget* owner) : QWidget(owner), owner_(owner) {
        setMinimumHeight(118);
        setFocusPolicy(Qt::StrongFocus);
    }

    QSize sizeHint() const override {
        const int n = owner_ ? static_cast<int>(owner_->session().frames.size()) : 0;
        return QSize(std::max(320, n * 78 + 16), 118);
    }

  protected:
    void paintEvent(QPaintEvent*) override {
        QPainter p(this);
        p.fillRect(rect(), QColor(18, 18, 22));
        if (!owner_) return;
        const auto& s = owner_->session();
        for (int i = 0; i < static_cast<int>(s.frames.size()); ++i) {
            const QRect cell(8 + i * 78, 8, 70, 100);
            QImage img(QString::fromStdString(s.frames[static_cast<size_t>(i)].path));
            if (!img.isNull()) {
                p.drawImage(cell.adjusted(2, 2, -2, -28),
                            img.scaled(cell.width() - 4, 70, Qt::KeepAspectRatio,
                                       Qt::SmoothTransformation));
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
                p.drawLine(cell.right() + 4, 6, cell.right() + 4, height() - 6);
            }
        }
    }

    void mousePressEvent(QMouseEvent* event) override {
        if (!owner_) return;
        const int i = (static_cast<int>(event->position().x()) - 8) / 78;
        owner_->jump_to(i);
    }

  private:
    PanLabelerWidget* owner_{nullptr};
};

PanLabelerWidget::PanLabelerWidget(QWidget* parent) : QWidget(parent) {
    setObjectName("panLabeler");
    setFocusPolicy(Qt::StrongFocus);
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
    load->addWidget(folder_edit_, 1);
    load->addWidget(browse);
    load->addWidget(new QLabel("Slice", this));
    load->addWidget(start_spin_);
    load->addWidget(end_spin_);
    load->addWidget(load_btn);
    load->addWidget(sug_btn);
    root->addLayout(load);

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

    auto* split = new QSplitter(Qt::Horizontal, this);
    preview_ = new QLabel("Load a frames folder to label pans and cuts.", split);
    preview_->setObjectName("panLabelerPreview");
    preview_->setAlignment(Qt::AlignCenter);
    preview_->setMinimumSize(360, 240);
    preview_->setStyleSheet("border: 1px solid rgba(255,255,255,0.12); background: rgba(0,0,0,0.25);");
    split->addWidget(preview_);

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

    film_scroll_ = new QScrollArea(this);
    film_scroll_->setWidgetResizable(true);
    film_scroll_->setHorizontalScrollBarPolicy(Qt::ScrollBarAsNeeded);
    film_scroll_->setVerticalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    film_scroll_->setFixedHeight(132);
    filmstrip_ = new PanLabelerFilmstrip(this);
    film_scroll_->setWidget(filmstrip_);
    root->addWidget(film_scroll_);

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

bool PanLabelerWidget::load_folder_path(const QString& folder, int start_idx, int end_idx) {
    folder_edit_->setText(folder);
    start_spin_->setValue(start_idx);
    end_spin_->setValue(end_idx);
    load_folder();
    return !session_.frames.empty();
}

bool PanLabelerWidget::save_to_dir(const QString& dir) {
    export_dir_edit_->setText(dir);
    save_labels();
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
    std::string error;
    std::optional<int> start = start_spin_->value();
    std::optional<int> end;
    if (end_spin_->value() >= 0) end = end_spin_->value();
    if (!pan_labeler_load_folder(session_, folder_edit_->text().toStdString(), start, end, &error)) {
        set_status(QString::fromStdString(error));
        return;
    }
    refresh_all();
    set_status(QString("Loaded %1 frames · hash %2")
                   .arg(session_.frames.size())
                   .arg(QString::fromStdString(session_.folder_hash)));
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
    const std::string dir = export_dir_edit_->text().trimmed().toStdString();
    const std::string path = dir + "/" + session_.folder_hash + ".json";
    std::string error;
    if (!pan_labeler_save_json(session_, path, &error)) {
        set_status(QString::fromStdString(error));
        return;
    }
    set_status("Saved anonymized labels.");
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
    filmstrip_->update();
}

void PanLabelerWidget::refresh_preview() {
    if (session_.frames.empty()) {
        preview_->setText("Load a frames folder to label pans and cuts.");
        return;
    }
    const auto& frame = session_.frames[static_cast<size_t>(session_.current_idx)];
    QImage img(QString::fromStdString(frame.path));
    if (img.isNull()) {
        preview_->setText(QString::fromStdString(frame.filename));
        return;
    }
    preview_->setPixmap(QPixmap::fromImage(
        img.scaled(preview_->size(), Qt::KeepAspectRatio, Qt::SmoothTransformation)));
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

void PanLabelerWidget::refresh_all() {
    filmstrip_->adjustSize();
    filmstrip_->updateGeometry();
    refresh_preview();
    refresh_lists();
    filmstrip_->update();
}

void PanLabelerWidget::set_status(const QString& msg) { status_->setText(msg); }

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
        pan_labeler_toggle_cut(session_, session_.current_idx);
        refresh_all();
        return;
    }
    if (key == Qt::Key_BracketLeft) {
        session_.pan_start = session_.current_idx;
        set_status(QString("Pan start %1").arg(session_.current_idx));
        return;
    }
    if (key == Qt::Key_BracketRight) {
        session_.pan_end = session_.current_idx;
        set_status(QString("Pan end %1").arg(session_.current_idx));
        return;
    }
    if (key == Qt::Key_V || key == Qt::Key_H) {
        const std::string axis = key == Qt::Key_V ? "vertical" : "horizontal";
        if (!pan_labeler_commit_span(session_, axis))
            set_status(QString::fromStdString(session_.last_warning));
        else
            refresh_all();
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
}

}  // namespace rp::dashboard::stitch
