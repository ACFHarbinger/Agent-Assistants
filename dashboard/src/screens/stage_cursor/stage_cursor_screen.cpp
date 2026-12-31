#include "stage_cursor_screen.hpp"

#include <QColor>
#include <QHBoxLayout>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QPainter>
#include <QPixmap>
#include <QSignalBlocker>
#include <QStringList>
#include <QUrl>
#include <QVBoxLayout>

#include <algorithm>

#include "core/json/json_lite.hpp"
#include "net/api_client.hpp"

namespace rp::dashboard::stage_cursor {
namespace {

std::vector<StageCursorWidget*>& open_widgets() {
  static std::vector<StageCursorWidget*> widgets;
  return widgets;
}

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
  cached.preview = "images/a.png";
  cached.cached = true;
  cached.coords = aligned_coords();
  StageRow unsampled;
  unsampled.stage_id = "short-node";
  unsampled.pipeline = "generation";
  unsampled.node_id = "7";
  unsampled.preview = "images/b.png";
  unsampled.start_ms = 120.0;
  unsampled.end_ms = 160.0;
  unsampled.coords = aligned_coords();
  StageRow sampled;
  sampled.stage_id = "long-node";
  sampled.pipeline = "generation";
  sampled.node_id = "9";
  sampled.preview = "images/c.png";
  sampled.start_ms = 90.0;
  sampled.end_ms = 210.0;
  sampled.coords = aligned_coords();
  m.stages = {cached, unsampled, sampled};
  m.samples = {0.0, 100.0, 200.0};
  return m;
}

QImage solid_image(int w, int h, QColor color) {
  QImage image(w, h, QImage::Format_ARGB32);
  image.fill(color);
  return image;
}

QImage compose_overlay(const QImage& left, const QImage& right) {
  if (left.isNull()) return right;
  if (right.isNull()) return left;
  QImage out = left.convertToFormat(QImage::Format_ARGB32);
  QImage top = right.convertToFormat(QImage::Format_ARGB32);
  if (top.size() != out.size()) {
    top = top.scaled(out.size(), Qt::IgnoreAspectRatio, Qt::SmoothTransformation);
  }
  QPainter painter(&out);
  painter.setOpacity(0.5);
  painter.drawImage(0, 0, top);
  return out;
}

void show_image(QLabel* pane, const QImage& image, const QString& fallback) {
  if (image.isNull()) {
    pane->setPixmap(QPixmap());
    pane->setText(fallback);
    return;
  }
  pane->setText(QString());
  pane->setPixmap(QPixmap::fromImage(image).scaled(240, 240, Qt::KeepAspectRatio,
                                                   Qt::SmoothTransformation));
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
  overlay_pane_->setMinimumSize(160, 120);
  left_pane_->setMinimumSize(120, 90);
  right_pane_->setMinimumSize(120, 90);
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

void StageCursorView::set_run_id(const std::string& run_id) {
  if (run_id_ == run_id) return;
  shared_cursors().close_view(run_id_, view_id_);
  run_id_ = run_id;
  shared_cursors().open_view(run_id_, view_id_);
}

void StageCursorView::set_manifest(const StageManifest& manifest,
                                   const std::vector<double>& samples) {
  manifest_ = manifest;
  samples_ = samples;
  rebuild();
}

void StageCursorView::set_stage_images(const QImage& left, const QImage& right) {
  left_image_ = left;
  right_image_ = right;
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
  overlay_drawn_ = false;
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
    if (!left_image_.isNull() && (manifest_.stages.size() < 2 || !right_image_.isNull())) {
      const QImage composed =
          manifest_.stages.size() < 2 ? left_image_ : compose_overlay(left_image_, right_image_);
      show_image(overlay_pane_, composed, QStringLiteral("overlay drawn: alignment test passed"));
      overlay_drawn_ = !composed.isNull();
    } else {
      overlay_pane_->setPixmap(QPixmap());
      overlay_pane_->setText(QStringLiteral("overlay drawn: alignment test passed"));
    }
  } else {
    show_image(left_pane_, left_image_, QStringLiteral("view A"));
    show_image(right_pane_, right_image_, QStringLiteral("view B"));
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
  auto* picker = new QHBoxLayout();
  run_combo_ = new QComboBox(this);
  run_combo_->setObjectName(QStringLiteral("stageRunCombo"));
  run_edit_ = new QLineEdit(this);
  run_edit_->setObjectName(QStringLiteral("stageRunEdit"));
  run_edit_->setPlaceholderText(QStringLiteral("run id"));
  load_button_ = new QPushButton(QStringLiteral("Load run"), this);
  load_button_->setObjectName(QStringLiteral("stageLoadRun"));
  load_label_ = new QLabel(QStringLiteral("demo fixture"), this);
  picker->addWidget(run_combo_, 1);
  picker->addWidget(run_edit_, 1);
  picker->addWidget(load_button_);
  layout->addLayout(picker);
  layout->addWidget(load_label_);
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
  connect(load_button_, &QPushButton::clicked, this, [this]() {
    const QString typed = run_edit_->text().trimmed();
    const QString chosen = typed.isEmpty() ? run_combo_->currentText() : typed;
    if (!chosen.isEmpty()) load_live_run(chosen.toStdString());
  });
  connect(run_combo_, &QComboBox::currentTextChanged, this, [this](const QString& text) {
    if (!text.isEmpty()) run_edit_->setText(text);
  });
  open_widgets().push_back(this);
  load_demo_run();
}

StageCursorWidget::~StageCursorWidget() {
  auto& widgets = open_widgets();
  widgets.erase(std::remove(widgets.begin(), widgets.end(), this), widgets.end());
}

void StageCursorWidget::set_api(rp::dashboard::ApiClient* api) {
  api_ = api;
  refresh_run_list();
}

QString StageCursorWidget::load_status() const { return load_label_->text(); }

void StageCursorWidget::load_demo_run() {
  apply_manifest(demo_manifest(), {0.0, 100.0, 200.0});
  paint_demo_images();
  load_label_->setText(QStringLiteral("demo fixture"));
  move_cursor(0.0);
}

bool StageCursorWidget::load_manifest_json(const std::string& body) {
  json_lite::Value root;
  if (!json_lite::parse(body, root)) {
    load_label_->setText(QStringLiteral("could not parse stage manifest"));
    return false;
  }
  StageManifest manifest;
  if (!parse_manifest(root, manifest) || manifest.run_id.empty()) {
    load_label_->setText(QStringLiteral("stage manifest missing run_id"));
    return false;
  }
  apply_manifest(manifest, manifest.samples);
  load_label_->setText(QStringLiteral("loaded %1").arg(QString::fromStdString(manifest.run_id)));
  return true;
}

void StageCursorWidget::apply_manifest(const StageManifest& manifest,
                                       const std::vector<double>& samples) {
  manifest_ = manifest;
  samples_ = samples.empty() ? manifest.samples : samples;
  images_.clear();
  left_->set_run_id(manifest_.run_id);
  right_->set_run_id(manifest_.run_id);
  left_->set_stage_images(QImage(), QImage());
  right_->set_stage_images(QImage(), QImage());
  left_->set_manifest(manifest_, samples_);
  right_->set_manifest(manifest_, samples_);
  move_cursor(shared_cursors().cursor(manifest_.run_id));
}

void StageCursorWidget::paint_demo_images() {
  images_[0] = solid_image(64, 64, QColor(40, 90, 180));
  images_[1] = solid_image(64, 64, QColor(180, 90, 40));
  apply_decoded_images();
}

void StageCursorWidget::set_stage_image_bytes(int index, const QByteArray& bytes) {
  if (bytes.isEmpty()) {
    images_.erase(index);
  } else {
    const QImage decoded = QImage::fromData(bytes);
    if (decoded.isNull()) {
      images_.erase(index);
    } else {
      images_[index] = decoded;
    }
  }
  apply_decoded_images();
}

void StageCursorWidget::apply_decoded_images() {
  const QImage left = images_.count(0) ? images_.at(0) : QImage();
  const QImage right = images_.count(1) ? images_.at(1) : left;
  left_->set_stage_images(left, right);
  right_->set_stage_images(left, right);
}

void StageCursorWidget::refresh_run_list() {
  if (!api_) return;
  api_->get_json(QStringLiteral("/research/runs"), this, [this](const ApiResponse& resp) {
    if (!resp.ok) {
      load_label_->setText(QStringLiteral("run list failed: %1").arg(resp.error));
      return;
    }
    const QJsonArray runs = resp.json.object().value(QStringLiteral("runs")).toArray();
    const QSignalBlocker block(run_combo_);
    run_combo_->clear();
    for (const auto& item : runs) {
      const QString name = item.toObject().value(QStringLiteral("name")).toString();
      if (!name.isEmpty()) run_combo_->addItem(name);
    }
  });
}

void StageCursorWidget::load_live_run(const std::string& run_id) {
  if (run_id.empty()) return;
  if (!api_) {
    load_label_->setText(QStringLiteral("no control API; demo fixture stays"));
    return;
  }
  load_label_->setText(QStringLiteral("loading %1").arg(QString::fromStdString(run_id)));
  const QString path =
      QStringLiteral("/research/runs/%1/stage-manifest").arg(QString::fromStdString(run_id));
  api_->get_json(path, this, [this, run_id](const ApiResponse& resp) {
    if (!resp.ok) {
      load_label_->setText(QStringLiteral("manifest failed: %1").arg(resp.error));
      return;
    }
    if (!load_manifest_json(resp.raw_body.toStdString())) return;
    load_label_->setText(QStringLiteral("live run %1").arg(QString::fromStdString(run_id)));
    fetch_previews();
  });
}

void StageCursorWidget::fetch_previews() {
  if (!api_ || manifest_.run_id.empty()) return;
  const int count = std::min(2, static_cast<int>(manifest_.stages.size()));
  for (int i = 0; i < count; ++i) {
    const std::string preview = manifest_.stages[static_cast<size_t>(i)].preview;
    if (preview.empty()) continue;
    const QString path =
        QStringLiteral("/research/runs/%1/stage-preview?file=%2")
            .arg(QString::fromStdString(manifest_.run_id),
                 QString::fromUtf8(QUrl::toPercentEncoding(QString::fromStdString(preview))));
    api_->get_bytes(path, [this, i](const ApiResponse& resp) {
      if (!resp.ok) return;
      set_stage_image_bytes(i, resp.raw_body);
    });
  }
}

void StageCursorWidget::move_cursor(double t_ms) {
  cursor_ms_ = t_ms;
  shared_cursors().move(manifest_.run_id, t_ms);
  for (StageCursorWidget* widget : open_widgets()) {
    if (widget->manifest_.run_id == manifest_.run_id) widget->sync_from_store();
  }
}

void StageCursorWidget::sync_from_store() {
  const double t_ms = shared_cursors().cursor(manifest_.run_id);
  cursor_ms_ = t_ms;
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

void StageCursorScreen::attach(const rp::dashboard::ScreenContext& ctx) {
  widget_->set_api(ctx.api);
}

void StageCursorScreen::on_activated(const rp::dashboard::NavigationRequest& request) {
  const auto it = request.params.find("run");
  if (it != request.params.end() && !it->second.empty()) {
    widget_->load_live_run(it->second);
  } else {
    widget_->refresh_run_list();
  }
}

}  // namespace rp::dashboard::stage_cursor
