#include "model_preview.hpp"

#include <QComboBox>
#include <QFutureWatcher>
#include <QGuiApplication>
#include <QHBoxLayout>
#include <QLabel>
#include <QPainter>
#include <QPalette>
#include <QPointer>
#include <QPromise>
#include <QPushButton>
#include <QThreadPool>
#include <QTimer>
#include <QVBoxLayout>

#include "screens/figure_lab/view3d/figure_raster.hpp"

namespace rp::dashboard::review {
namespace {
namespace lab = rp::dashboard::figure_lab;
bool read_mesh(const QByteArray& bytes, lab::FigureMesh& mesh) {
  if (bytes.size() > 128 * 1024 * 1024 || !bytes.startsWith("glTF")) return false;
  return lab::parse_figure_glb({bytes.begin(), bytes.end()}, mesh) && !mesh.empty();
}

QImage draw_mesh(const lab::FigureMesh& mesh, const lab::RasterFrame& camera) {
  const auto pixels = lab::render_figure(&mesh, nullptr, camera, {});
  if (!pixels.covered) return {};
  return QImage(reinterpret_cast<const uchar*>(pixels.argb.data()), pixels.width,
                pixels.height, QImage::Format_ARGB32).copy();
}
}  // namespace

ModelPair preview_models(const QByteArray& first, const QByteArray& second, int px, int angle) {
  lab::FigureMesh a, b;
  ModelPair out;
  if (first.isEmpty()) {
    out.status = QStringLiteral("Missing or unavailable model");
    return out;
  }
  if (!read_mesh(first, a)) {
    out.status = QStringLiteral("Unsupported or damaged GLB");
    return out;
  }
  const bool pair = !second.isEmpty() && read_mesh(second, b);
  lab::FigureMesh extent;
  extent.height = std::max(a.height, b.height);
  extent.radius = std::max(a.radius, b.radius);
  const auto camera = lab::fit_frame(px, px, extent, angle, 1.04, px / 24, 0, 0);
  out.first = draw_mesh(a, camera);
  if (pair) out.second = draw_mesh(b, camera);
  if (out.first.isNull()) out.status = QStringLiteral("No visible faces at this angle");
  else if (!second.isEmpty() && out.second.isNull())
    out.status = QStringLiteral("Comparison unavailable at this angle");
  else if (a.truncated || b.truncated)
    out.status = QStringLiteral("Static fallback · triangle limit reached, partial mesh");
  else
    out.status = QStringLiteral("Static preview · %1 triangles").arg(a.triangle_count());
  return out;
}

bool is_supported_model_extension(const QString& name) {
  return name.endsWith(QStringLiteral(".glb"), Qt::CaseInsensitive);
}

bool is_known_model_extension(const QString& name) {
  static const QStringList kExts = {
      QStringLiteral(".glb"),  QStringLiteral(".gltf"), QStringLiteral(".obj"),
      QStringLiteral(".fbx"),  QStringLiteral(".vrm"),  QStringLiteral(".blend"),
      QStringLiteral(".dae"),  QStringLiteral(".stl"),  QStringLiteral(".ply"),
  };
  for (const auto& ext : kExts) {
    if (name.endsWith(ext, Qt::CaseInsensitive)) return true;
  }
  return false;
}

QImage model_state_thumbnail(const QString& state, int px) {
  const int size = std::max(16, px);
  QImage image(size, size, QImage::Format_ARGB32);
  image.fill(Qt::transparent);
  QPainter painter(&image);
  painter.setRenderHint(QPainter::Antialiasing, true);
  const QPalette palette = QGuiApplication::palette();
  const QRectF card = QRectF(image.rect()).adjusted(2.0, 2.0, -2.0, -2.0);
  const qreal radius = std::clamp(size / 14.0, 3.0, 10.0);
  painter.setBrush(palette.color(QPalette::AlternateBase));
  painter.setPen(QPen(palette.color(QPalette::Mid), 1.0));
  painter.drawRoundedRect(card, radius, radius);
  auto font = painter.font();
  font.setPixelSize(std::clamp(size / 10, 8, 16));
  painter.setFont(font);
  painter.setPen(palette.color(QPalette::Text));
  const QRect text_rect = image.rect().adjusted(6, 6, -6, -6);
  painter.drawText(text_rect, Qt::AlignCenter | Qt::TextWordWrap, state);
  return image;
}

QImage model_thumbnail(const QByteArray& bytes, int px) {
  auto result = preview_models(bytes, {}, px, 0);
  if (!result.first.isNull()) return result.first;
  return model_state_thumbnail(result.status, px);
}

ModelPreview::ModelPreview(QWidget* parent) : QWidget(parent) {
  auto* layout = new QVBoxLayout(this);
  auto* controls = new QHBoxLayout;
  angle_ = new QComboBox(this);
  angle_->setAccessibleName(tr("Model view"));
  angle_->addItem(tr("Front"), 0);
  angle_->addItem(tr("Side"), 90);
  angle_->addItem(tr("Back"), 180);
  angle_->addItem(tr("Three-quarter"), 45);
  other_ = new QComboBox(this);
  other_->setAccessibleName(tr("Compare revision"));
  other_->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
  blink_ = new QPushButton(tr("Blink A/B"), this);
  blink_->setCheckable(true);
  controls->addWidget(angle_);
  controls->addWidget(other_, 1);
  controls->addWidget(blink_);
  layout->addLayout(controls);
  frame_ = new QLabel(this);
  frame_->setAlignment(Qt::AlignCenter);
  frame_->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Ignored);
  frame_->setMinimumSize(200, 220);
  layout->addWidget(frame_, 1);
  status_ = new QLabel(this);
  layout->addWidget(status_);
  timer_ = new QTimer(this);
  timer_->setInterval(700);
  connect(timer_, &QTimer::timeout, this, [this] {
    alternate_ = !alternate_;
    display();
  });
  connect(blink_, &QPushButton::toggled, this, [this](bool on) {
    if (on) timer_->start();
    else timer_->stop();
    alternate_ = false;
    display();
  });
  connect(other_, &QComboBox::currentIndexChanged, this, [this] { load_other(); });
  connect(angle_, &QComboBox::currentIndexChanged, this, [this] { render(); });
}

void ModelPreview::clear() {
  ++generation_;
  ++render_id_;
  first_.clear();
  second_.clear();
  angle_->setEnabled(true);
  images_ = {};
  blink_->setChecked(false);
  blink_->setEnabled(false);
  frame_->clear();
  status_->clear();
}

void ModelPreview::open(ApiLink& api, const GridItem& item, const std::vector<GridItem>& items) {
  clear();
  api_ = &api;
  other_->setEnabled(false);
  other_->blockSignals(true);
  other_->clear();
  other_->addItem(tr("Compare revision…"));
  for (const auto& candidate : items) {
    if (candidate.kind != Kind::Model || item_key(candidate) == item_key(item)) continue;
    const auto rel = item_rel(candidate, "");
    auto name = QString::fromStdString(rel);
    if (candidate.worktree) name += " · " + QString::fromStdString(*candidate.worktree);
    other_->addItem(name, QString::fromStdString(media_file_url(candidate.library, rel, candidate.worktree)));
  }
  other_->blockSignals(false);
  if (!is_supported_model_extension(QString::fromStdString(item.name))) {
    const QString msg = tr("Unsupported model extension");
    frame_->setPixmap(QPixmap::fromImage(model_state_thumbnail(msg, 240)));
    status_->setText(msg);
    return;
  }
  status_->setText(tr("Loading model…"));
  api_->get_bytes(QString::fromStdString(media_file_url(item.library, item_rel(item, ""), item.worktree)),
                  [this, guard = QPointer(this), id = generation_](const ApiResponse& reply) {
    if (!guard || id != generation_) return;
    if (!reply.ok || reply.raw_body.isEmpty()) {
      const QString msg = tr("Missing or unavailable model");
      frame_->setPixmap(QPixmap::fromImage(model_state_thumbnail(msg, 240)));
      status_->setText(msg);
      return;
    }
    first_ = reply.raw_body;
    other_->setEnabled(other_->count() > 1);
    render();
  });
}

void ModelPreview::load_other() {
  ++generation_;
  ++render_id_;
  blink_->setChecked(false);
  blink_->setEnabled(false);
  second_.clear();
  if (other_->currentIndex() <= 0) return render();
  angle_->setEnabled(false);
  status_->setText(tr("Loading comparison…"));
  api_->get_bytes(other_->currentData().toString(),
                  [this, guard = QPointer(this), id = generation_](const ApiResponse& reply) {
    if (!guard || id != generation_) return;
    angle_->setEnabled(true);
    if (!reply.ok || reply.raw_body.isEmpty()) {
      status_->setText(tr("Comparison file missing or unavailable"));
      return;
    }
    second_ = reply.raw_body;
    render();
  });
}

void ModelPreview::render() {
  angle_->setEnabled(true);
  if (first_.isEmpty()) return;
  blink_->setChecked(false);
  blink_->setEnabled(false);
  frame_->clear();
  status_->setText(tr("Rendering static view…"));
  auto* watcher = new QFutureWatcher<ModelPair>(this);
  connect(watcher, &QFutureWatcher<ModelPair>::finished, this, [this, watcher, id = ++render_id_] {
    watcher->deleteLater();
    if (id != render_id_) return;
    images_ = watcher->result();
    blink_->setEnabled(!images_.first.isNull() && !images_.second.isNull());
    display();
  });
  QPromise<ModelPair> job;
  watcher->setFuture(job.future());
  QThreadPool::globalInstance()->start([job = std::move(job), first = first_, second = second_,
                                        angle = angle_->currentData().toInt()]() mutable {
    job.start();
    job.addResult(preview_models(first, second, 640, angle));
    job.finish();
  });
}

void ModelPreview::display() {
  const auto& image = alternate_ ? images_.second : images_.first;
  if (image.isNull()) frame_->clear();
  else frame_->setPixmap(QPixmap::fromImage(image).scaled(frame_->size(), Qt::KeepAspectRatio,
                                                         Qt::SmoothTransformation));
  auto status = images_.status;
  if (blink_->isChecked()) status = (alternate_ ? tr("B · ") : tr("A · ")) + tr("Locked camera");
  status_->setText(status);
}
}  // namespace rp::dashboard::review
