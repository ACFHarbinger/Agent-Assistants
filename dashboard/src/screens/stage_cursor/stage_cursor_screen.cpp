#include "stage_cursor_screen.hpp"

#include <QHBoxLayout>
#include <QSignalBlocker>
#include <QStringList>
#include <QVBoxLayout>

namespace rp::dashboard::stage_cursor {
namespace {

CoordinateRecord aligned_coords() {
  CoordinateRecord c;
  c.width = 256;
  c.height = 256;
  c.convention = "edge";
  c.crop_x = 100.0;
  c.crop_y = 40.0;
  c.crop_w = 80.0;
  c.crop_h = 80.0;
  c.scale = 0.5;
  c.pad_left = 3;
  c.pad_top = 1;
  c.pad_right = 7;
  c.pad_bottom = 5;
  c.parent_hash = "demo";
  c.has_transform = true;
  return c;
}

StageManifest demo_manifest() {
  StageManifest m;
  m.schema = "rp-stage-manifest@1";
  m.run_id = "demo-run";
  m.pipeline = "generation";
  StageRow cached;
  cached.stage_id = "cached-node";
  cached.pipeline = "generation";
  cached.node_id = "3";
  cached.cached = true;
  cached.coords = aligned_coords();
  StageRow unsampled;
  unsampled.stage_id = "short-node";
  unsampled.pipeline = "generation";
  unsampled.node_id = "7";
  unsampled.start_ms = 120.0;
  unsampled.end_ms = 160.0;
  unsampled.coords = aligned_coords();
  StageRow sampled;
  sampled.stage_id = "long-node";
  sampled.pipeline = "generation";
  sampled.node_id = "9";
  sampled.start_ms = 90.0;
  sampled.end_ms = 210.0;
  sampled.coords = aligned_coords();
  m.stages = {cached, unsampled, sampled};
  return m;
}

}  // namespace

StageCursorView::StageCursorView(std::string run_id, std::string view_id, QWidget* parent)
    : QWidget(parent), run_id_(std::move(run_id)), view_id_(std::move(view_id)) {
  auto* layout = new QVBoxLayout(this);
  mode_label_ = new QLabel(this);
  overlay_pane_ = new QLabel(this);
  left_pane_ = new QLabel(this);
  right_pane_ = new QLabel(this);
  marks_label_ = new QLabel(this);
  cursor_label_ = new QLabel(this);
  overlay_pane_->setObjectName(QStringLiteral("stageOverlayPane"));
  left_pane_->setObjectName(QStringLiteral("stageLeftPane"));
  right_pane_->setObjectName(QStringLiteral("stageRightPane"));
  marks_label_->setWordWrap(true);
  layout->addWidget(mode_label_);
  layout->addWidget(overlay_pane_);
  auto* split = new QHBoxLayout();
  split->addWidget(left_pane_);
  split->addWidget(right_pane_);
  layout->addLayout(split);
  layout->addWidget(marks_label_);
  layout->addWidget(cursor_label_);
  shared_cursors().open_view(run_id_, view_id_);
}

StageCursorView::~StageCursorView() { shared_cursors().close_view(run_id_, view_id_); }

void StageCursorView::set_manifest(const StageManifest& manifest,
                                   const std::vector<double>& samples) {
  manifest_ = manifest;
  samples_ = samples;
  rebuild();
}

void StageCursorView::apply_cursor(double t_ms) {
  cursor_ms_ = t_ms;
  cursor_label_->setText(QStringLiteral("cursor %1 ms").arg(t_ms, 0, 'f', 1));
}

QString StageCursorView::status_text() const {
  return mode_label_->text() + " | " + marks_label_->text() + " | " + cursor_label_->text();
}

void StageCursorView::rebuild() {
  overlay_mode_ = "separate";
  if (manifest_.stages.size() >= 2) {
    overlay_mode_ = rp::dashboard::stage_cursor::overlay_mode(manifest_.stages[0].coords,
                                                             manifest_.stages[1].coords);
  } else if (manifest_.stages.size() == 1) {
    overlay_mode_ = alignment_test(manifest_.stages[0].coords).ok ? "overlay" : "separate";
  }
  const bool overlay = overlay_mode_ == "overlay";
  mode_label_->setText(overlay ? QStringLiteral("overlay") : QStringLiteral("two separate views"));
  overlay_pane_->setVisible(overlay);
  left_pane_->setVisible(!overlay);
  right_pane_->setVisible(!overlay);
  if (overlay) {
    overlay_pane_->setText(QStringLiteral("overlay drawn: alignment test passed"));
  } else {
    left_pane_->setText(QStringLiteral("view A"));
    right_pane_->setText(QStringLiteral("view B"));
  }
  QStringList marks;
  for (const auto& stage : manifest_.stages) {
    const TimingMark timing = mark_timing(stage, samples_);
    QString line = QString::fromStdString(stage.stage_id + ": " + timing.mark);
    if (timing.mark == "cached") {
      line += QStringLiteral(" (cached)");
    } else if (timing.sample_mark == "unsampled") {
      line += QStringLiteral(" unsampled");
    } else if (timing.sample_mark == "sampled") {
      line += QStringLiteral(" sampled");
    }
    marks << line;
  }
  marks_label_->setText(marks.join(QStringLiteral(" · ")));
  apply_cursor(cursor_ms_);
}

StageCursorWidget::StageCursorWidget(QWidget* parent) : QWidget(parent) {
  auto* layout = new QVBoxLayout(this);
  slider_ = new QSlider(Qt::Horizontal, this);
  slider_->setRange(0, 400);
  slider_->setObjectName(QStringLiteral("stageCursorSlider"));
  left_ = new StageCursorView("demo-run", "left", this);
  right_ = new StageCursorView("demo-run", "right", this);
  layout->addWidget(slider_);
  auto* views = new QHBoxLayout();
  views->addWidget(left_);
  views->addWidget(right_);
  layout->addLayout(views);
  connect(slider_, &QSlider::valueChanged, this, [this](int value) { move_cursor(value); });
  load_demo_run();
}

void StageCursorWidget::load_demo_run() {
  manifest_ = demo_manifest();
  samples_ = {0.0, 100.0, 200.0};
  left_->set_manifest(manifest_, samples_);
  right_->set_manifest(manifest_, samples_);
  move_cursor(0.0);
}

void StageCursorWidget::move_cursor(double t_ms) {
  cursor_ms_ = t_ms;
  shared_cursors().move(manifest_.run_id, t_ms);
  const auto times = shared_cursors().view_times(manifest_.run_id);
  left_->apply_cursor(times.count("left") ? times.at("left") : t_ms);
  right_->apply_cursor(times.count("right") ? times.at("right") : t_ms);
  const QSignalBlocker block(slider_);
  slider_->setValue(static_cast<int>(t_ms));
}

StageCursorScreen::StageCursorScreen(QWidget* parent) {
  widget_ = new StageCursorWidget(parent);
}

rp::dashboard::ScreenDescriptor StageCursorScreen::descriptor() const {
  return {"stage-cursor", "Stage Cursor", "Creation & Pipeline",
          "Step a finished run: overlay only after alignment, cached and unsampled marks, one cursor"};
}

void StageCursorScreen::attach(const rp::dashboard::ScreenContext& ctx) { (void)ctx; }

}  // namespace rp::dashboard::stage_cursor
