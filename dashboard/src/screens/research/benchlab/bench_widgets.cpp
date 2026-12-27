#include "bench_widgets.hpp"

#include <QCheckBox>
#include <QComboBox>
#include <QDialogButtonBox>
#include <QDoubleSpinBox>
#include <QFormLayout>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QMouseEvent>
#include <QPainter>
#include <QPushButton>
#include <QScrollArea>
#include <QSpinBox>
#include <QStackedWidget>
#include <QTabWidget>
#include <QTimer>
#include <QVBoxLayout>
#include <map>
#include "bench_annotate.hpp"
#include "bench_inspect.hpp"
#include "bench_web.hpp"
#include "screens/research/research_net.hpp"
#include "bench_widgets_detail.hpp"
#include "ui/theme/theme_metrics.hpp"





namespace rp::dashboard::research::bench {
using namespace detail_bench_widgets;



// ------------------------------------------------------------------ ImageCanvas

ImageCanvas::ImageCanvas(QWidget* parent) : QWidget(parent) {
  setMouseTracking(true);
  setMinimumSize(160, 120);
  setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);
}

void ImageCanvas::set_image(const QImage& image, const QString& caption) {
  image_ = image;
  caption_ = caption;
  update();
}

void ImageCanvas::set_placeholder(const QString& caption) {
  image_ = QImage();
  caption_ = caption;
  update();
}

QRectF ImageCanvas::image_rect() const {
  if (image_.isNull()) return {};
  const QRectF area(0, 0, width(), height() - 20);
  QSizeF s = image_.size();
  s.scale(area.size(), Qt::KeepAspectRatio);
  return {area.x() + (area.width() - s.width()) / 2, area.y() + (area.height() - s.height()) / 2, s.width(), s.height()};
}

QPointF ImageCanvas::to_image(const QPointF& pos) const {
  const QRectF r = image_rect();
  if (r.isEmpty()) return {-1, -1};
  return {(pos.x() - r.x()) / r.width(), (pos.y() - r.y()) / r.height()};
}

void ImageCanvas::paintEvent(QPaintEvent*) {
  QPainter p(this);
  p.fillRect(rect(), ui::theme_color(this, "surface_alt"));
  if (image_.isNull()) {
    p.setPen(ui::theme_color(this, "muted"));
    p.drawRect(rect().adjusted(4, 4, -5, -25));
    p.drawText(rect().adjusted(0, 0, 0, -20), Qt::AlignCenter, caption_.isEmpty() ? tr("no image") : caption_);
  } else {
    p.setRenderHint(QPainter::SmoothPixmapTransform, image_rect().width() < image_.width());
    p.drawImage(image_rect(), image_);
    paint_overlay(p);
  }
  p.setPen(ui::theme_color(this, "text_secondary"));
  p.drawText(QRect(4, height() - 20, width() - 8, 20), Qt::AlignLeft | Qt::AlignVCenter, caption_);
}

void ImageCanvas::mouseMoveEvent(QMouseEvent* event) {
  const QPointF n = to_image(event->position());
  if (image_.isNull() || n.x() < 0 || n.y() < 0 || n.x() >= 1 || n.y() >= 1) {
    emit hovered(-1, -1);
  } else {
    emit hovered(int(n.x() * image_.width()), int(n.y() * image_.height()));
  }
  QWidget::mouseMoveEvent(event);
}

void ImageCanvas::mouseReleaseEvent(QMouseEvent* event) {
  if (event->button() == Qt::LeftButton && rect().contains(event->position().toPoint())) {
    emit clicked();
  }
  QWidget::mouseReleaseEvent(event);
}

void ImageCanvas::leaveEvent(QEvent* event) {
  emit hovered(-1, -1);
  QWidget::leaveEvent(event);
}

// ------------------------------------------------------------------ CompareView

CompareView::CompareView(ResearchClient* client, QWidget* parent) : QWidget(parent), client_(client) {
  setObjectName("benchCompare");
  auto* root = new QVBoxLayout(this);
  auto* bar = new QHBoxLayout();
  combo_a_ = new QComboBox(this);
  combo_a_->setObjectName("benchRunA");
  combo_a_->setMinimumWidth(260);
  combo_b_ = new QComboBox(this);
  combo_b_->setObjectName("benchRunB");
  combo_b_->setMinimumWidth(260);
  mode_box_ = new QComboBox(this);
  mode_box_->setObjectName("benchMode");
  mode_box_->addItems({tr("Grid (OG + every variant)"), tr("Side by side"), tr("Flicker"), tr("Abs diff")});
  left_box_ = new QComboBox(this);
  left_box_->setObjectName("benchLeft");
  left_box_->addItems({tr("OG"), tr("Run A"), tr("Run B")});
  right_box_ = new QComboBox(this);
  right_box_->setObjectName("benchRight");
  right_box_->addItems({tr("OG"), tr("Run A"), tr("Run B")});
  right_box_->setCurrentIndex(1);
  amplify_ = new QSpinBox(this);
  amplify_->setObjectName("benchAmplify");
  amplify_->setRange(1, 20);
  amplify_->setValue(4);
  amplify_->setPrefix(tr("diff ×"));
  auto* launch = new QPushButton(tr("Launch benchmark…"), this);
  launch->setObjectName("benchLaunch");
  bar->addWidget(new QLabel(tr("A"), this));
  bar->addWidget(combo_a_);
  bar->addWidget(new QLabel(tr("B"), this));
  bar->addWidget(combo_b_);
  bar->addWidget(mode_box_);
  bar->addWidget(left_box_);
  bar->addWidget(new QLabel(tr("vs"), this));
  bar->addWidget(right_box_);
  bar->addWidget(amplify_);
  bar->addStretch(1);
  bar->addWidget(launch);
  root->addLayout(bar);
  summary_ = new QLabel(this);
  summary_->setObjectName("benchSummary");
  ui::set_label_tone(summary_, "muted");
  root->addWidget(summary_);

  stack_ = new QStackedWidget(this);
  grid_scroll_ = new QScrollArea(stack_);
  grid_scroll_->setWidgetResizable(true);
  grid_host_ = new QWidget(grid_scroll_);
  grid_host_->setObjectName("benchGrid");
  grid_ = new QGridLayout(grid_host_);
  ui::theme_gaps(grid_host_, grid_, "space_sm");
  grid_->setAlignment(Qt::AlignTop | Qt::AlignLeft);
  grid_scroll_->setWidget(grid_host_);
  stack_->addWidget(grid_scroll_);

  auto* pair_page = new QWidget(stack_);
  auto* ph = new QHBoxLayout(pair_page);
  pair_list_ = new QListWidget(pair_page);
  pair_list_->setObjectName("benchPairs");
  pair_list_->setMaximumWidth(220);
  ph->addWidget(pair_list_);
  auto* canvases = new QVBoxLayout();
  auto* row = new QHBoxLayout();
  left_ = new ImageCanvas(pair_page);
  left_->setObjectName("benchLeftCanvas");
  right_ = new ImageCanvas(pair_page);
  right_->setObjectName("benchRightCanvas");
  row->addWidget(left_, 1);
  row->addWidget(right_, 1);
  canvases->addLayout(row, 1);
  diff_label_ = new QLabel(pair_page);
  diff_label_->setObjectName("benchDiffStats");
  ui::set_label_tone(diff_label_, "muted");
  canvases->addWidget(diff_label_);
  ph->addLayout(canvases, 1);
  stack_->addWidget(pair_page);
  root->addWidget(stack_, 1);

  flicker_ = new QTimer(this);
  flicker_->setInterval(500);
  connect(flicker_, &QTimer::timeout, this, &CompareView::flicker_step);
  connect(launch, &QPushButton::clicked, this, &CompareView::launch_requested);
  connect(mode_box_, &QComboBox::currentIndexChanged, this, [this](int i) { set_mode(static_cast<Mode>(i)); });
  auto sources = [this]() { set_sources(static_cast<Source>(left_box_->currentIndex()), static_cast<Source>(right_box_->currentIndex())); };
  connect(left_box_, &QComboBox::currentIndexChanged, this, sources);
  connect(right_box_, &QComboBox::currentIndexChanged, this, sources);
  connect(amplify_, &QSpinBox::valueChanged, this, [this]() { refresh_pair_view(); });
  connect(pair_list_, &QListWidget::currentRowChanged, this, [this](int r) {
    if (!populating_) select_pair(r);
  });
  connect(combo_a_, &QComboBox::currentIndexChanged, this, [this]() {
    if (!populating_ && combo_a_->currentIndex() >= 0) load_compare(combo_a_->currentData().toString(), true);
  });
  connect(combo_b_, &QComboBox::currentIndexChanged, this, [this]() {
    if (populating_) return;
    const QString name = combo_b_->currentData().toString();
    if (name.isEmpty()) {
      want_b_.clear();
      b_ = BenchCompare{};
      rebuild_pairs();
    } else {
      load_compare(name, false);
    }
  });
  set_mode(Mode::Grid);
}

void CompareView::reload() {
  client_->get("/research/runs", this, [this](const HttpResult& r) {
    if (!r.ok) {
      emit status_message(tr("Bench Lab: could not list runs (%1)").arg(r.error));
      return;
    }
    rows_ = parse_run_rows(r.body_str());
    const QString keep_a = !want_a_.isEmpty() ? want_a_ : combo_a_->currentData().toString();
    const QString keep_b = !want_b_.isEmpty() ? want_b_ : combo_b_->currentData().toString();
    populating_ = true;
    combo_a_->clear();
    combo_b_->clear();
    combo_b_->addItem(tr("— none —"), QString());
    // Benchmark runs first, newest names last within each kind.
    std::vector<BenchRunRow> sorted = rows_;
    std::stable_sort(sorted.begin(), sorted.end(),
                     [](const BenchRunRow& x, const BenchRunRow& y) { return (x.kind == "benchmark") > (y.kind == "benchmark"); });
    for (const auto& row : sorted) {
      QString label = q(row.name);
      if (row.kind == "benchmark") label = "◆ " + label;
      if (row.dev) label += QStringLiteral("  (%1)").arg(*row.dev, 0, 'f', 4);
      combo_a_->addItem(label, q(row.name));
      combo_b_->addItem(label, q(row.name));
    }
    populating_ = false;
    const int ia = keep_a.isEmpty() ? 0 : combo_a_->findData(keep_a);
    const int ib = combo_b_->findData(keep_b);
    populating_ = true;
    if (ib >= 0) combo_b_->setCurrentIndex(ib);
    if (combo_a_->count() > 0) combo_a_->setCurrentIndex(ia < 0 ? 0 : ia);
    populating_ = false;
    if (combo_a_->count() > 0) load_compare(combo_a_->currentData().toString(), true);
    if (ib > 0) load_compare(combo_b_->currentData().toString(), false);
  });
}

void CompareView::open_run(const QString& run_a, const QString& run_b) {
  want_a_ = run_a;
  want_b_ = run_b;
  if (run_b.isEmpty()) b_ = BenchCompare{};
  populating_ = true;
  if (const int i = combo_a_->findData(run_a); i >= 0) combo_a_->setCurrentIndex(i);
  if (const int i = combo_b_->findData(run_b); i >= 0) combo_b_->setCurrentIndex(i);
  populating_ = false;
  load_compare(run_a, true);
  if (!run_b.isEmpty()) load_compare(run_b, false);
}

void CompareView::load_compare(const QString& name, bool is_a) {
  if (name.isEmpty()) return;
  (is_a ? want_a_ : want_b_) = name;
  client_->get(q(compare_route(name.toStdString())), this, [this, name, is_a](const HttpResult& r) {
    if (name != (is_a ? want_a_ : want_b_)) return;  // a newer pick superseded this response
    BenchCompare data;
    std::string err;
    if (!r.ok || !parse_compare(r.body_str(), data, &err)) {
      emit status_message(tr("Bench Lab: could not load %1 (%2)").arg(name, r.ok ? q(err) : r.error));
      return;
    }
    (is_a ? a_ : b_) = std::move(data);
    if (is_a) rebuild_grid();
    rebuild_pairs();
    emit run_loaded(name);
  });
}

void CompareView::rebuild_grid() {
  while (QLayoutItem* item = grid_->takeAt(0)) {
    if (QWidget* w = item->widget()) {
      w->setParent(nullptr);
      w->deleteLater();
    }
    delete item;
  }
  grid_tiles_ = 0;
  const auto rows = grid_rows(a_);
  const std::string run = a_.name;
  std::map<std::string, QString> tips;  // per-image scores as tooltips
  std::map<std::string, int> notes;     // step 2: annotation counts per image
  for (const auto& sh : a_.shots) {
    notes["og:" + sh.shot] = sh.og_annotations;
    for (const auto& v : sh.variants) {
      tips[v.file] = score_text(v.scores);
      notes[v.file] = v.annotations;
    }
  }
  for (int r = 0; r < static_cast<int>(rows.size()); ++r) {
    for (int c = 0; c < static_cast<int>(rows[static_cast<size_t>(r)].size()); ++c) {
      const Tile& t = rows[static_cast<size_t>(r)][static_cast<size_t>(c)];
      auto* canvas = new ImageCanvas(grid_host_);
      canvas->setObjectName(t.kind == Tile::Kind::Og ? "benchTileOg" : "benchTileGen");
      canvas->setFixedSize(kThumb, kThumb * 3 / 4 + 20);
      canvas->set_placeholder(q(t.label));
      if (t.kind == Tile::Kind::Gen) canvas->setToolTip(tips[t.file]);
      grid_->addWidget(canvas, r, c);
      ++grid_tiles_;
      if (!t.available) continue;
      const QString route = t.kind == Tile::Kind::Og ? q(og_image_route(run, t.shot)) : q(gen_image_route(run, t.file));
      const int n_notes = notes[t.kind == Tile::Kind::Og ? "og:" + t.shot : t.file];
      const QString label = q(t.label) + (n_notes ? tr("  · %1 annotation(s)").arg(n_notes) : QString());
      if (t.kind == Tile::Kind::Gen) {
        canvas->setCursor(Qt::PointingHandCursor);
        const std::string shot_name = t.shot;
        const std::optional<int64_t> seed_val = t.seed;
        connect(canvas, &ImageCanvas::clicked, this, [this, shot_name, seed_val]() {
          for (int i = 0; i < static_cast<int>(pairs_.size()); ++i) {
            if (pairs_[static_cast<size_t>(i)].shot == shot_name && pairs_[static_cast<size_t>(i)].seed == seed_val) {
              set_mode(Mode::SideBySide);
              select_pair(i);
              return;
            }
          }
        });
      }
      client_->load_image(route, QSize(kThumb * 2, kThumb * 2), canvas, [canvas, label](const QImage& img, const QString& err) {
        if (img.isNull()) canvas->set_placeholder(label + " — " + err);
        else canvas->set_image(img, label);
      });
    }
  }
  std::string key;
  const auto head = headline_composite(a_.scores, &key);
  summary_->setText(tr("%1 · %2 · %3/%4 · base %5 · %6 shots · seeds %7%8")
                        .arg(q(a_.name), q(a_.kind), q(a_.ref_split), q(a_.tier), a_.base.empty() ? tr("—") : q(a_.base),
                             QString::number(a_.shots.size()),
                             [this]() {
                               QStringList s;
                               for (auto v : a_.seeds) s << QString::number(v);
                               return s.join(",");
                             }(),
                             head ? tr(" · composite %1 (%2)").arg(*head, 0, 'f', 4).arg(q(key)) : QString()));
}

void CompareView::rebuild_pairs() {
  pairs_ = ab_pairs(a_, b_.name.empty() ? a_ : b_);
  populating_ = true;
  pair_list_->clear();
  for (const auto& p : pairs_) {
    QString text = q(p.label());
    if (!b_.name.empty()) text += p.a_exists && p.b_exists ? QString() : tr("  (A or B missing)");
    pair_list_->addItem(text);
  }
  populating_ = false;
  if (pairs_.empty()) {
    pair_index_ = -1;
    left_img_ = QImage();
    right_img_ = QImage();
    left_->set_placeholder(tr("no pairs"));
    right_->set_placeholder(tr("no pairs"));
    diff_ = DiffStats{};
    diff_label_->clear();
    return;
  }
  select_pair(pair_index_ >= 0 && pair_index_ < static_cast<int>(pairs_.size()) ? pair_index_ : 0);
}

void CompareView::set_mode(Mode mode) {
  mode_ = mode;
  if (mode_box_->currentIndex() != static_cast<int>(mode)) mode_box_->setCurrentIndex(static_cast<int>(mode));
  stack_->setCurrentIndex(mode == Mode::Grid ? 0 : 1);
  amplify_->setEnabled(mode == Mode::Diff);
  if (mode == Mode::Flicker && isVisible()) flicker_->start();
  else flicker_->stop();
  refresh_pair_view();
}

void CompareView::hideEvent(QHideEvent* event) {
  if (flicker_) flicker_->stop();
  QWidget::hideEvent(event);
}

void CompareView::showEvent(QShowEvent* event) {
  QWidget::showEvent(event);
  if (flicker_ && mode_ == Mode::Flicker) flicker_->start();
}

void CompareView::set_sources(Source left, Source right) {
  left_src_ = left;
  right_src_ = right;
  if (left_box_->currentIndex() != static_cast<int>(left)) left_box_->setCurrentIndex(static_cast<int>(left));
  if (right_box_->currentIndex() != static_cast<int>(right)) right_box_->setCurrentIndex(static_cast<int>(right));
  load_pair_images();
}

void CompareView::select_pair(int index) {
  if (index < 0 || index >= static_cast<int>(pairs_.size())) return;
  pair_index_ = index;
  if (pair_list_->currentRow() != index) {
    populating_ = true;
    pair_list_->setCurrentRow(index);
    populating_ = false;
  }
  load_pair_images();
}

QString CompareView::image_route(Source src, const ABPair& p) const {
  switch (src) {
    case Source::Og:
      if (p.og.empty()) return {};
      return q(og_image_route((p.a_has_og || b_.name.empty()) ? a_.name : b_.name, p.shot));
    case Source::A:
      return p.a_exists ? q(gen_image_route(a_.name, p.a_file)) : QString();
    case Source::B: {
      const BenchCompare& b = b_.name.empty() ? a_ : b_;
      const bool ok = b_.name.empty() ? p.a_exists : p.b_exists;
      const std::string file = b_.name.empty() ? p.a_file : p.b_file;
      return ok ? q(gen_image_route(b.name, file)) : QString();
    }
  }
  return {};
}

QString CompareView::source_caption(Source src, const ABPair& p) const {
  switch (src) {
    case Source::Og: return tr("OG %1").arg(q(p.shot));
    case Source::A: return tr("A %1 · %2").arg(q(a_.name), q(p.label()));
    case Source::B: return tr("B %1 · %2").arg(q((b_.name.empty() ? a_ : b_).name), q(p.label()));
  }
  return {};
}

void CompareView::load_pair_images() {
  if (pair_index_ < 0 || pair_index_ >= static_cast<int>(pairs_.size())) return;
  const ABPair p = pairs_[static_cast<size_t>(pair_index_)];
  left_img_ = QImage();
  right_img_ = QImage();
  const int want = pair_index_;
  auto fetch = [this, p, want](Source src, bool left) {
    const QString route = image_route(src, p);
    const QString caption = source_caption(src, p);
    if (route.isEmpty()) {
      (left ? left_ : right_)->set_placeholder(caption + tr(" — not available"));
      return;
    }
    client_->load_image(route, QSize(), this, [this, left, caption, want](const QImage& img, const QString&) {
      if (want != pair_index_) return;
      (left ? left_img_ : right_img_) = img.convertToFormat(QImage::Format_RGBA8888);
      (left ? left_ : right_)->set_image(img, caption);
      refresh_pair_view();
    });
  };
  left_->set_placeholder(source_caption(left_src_, p));
  right_->set_placeholder(source_caption(right_src_, p));
  fetch(left_src_, true);
  fetch(right_src_, false);
}

void CompareView::compute_diff() {
  diff_ = DiffStats{};
  if (left_img_.isNull() || right_img_.isNull()) return;
  QImage b = right_img_;
  if (b.size() != left_img_.size()) b = b.scaled(left_img_.size(), Qt::IgnoreAspectRatio, Qt::SmoothTransformation);
  std::vector<uint8_t> out;
  diff_ = abs_diff({left_img_.constBits(), left_img_.width(), left_img_.height(), static_cast<int>(left_img_.bytesPerLine())},
                   {b.constBits(), b.width(), b.height(), static_cast<int>(b.bytesPerLine())}, amplify_->value(), &out);
  if (diff_.width > 0) {
    QImage d(out.data(), diff_.width, diff_.height, diff_.width * 4, QImage::Format_RGBA8888);
    right_->set_image(d.copy(), tr("|left − right| × %1").arg(amplify_->value()));
  }
}

}  // namespace rp::dashboard::research::bench
