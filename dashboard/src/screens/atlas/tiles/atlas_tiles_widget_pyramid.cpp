#include "atlas_tiles_widget.hpp"

#include <QMetaObject>
#include <QPainter>
#include <QPointer>

#include <utility>

#include "screens/atlas/map/atlas_map_widget.hpp"

namespace rp::dashboard::atlas_tiles {

using rp::dashboard::atlas::AtlasMapWidget;
using rp::dashboard::atlas::MapView;

namespace {

std::vector<QImage> build_levels(const QImage& plate, const std::vector<PyramidLevel>& levels) {
  std::vector<QImage> out;
  out.reserve(levels.size());
  QImage prev = plate.convertToFormat(QImage::Format_ARGB32_Premultiplied);
  for (const auto& lv : levels) {
    if (lv.index > 0) {
      // Each level from the previous one: repeated smooth halving filters like a mipmap.
      prev = prev.scaled(lv.width, lv.height, Qt::IgnoreAspectRatio, Qt::SmoothTransformation);
    }
    out.push_back(prev);
  }
  return out;
}

}  // namespace

// ===========================================================================
// AtlasPlatePyramid
// ===========================================================================

AtlasPlatePyramid::AtlasPlatePyramid(QObject* parent) : QObject(parent) {}

AtlasPlatePyramid::~AtlasPlatePyramid() {
  ++generation_;
  if (worker_.joinable()) worker_.join();
  if (map_) map_->set_tile_overlay_provider(nullptr);
}

void AtlasPlatePyramid::attach(AtlasMapWidget* map) {
  map_ = map;
  if (!map_) return;
  QPointer<AtlasMapWidget> guard(map_);
  connect(map_, &AtlasMapWidget::plate_load_finished, this, [this, guard]() {
    if (!guard) return;
    ready_ = false;
    guard->set_tile_overlay_provider(nullptr);  // the map draws the plate until rebuilt
    emit ready_changed(false);
    build_from(guard->validated_plate());
  });
  connect(map_, &QObject::destroyed, this, [this]() { map_ = nullptr; });
  const QImage plate = map_->validated_plate();
  if (!plate.isNull()) build_from(plate);
}

void AtlasPlatePyramid::build_from(const QImage& plate) {
  const uint64_t gen = ++generation_;
  if (plate.isNull()) return;
  if (worker_.joinable()) worker_.join();
  const auto levels = pyramid_levels(plate.width(), plate.height());
  levels_ = levels;
  QPointer<AtlasPlatePyramid> self(this);
  worker_ = std::thread([this, self, gen, plate, levels]() {
    std::vector<QImage> images = build_levels(plate, levels);
    if (gen != generation_.load()) return;
    QMetaObject::invokeMethod(
        this,
        [this, self, gen, images = std::move(images)]() mutable {
          if (self) install(gen, std::move(images));
        },
        Qt::QueuedConnection);
  });
}

void AtlasPlatePyramid::build_now(const QImage& plate) {
  const uint64_t gen = ++generation_;
  if (worker_.joinable()) worker_.join();
  levels_ = pyramid_levels(plate.width(), plate.height());
  install(gen, build_levels(plate, levels_));
}

void AtlasPlatePyramid::install(uint64_t gen, std::vector<QImage> images) {
  if (gen != generation_.load()) return;
  images_ = std::move(images);
  ready_ = !images_.empty();
  if (map_ && ready_) {
    map_->set_tile_overlay_provider(
        [this](QPainter& p, const MapView& view, const QRect& viewport, int pw, int ph) {
          paint(p, view, viewport, pw, ph);
        },
        /*replaces_plate=*/true);
  }
  emit ready_changed(ready_);
}

QSize AtlasPlatePyramid::level_size(int i) const {
  if (i < 0 || i >= level_count()) return {};
  return images_[static_cast<std::size_t>(i)].size();
}

PyramidSnapshot AtlasPlatePyramid::snapshot() const {
  PyramidSnapshot s;
  if (!ready_ || images_.size() != levels_.size()) return s;
  s.levels = levels_;
  s.images = images_;
  return s;
}

int AtlasPlatePyramid::paint_snapshot(QPainter& p, const PyramidSnapshot& snap,
                                      const MapView& view, const QRect& viewport, int plate_w,
                                      int plate_h) {
  if (!snap.valid()) return -1;
  const std::size_t li = std::min(choose_level(snap.levels, view.zoom), snap.images.size() - 1);
  const LevelDraw d = visible_region(snap.levels[li], plate_w, plate_h, view, viewport.width(),
                                     viewport.height());
  if (!d.visible) return static_cast<int>(li);
  p.save();
  p.setRenderHint(QPainter::SmoothPixmapTransform, true);
  p.drawImage(QRectF(d.dst_x + viewport.left(), d.dst_y + viewport.top(), d.dst_w, d.dst_h),
              snap.images[li], QRectF(d.src_x, d.src_y, d.src_w, d.src_h));
  p.restore();
  return static_cast<int>(li);
}

void AtlasPlatePyramid::paint(QPainter& p, const MapView& view, const QRect& viewport, int plate_w,
                              int plate_h) {
  if (!ready_ || images_.empty()) return;
  const std::size_t li = std::min(choose_level(levels_, view.zoom), images_.size() - 1);
  const LevelDraw d = visible_region(levels_[li], plate_w, plate_h, view, viewport.width(),
                                     viewport.height());
  last_level_ = static_cast<int>(li);
  if (!d.visible) return;
  p.save();
  p.setRenderHint(QPainter::SmoothPixmapTransform, true);
  p.drawImage(QRectF(d.dst_x + viewport.left(), d.dst_y + viewport.top(), d.dst_w, d.dst_h),
              images_[li], QRectF(d.src_x, d.src_y, d.src_w, d.src_h));
  p.restore();
}

}  // namespace rp::dashboard::atlas_tiles
