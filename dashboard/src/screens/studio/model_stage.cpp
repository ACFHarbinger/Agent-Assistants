#include "screens/studio/model_lineup.hpp"

#include <QFutureWatcher>
#include <QMouseEvent>
#include <QPainter>
#include <QScrollBar>
#include <QtConcurrent/QtConcurrentRun>
#include <algorithm>
#include <cmath>

#include "screens/figure_lab/view3d/figure_raster.hpp"
#include "ui/theme/theme_colors.hpp"

namespace rp::dashboard::studio {
namespace fl = figure_lab;
namespace {
constexpr int kLeft = 62;
constexpr int kHeader = 50;
constexpr int kMargin = 15;

struct Tile {
  ModelPose pose;
  ModelPose ghost;
  Overlay overlay;
  int width, height, centre, floor, yaw;
  double ppm;
  QColor accent;

  fl::RasterFrame frame(const ModelPose& source) const {
    // At ground level the sole offset disappears. Every member uses the
    // same physical viewport, including the reference and the pinned ghost.
    return {width, height, ppm * source.report.mm_per_unit, double(centre),
            floor + ppm * source.marks.heel, double(yaw)};
  }
};

QImage project(const Tile& tile) {
  fl::RenderOptions options;
  options.background = 0;
  options.light = fl::LightPreset::Default;
  auto pixels = fl::render_figure(tile.pose.mesh.get(), nullptr, tile.frame(tile.pose), options);
  QImage image(reinterpret_cast<uchar*>(pixels.argb.data()), tile.width, tile.height, QImage::Format_ARGB32);
  QPainter p(&image);
  const int crown = qRound(tile.floor - tile.pose.report.stature * tile.ppm);
  p.setCompositionMode(QPainter::CompositionMode_DestinationIn);
  auto dim = tile.accent;
  dim.setAlpha(42);
  p.fillRect(0, 0, tile.width, std::max(crown, 0), dim);
  if (tile.floor < tile.height) p.fillRect(0, tile.floor, tile.width, tile.height - tile.floor, dim);
  p.end();
  if (tile.ghost.mesh && tile.ghost.report.mm_per_unit > 0) {
    const auto mask = fl::render_silhouette(*tile.ghost.mesh, tile.frame(tile.ghost));
    const auto top = qRound(tile.floor - tile.ghost.report.stature * tile.ppm);
    QImage layer(tile.width, tile.height, QImage::Format_ARGB32);
    layer.fill(Qt::transparent);
    auto fill = tile.accent;
    fill.setAlpha(tile.overlay == Overlay::Contour ? 0 : tile.overlay == Overlay::Before ? 82 : 115);
    for (int y = std::max(0, top); y < tile.height && y < tile.floor; ++y) {
      auto* line = reinterpret_cast<QRgb*>(layer.scanLine(y));
      for (int x = 0; x < tile.width; ++x) {
        const int i = y * tile.width + x;
        if (!mask[i]) continue;
        const bool edge = y == top || y + 1 == tile.floor || (x && !mask[i - 1]) ||
            (x + 1 < tile.width && !mask[i + 1]) || (y && !mask[i - tile.width]) ||
            (y + 1 < tile.height && !mask[i + tile.width]);
        line[x] = edge ? tile.accent.rgba() : fill.rgba();
      }
    }
    p.begin(&image);
    p.drawImage(0, 0, layer);
    p.end();
  }
  return image.copy();
}
}  // namespace

ModelStage::ModelStage(QWidget* parent) : QAbstractScrollArea(parent) {
  setObjectName("studioModelStage");
  setAccessibleName(tr("Orthographic lineup in millimetres. Double-click to place the selected station."));
  setFrameShape(QFrame::NoFrame);
  setMinimumHeight(155);
  setMinimumWidth(210);
}

void ModelStage::setMembers(QList<Member> members, const QString& current, const QString& baseline) {
  rows_ = std::move(members);
  current_ = current;
  baseline_.reset();
  for (const auto& m : rows_) if (m->subject.id == baseline) baseline_ = m;
  layoutStage();
}

void ModelStage::setCamera(int yaw, int zoom, Overlay overlay, fl::Station station) {
  const bool changed = zoom != zoom_;
  yaw_ = yaw;
  zoom_ = zoom;
  overlay_ = overlay;
  station_ = station;
  layoutStage();
  if (changed) centreOn(current_);
}

void ModelStage::layoutStage() {
  const int room = std::max(1, viewport()->height() - kHeader - 2 * kMargin);
  double top = 1, bottom = 0, radius = 0;
  const auto include = [&](const ModelPose& pose) {
    if (!pose.mesh || pose.report.mm_per_unit <= 0) return;
    top = std::max(top, pose.report.stature + pose.marks.headwear);
    bottom = std::max(bottom, double(pose.marks.heel));
    radius = std::max(radius, pose.mesh->radius * pose.report.mm_per_unit);
  };
  for (const auto& m : rows_) {
    include(m->pose);
    if (overlay_ == Overlay::Before && m->before) include(*m->before);
  }
  ppm_ = zoom_ * room / (top + bottom);
  ground_ = kHeader + kMargin + qRound(top * ppm_);
  const int available = std::max(1, viewport()->width() - kLeft);
  const int even = available / std::max(1, int(rows_.size()));
  stride_ = std::max({200, even, qRound(std::min(500000., 2 * radius * ppm_)) + 36});
  horizontalScrollBar()->setRange(0, std::max(0, stride_ * int(rows_.size()) - available));
  horizontalScrollBar()->setPageStep(available);
  verticalScrollBar()->setRange(0, (zoom_ - 1) * room);
  verticalScrollBar()->setPageStep(room);
  viewport()->update();
}

void ModelStage::centreOn(const QString& id) {
  for (int i = 0; i < rows_.size(); ++i) {
    if (rows_[i]->subject.id != id) continue;
    horizontalScrollBar()->setValue(i * stride_ + (stride_ - viewport()->width() + kLeft) / 2);
    const auto& a = rows_[i]->pose.report;
    const auto y = a.at(station_).mm.value_or(station_ == fl::Station::Crown ? a.stature :
                                               station_ == fl::Station::Floor ? 0. : a.stature * 0.5);
    verticalScrollBar()->setValue(ground_ - qRound(y * ppm_) - (viewport()->height() + kHeader) / 2);
  }
}

void ModelStage::resizeEvent(QResizeEvent* event) {
  QAbstractScrollArea::resizeEvent(event);
  layoutStage();
}
void ModelStage::scrollContentsBy(int, int) { viewport()->update(); }

int ModelStage::indexAt(int x) const {
  if (x < kLeft || !stride_) return -1;
  const int i = (x - kLeft + horizontalScrollBar()->value()) / stride_;
  return i < rows_.size() ? i : -1;
}

void ModelStage::mousePressEvent(QMouseEvent* event) {
  const int i = indexAt(event->position().x());
  if (i >= 0 && event->button() == Qt::LeftButton) emit selected(rows_[i]->subject.id);
}

void ModelStage::mouseDoubleClickEvent(QMouseEvent* event) {
  const int i = indexAt(event->position().x());
  if (i < 0 || event->position().y() < kHeader || ppm_ <= 0 || event->button() != Qt::LeftButton) return;
  const int mm = qRound((ground_ - verticalScrollBar()->value() - event->position().y()) / ppm_);
  emit marked(rows_[i]->subject.id, mm);
}

void ModelStage::drawTile(QPainter& painter, const Member& member, const QRect& clip, int centre) {
  const auto& pose = member->pose;
  ModelPose ghost;
  if (overlay_ == Overlay::Before && member->before) ghost = *member->before;
  if ((overlay_ == Overlay::Contour || overlay_ == Overlay::Silhouette) &&
      baseline_ && baseline_ != member) ghost = baseline_->pose;
  Tile tile{pose, ghost, overlay_, clip.width(), clip.height(), centre - clip.x(),
            ground_ - verticalScrollBar()->value() - clip.y(), yaw_, ppm_, ui::theme_color(this, "info")};
  const double scale = std::min<double>(viewport()->devicePixelRatioF(), 2.);
  tile.width = qRound(scale * tile.width);
  tile.height = qRound(scale * tile.height);
  tile.centre = qRound(scale * tile.centre);
  tile.floor = qRound(scale * tile.floor);
  tile.ppm *= scale;
  const auto key = QStringLiteral("%1/%2/%3/%4/%5/%6/%7/%8/%9/%10").arg(pose.serial)
      .arg(ghost.serial).arg(int(overlay_)).arg(tile.width).arg(tile.height).arg(tile.centre)
      .arg(tile.floor).arg(yaw_).arg(tile.ppm, 0, 'g', 14).arg(tile.accent.rgba());
  if (auto* image = tiles_.object(key)) {
    painter.drawImage(clip, *image);
    return;
  }
  if (rendering_.size() >= 2 || rendering_.contains(key)) return;
  rendering_.insert(key);
  auto* watcher = new QFutureWatcher<QImage>(this);
  connect(watcher, &QFutureWatcher<QImage>::finished, this, [this, watcher, key] {
    auto* image = new QImage(watcher->result());
    watcher->deleteLater();
    rendering_.remove(key);
    const int cost = int(image->sizeInBytes() / 1024 + 1);
    if (cost > tiles_.maxCost()) tiles_.setMaxCost(2 * cost);
    tiles_.insert(key, image, cost);
    viewport()->update();
  });
  watcher->setFuture(QtConcurrent::run(project, std::move(tile)));
}

void ModelStage::paintEvent(QPaintEvent*) {
  QPainter p(viewport());
  const auto text = ui::theme_color(this, "text");
  const auto muted = ui::theme_color(this, "muted");
  const auto accent = ui::theme_color(this, "info");
  const auto border = ui::theme_color(this, "border_strong");
  const auto bg = ui::theme_color(this, "surface");
  const auto bounds = viewport()->rect();
  p.fillRect(bounds, bg);
  if (rows_.isEmpty() || ppm_ <= 0) {
    p.setPen(text);
    p.drawText(bounds, Qt::AlignCenter, tr("Check two or more models to compare."));
    return;
  }
  const int floor = ground_ - verticalScrollBar()->value();
  const int w = bounds.width(), h = bounds.height();
  const QRect plot(kLeft, kHeader, w - kLeft, h - kHeader);
  const int minor = ppm_ >= 2 ? 1 : ppm_ >= 0.5 ? 5 : ppm_ >= 0.15 ? 10 : 50;
  int major = minor * 5;
  while (major * ppm_ < 30) major += minor * 5;
  p.setPen(muted);
  p.drawText(0, 0, kLeft, kHeader, Qt::AlignCenter, tr("mm"));
  const int start = std::max(0, int((floor - h) / ppm_ / minor) * minor);
  for (int mm = start; mm * ppm_ <= floor - kHeader; mm += minor) {
    const int y = floor - qRound(mm * ppm_);
    const bool labelled = mm % major == 0;
    p.setPen(mm == 0 ? accent : border);
    p.drawLine(kLeft - (labelled ? 9 : 4), y, labelled ? w : kLeft, y);
    if (labelled) {
      p.setPen(mm == 0 ? accent : muted);
      p.drawText(0, y - 11, kLeft - 12, 22, Qt::AlignRight | Qt::AlignVCenter, QString::number(mm));
    }
  }
  for (int i = 0; i < rows_.size(); ++i) {
    const auto& member = rows_[i];
    const auto& a = member->pose.report;
    const int x = kLeft + i * stride_ - horizontalScrollBar()->value();
    const int centre = x + stride_ / 2;
    const QRect clip = QRect(x, kHeader, stride_, h - kHeader).intersected(plot);
    if (clip.isEmpty()) continue;
    const bool active = member->subject.id == current_;
    p.setPen(border);
    p.drawLine(x, kHeader, x, h);
    const QRect header(clip.left(), 0, clip.width(), kHeader);
    p.fillRect(header, ui::theme_color(this, "surface_alt"));
    p.setPen(active ? accent : text);
    if (active) p.fillRect(header.left(), 0, header.width(), 2, accent);
    const auto name = (baseline_ == member ? QStringLiteral("◆  ") : QString{}) + member->subject.name;
    p.drawText(header.adjusted(0, 2, 0, -23), Qt::AlignCenter,
               fontMetrics().elidedText(name, Qt::ElideRight, header.width() - 6));
    p.setPen(muted);
    const bool calibrated = a.mm_per_unit > 0;
    const QString basis = a.basis == fl::ScaleBasis::CardHeight ? tr("Card") : tr("Metres");
    const auto subtitle = calibrated ?
        (member->pose.marks.confirmed ? tr("%1 mm · %2").arg(qRound(a.stature)).arg(basis) :
                                        tr("Check bounds · %1").arg(basis)) : tr("No reading");
    p.drawText(header.adjusted(0, 22, 0, 0), Qt::AlignCenter,
               fontMetrics().elidedText(subtitle, Qt::ElideRight, header.width() - 6));
    p.save();
    p.setClipRect(clip);
    if (calibrated) {
      drawTile(p, member, clip, centre);
      const auto& line = a.at(station_);
      if (!member->pose.marks.confirmed) {
        p.setPen(QPen(muted, 1, Qt::DotLine));
        const int boundary = floor - qRound(a.stature * ppm_);
        p.drawLine(x + 8, boundary, x + stride_ - 8, boundary);
      }
      for (int s = 0; s < fl::kStations; ++s) {
        const auto& row = a.readings[s];
        if (!row.mm) continue;
        const bool focus = &row == &line;
        const int y = floor - qRound(*row.mm * ppm_);
        p.setPen(QPen(focus ? accent : muted, focus ? 2 : 1, row.placed ? Qt::SolidLine : Qt::DashLine));
        const int length = focus || s == 0 ? stride_ / 2 - 7 : 10;
        p.drawLine(centre - length, y, centre + length, y);
      }
      if (line.mm) {
        const int y = floor - qRound(*line.mm * ppm_);
        const auto label = QString::number(qRound(*line.mm)) + tr(" mm");
        const QRect badge(x + 7, y - 22, fontMetrics().horizontalAdvance(label) + 10, 21);
        p.fillRect(badge, bg);
        p.setPen(accent);
        p.drawText(badge, Qt::AlignCenter, label);
      }
    } else {
      p.setPen(text);
      p.drawText(clip.adjusted(10, 0, -10, 0), Qt::AlignCenter | Qt::TextWordWrap, member->status);
    }
    p.restore();
  }
}
}  // namespace rp::dashboard::studio
