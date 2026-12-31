#include "stage_cursor_screen.hpp"

#include <QColor>
#include <QHBoxLayout>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QPainter>
#include <QPixmap>
#include <QPointer>
#include <QSignalBlocker>
#include <QStringList>
#include <QUrl>
#include <QVBoxLayout>

#include <algorithm>
#include <cmath>
#include <limits>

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

// Show the current stage with its predecessor. In a gap keep the last completed stage.
int first_stage_at(const StageManifest& manifest, double t_ms) {
  int selected = 0;
  double latest_start = -1;
  double latest_end = -1;
  for (int i = 0; i < static_cast<int>(manifest.stages.size()); ++i) {
    const auto& stage = manifest.stages[i];
    if (mark_timing(stage, {}).mark != "timed" || *stage.start_ms > t_ms) continue;
    if (*stage.end_ms >= t_ms && *stage.start_ms >= latest_start) {
      latest_start = *stage.start_ms;
      selected = i;
    } else if (latest_start < 0 && *stage.end_ms >= latest_end) {
      latest_end = *stage.end_ms;
      selected = i;
    }
  }
  return std::max(0, selected - 1);
}

QImage compose_overlay(const QImage& left, const QImage& right) {
  QImage out = left.convertToFormat(QImage::Format_ARGB32);
  QPainter painter(&out);
  painter.setOpacity(0.5);
  painter.drawImage(0, 0, right);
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
  first_stage_ = 0;
  rebuild();
}

void StageCursorView::set_stage_images(const QImage& left, const QImage& right) {
  show_pair(first_stage_, left, right);
}

void StageCursorView::show_pair(int first, const QImage& left, const QImage& right) {
  first_stage_ = first;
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
  const bool has_pair = first_stage_ + 1 < static_cast<int>(manifest_.stages.size());
  if (has_pair && !left_image_.isNull() && !right_image_.isNull() &&
      left_image_.size() == right_image_.size()) {
    const auto& left = manifest_.stages[first_stage_];
    const auto& right = manifest_.stages[first_stage_ + 1];
    if (left.parent_id == right.parent_id && left.pipeline == right.pipeline) {
      overlay_mode_ = rp::dashboard::stage_cursor::overlay_mode(left.coords, right.coords);
    }
  }
  if (overlay_mode_ == "overlay") {
    const QImage composed = compose_overlay(left_image_, right_image_);
    overlay_drawn_ = !composed.isNull();
    if (overlay_drawn_) show_image(overlay_pane_, composed, QString());
  }
  if (!overlay_drawn_) {
    overlay_mode_ = "separate";
    show_image(left_pane_, left_image_, QStringLiteral("view A"));
    show_image(right_pane_, right_image_, QStringLiteral("view B"));
  }
  QString mode = overlay_drawn_ ? QStringLiteral("overlay") : QStringLiteral("two separate views");
  if (has_pair) {
    mode += QStringLiteral(" · %1 / %2").arg(
        QString::fromStdString(manifest_.stages[first_stage_].stage_id),
        QString::fromStdString(manifest_.stages[first_stage_ + 1].stage_id));
  }
  mode_label_->setText(mode);
  overlay_pane_->setVisible(overlay_drawn_);
  left_pane_->setVisible(!overlay_drawn_);
  right_pane_->setVisible(!overlay_drawn_);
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
  slider_->setObjectName(QStringLiteral("stageCursorSlider"));
  left_ = new StageCursorView("demo-run", "left", this);
  right_ = new StageCursorView("demo-run", "right", this);
  layout->addWidget(slider_);
  auto* views = new QHBoxLayout();
  views->addWidget(left_);
  views->addWidget(right_);
  layout->addLayout(views);
  connect(slider_, &QSlider::valueChanged, this,
          [this](int value) { move_cursor(value * slider_unit_ms_); });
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
  if (api_ != api) {
    ++manifest_request_;
    ++preview_generation_;
    live_ = false;
  }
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
  ++manifest_request_;
  ++preview_generation_;
  live_ = false;
  manifest_ = manifest;
  samples_ = samples.empty() ? manifest.samples : samples;
  images_.clear();
  first_stage_ = 0;
  double end_ms = 0;
  for (double t : samples_) {
    if (std::isfinite(t)) end_ms = std::max(end_ms, t);
  }
  for (const auto& stage : manifest_.stages) {
    if (mark_timing(stage, {}).mark == "timed") end_ms = std::max(end_ms, *stage.end_ms);
  }
  const double limit = std::numeric_limits<int>::max();
  slider_unit_ms_ = std::max(1.0, end_ms / limit);
  {
    const QSignalBlocker block(slider_);
    slider_->setRange(0, static_cast<int>(std::min(limit, std::ceil(end_ms))));
  }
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
  images_[2] = solid_image(64, 64, QColor(40, 180, 90));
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
  const QImage left = images_.count(first_stage_) ? images_.at(first_stage_) : QImage();
  const QImage right = images_.count(first_stage_ + 1) ? images_.at(first_stage_ + 1) : QImage();
  left_->show_pair(first_stage_, left, right);
  right_->show_pair(first_stage_, left, right);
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
  // Keep the displayed run usable until a replacement manifest actually loads.
  const auto request = ++manifest_request_;
  load_label_->setText(QStringLiteral("loading %1").arg(QString::fromStdString(run_id)));
  const QString path =
      QStringLiteral("/research/runs/%1/stage-manifest").arg(QString::fromStdString(run_id));
  api_->get_json(path, this, [this, run_id, request](const ApiResponse& resp) {
    if (request != manifest_request_) return;
    if (!resp.ok) {
      load_label_->setText(QStringLiteral("manifest failed: %1").arg(resp.error));
      return;
    }
    if (resp.json.object().value(QStringLiteral("run_id")).toString().toStdString() != run_id) {
      load_label_->setText(QStringLiteral("manifest belongs to another run"));
      return;
    }
    if (!load_manifest_json(resp.raw_body.toStdString())) return;
    live_ = true;
    load_label_->setText(QStringLiteral("live run %1").arg(QString::fromStdString(run_id)));
    fetch_previews();
  });
}

void StageCursorWidget::fetch_previews() {
  if (!live_ || !api_ || manifest_.run_id.empty()) return;
  const int stop = std::min(first_stage_ + 2, static_cast<int>(manifest_.stages.size()));
  for (int i = first_stage_; i < stop; ++i) {
    const std::string preview = manifest_.stages[static_cast<size_t>(i)].preview;
    if (preview.empty() || !images_.emplace(i, QImage()).second) continue;
    const QString path =
        QStringLiteral("/research/runs/%1/stage-preview?file=%2")
            .arg(QString::fromStdString(manifest_.run_id),
                 QString::fromUtf8(QUrl::toPercentEncoding(QString::fromStdString(preview))));
    auto view = QPointer<StageCursorWidget>(this);
    api_->get_bytes(path, [view, i, generation = preview_generation_](const ApiResponse& resp) {
      if (!view || generation != view->preview_generation_) return;
      view->set_stage_image_bytes(i, resp.ok ? resp.raw_body : QByteArray());
    });
  }
}

void StageCursorWidget::move_cursor(double t_ms) {
  if (!std::isfinite(t_ms) || t_ms < 0.0) return;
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
  const int first = first_stage_at(manifest_, t_ms);
  if (first != first_stage_) {
    first_stage_ = first;
    apply_decoded_images();
    fetch_previews();
  }
  const QSignalBlocker block(slider_);
  slider_->setValue(static_cast<int>(std::min(t_ms / slider_unit_ms_, static_cast<double>(slider_->maximum()))));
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
