#include "atlas_poster_export.hpp"

#include <QFont>
#include <QFontMetrics>
#include <QMetaObject>
#include <QPainter>
#include <QPointer>
#include <QSaveFile>

#include <algorithm>
#include <cmath>
#include <utility>

namespace rp::dashboard::atlas_tiles {

using rp::dashboard::atlas::AtlasMapWidget;
using rp::dashboard::atlas::MapView;

namespace {

std::vector<QImage> build_fallback_pyramid_images(const QImage& plate,
                                                  const std::vector<PyramidLevel>& levels) {
  std::vector<QImage> out;
  out.reserve(levels.size());
  QImage prev = plate.convertToFormat(QImage::Format_ARGB32_Premultiplied);
  for (const auto& lv : levels) {
    if (lv.index > 0) {
      prev = prev.scaled(lv.width, lv.height, Qt::IgnoreAspectRatio, Qt::SmoothTransformation);
    }
    out.push_back(prev);
  }
  return out;
}

void paint_caption_bar(QPainter& p, const QRect& bar, const PosterCaption& cap,
                       const QFont& base_font, bool safe_share) {
  p.save();
  p.setRenderHint(QPainter::Antialiasing, true);
  p.setRenderHint(QPainter::TextAntialiasing, true);

  // Dark Velvet footer strip with antique-gold top hairline.
  p.fillRect(bar, QColor(18, 13, 22));
  p.setPen(QPen(QColor(227, 184, 87, 155), std::max(1.0, bar.height() * 0.03)));
  p.drawLine(bar.left(), bar.top(), bar.right(), bar.top());

  const int pad_x = std::max(14, bar.height() / 2);
  const int badge_px = std::clamp(static_cast<int>(std::llround(bar.height() * 0.34)), 10, 30);
  const int text_px = std::clamp(static_cast<int>(std::llround(bar.height() * 0.36)), 10, 32);

  // Left badge: "INTERNAL ONLY" (always visible, unmistakable).
  QFont badge_f = base_font;
  badge_f.setBold(true);
  badge_f.setPixelSize(badge_px);
  const QFontMetrics bfm(badge_f);
  const QString badge_q = QString::fromStdString(cap.badge_text);
  const int bw = bfm.horizontalAdvance(badge_q) + std::max(16, badge_px);
  const int bh = std::clamp(static_cast<int>(std::llround(bar.height() * 0.62)), 20, bar.height() - 8);
  const QRect badge_rect(bar.left() + pad_x, bar.top() + (bar.height() - bh) / 2, bw, bh);

  p.setBrush(QColor(58, 22, 28, 240));
  p.setPen(QPen(QColor(235, 118, 102), std::max(1.2, bar.height() * 0.032)));
  p.drawRoundedRect(badge_rect, bh * 0.28, bh * 0.28);
  p.setFont(badge_f);
  p.setPen(QColor(255, 226, 214));
  p.drawText(badge_rect, Qt::AlignCenter, badge_q);

  // Right text: dimensions, zoom, and Safe Share indicator.
  QFont text_f = base_font;
  text_f.setBold(false);
  text_f.setPixelSize(text_px);
  const QFontMetrics tfm(text_f);
  const QString right_q = QString::fromStdString(cap.right_text);
  const int rw = tfm.horizontalAdvance(right_q) + 8;
  const QRect right_rect(bar.right() - pad_x - rw, bar.top(), rw, bar.height());
  p.setFont(text_f);
  p.setPen(safe_share ? QColor(246, 173, 120) : QColor(205, 196, 184));
  p.drawText(right_rect, Qt::AlignRight | Qt::AlignVCenter, right_q);

  // Left-middle text: date + plate SHA-256 hash.
  const int left_x = badge_rect.right() + std::max(12, pad_x / 2);
  const int left_w = std::max(40, right_rect.left() - left_x - 12);
  const QString left_q =
      tfm.elidedText(QString::fromStdString(cap.left_text), Qt::ElideRight, left_w);
  p.setPen(QColor(242, 236, 226));
  p.drawText(QRect(left_x, bar.top(), left_w, bar.height()), Qt::AlignLeft | Qt::AlignVCenter,
             left_q);

  p.restore();
}

}  // namespace

QImage render_poster_image(const AtlasMapWidget::ExportSnapshot& map_snap,
                           const PyramidSnapshot& pyramid_snap,
                           const PosterExportSpec& spec,
                           QString* error_out,
                           const std::function<void(int, const QString&)>& on_progress,
                           const std::atomic<bool>* cancel_flag) {
  auto fail = [&](const QString& msg) -> QImage {
    if (error_out) *error_out = msg;
    return {};
  };
  auto cancelled = [&]() -> bool { return cancel_flag && cancel_flag->load(); };
  auto report = [&](int pct, const QString& stage) {
    if (on_progress) on_progress(pct, stage);
  };

  if (!map_snap.plate_valid || map_snap.plate_image.isNull()) {
    return fail(QStringLiteral(
        "Refusing to export poster: locked world map plate failed SHA-256 or dimension check."));
  }
  if (cancelled()) return fail(QStringLiteral("Export cancelled."));

  PosterExportSpec resolved = spec;
  resolved.plate_w = map_snap.plate_image.width();
  resolved.plate_h = map_snap.plate_image.height();
  if (resolved.plate_sha256.empty()) resolved.plate_sha256 = map_snap.plate_sha256;
  // Never downgrade Safe Share below the snapshot's enforced Safe Share state!
  resolved.safe_share = resolved.safe_share || map_snap.safe_share;

  const PosterGeometry geom = compute_poster_geometry(resolved);
  if (!geom.valid) {
    return fail(QString::fromStdString(geom.error));
  }

  report(10, QStringLiteral("Preparing plate pyramid…"));
  if (cancelled()) return fail(QStringLiteral("Export cancelled."));

  PyramidSnapshot pyr = pyramid_snap;
  if (!pyr.valid()) {
    pyr.levels = pyramid_levels(resolved.plate_w, resolved.plate_h);
    pyr.images = build_fallback_pyramid_images(map_snap.plate_image, pyr.levels);
  }
  if (cancelled()) return fail(QStringLiteral("Export cancelled."));

  report(20, QStringLiteral("Allocating %1×%2 poster canvas…").arg(geom.out_w).arg(geom.out_h));
  QImage canvas(geom.out_w, geom.out_h, QImage::Format_ARGB32_Premultiplied);
  if (canvas.isNull()) {
    return fail(QStringLiteral("Failed to allocate %1×%2 export image.").arg(geom.out_w).arg(geom.out_h));
  }
  canvas.fill(QColor(20, 17, 25));

  AtlasMapWidget::ExportSnapshot eff_snap = map_snap;
  if (resolved.safe_share && !eff_snap.safe_share) {
    // Defense in depth: strip any unmasked portrait cached for non-T0 characters if the user
    // enabled Safe Share inside the Export dialog while the live map had it off!
    eff_snap.safe_share = true;
    for (auto it = eff_snap.portrait_cache.begin(); it != eff_snap.portrait_cache.end();) {
      const auto* ch = eff_snap.model.find_character(it.key().toStdString());
      if (!ch || !rp::dashboard::atlas::is_tier_t0(ch->portrait.tier)) {
        it = eff_snap.portrait_cache.erase(it);
      } else {
        ++it;
      }
    }
  }

  const rp::dashboard::atlas::TileOverlayProvider plate_cb =
      [&pyr, &geom](QPainter& painter, const MapView& /*logical_view*/, const QRect& /*vp*/,
                    int pw, int ph) {
        // Sample directly from the plate pyramid at full output pixel resolution!
        painter.save();
        painter.resetTransform();
        AtlasPlatePyramid::paint_snapshot(painter, pyr, geom.plate_pixel_view,
                                          QRect(0, 0, geom.out_w, geom.map_h), pw, ph);
        painter.restore();
      };

  QPainter painter(&canvas);
  painter.setClipRect(QRect(0, 0, geom.out_w, geom.map_h));

  AtlasMapWidget::render_export_snapshot(
      painter, eff_snap, geom.logical_view, QRectF(0.0, 0.0, geom.logical_w, geom.logical_h),
      geom.scale, plate_cb, resolved.include_legend,
      [&](int sub_pct, const QString& stage) {
        // Map 0..100 from scene render into 25..85 overall progress.
        const int overall = 25 + (std::clamp(sub_pct, 0, 100) * 60) / 100;
        report(overall, stage);
      },
      cancel_flag);

  if (cancelled()) {
    painter.end();
    return fail(QStringLiteral("Export cancelled."));
  }

  report(88, QStringLiteral("Drawing caption block…"));
  painter.setClipping(false);
  painter.resetTransform();
  const PosterCaption cap = format_poster_caption(resolved, geom);
  paint_caption_bar(painter, QRect(0, geom.map_h, geom.out_w, geom.caption_h), cap,
                    eff_snap.base_font, eff_snap.safe_share);
  painter.end();

  report(92, QStringLiteral("Render complete."));
  return canvas;
}

bool save_poster_png(const QImage& image,
                     const std::filesystem::path& target_path,
                     const std::filesystem::path& repo_root,
                     QString* error_out) {
  if (image.isNull()) {
    if (error_out) *error_out = QStringLiteral("Cannot save empty poster image.");
    return false;
  }
  std::string path_err;
  if (!validate_poster_export_path(target_path, repo_root, &path_err)) {
    if (error_out) *error_out = QString::fromStdString(path_err);
    return false;
  }

  std::error_code ec;
  const auto parent_dir = target_path.parent_path();
  if (!parent_dir.empty()) {
    std::filesystem::create_directories(parent_dir, ec);
    if (ec) {
      if (error_out) {
        *error_out = QStringLiteral("Could not create export directory %1: %2")
                         .arg(QString::fromStdString(parent_dir.string()), QString::fromStdString(ec.message()));
      }
      return false;
    }
  }

  QSaveFile out(QString::fromStdString(target_path.string()));
  if (!out.open(QIODevice::WriteOnly)) {
    if (error_out) *error_out = out.errorString();
    return false;
  }
  if (!image.save(&out, "PNG")) {
    out.cancelWriting();
    if (error_out) *error_out = QStringLiteral("PNG encoding failed.");
    return false;
  }
  if (!out.commit()) {
    if (error_out) *error_out = out.errorString();
    return false;
  }
  return true;
}

// ===========================================================================
// AtlasPosterExporter
// ===========================================================================

AtlasPosterExporter::AtlasPosterExporter(QObject* parent) : QObject(parent) {}

AtlasPosterExporter::~AtlasPosterExporter() {
  cancel();
  join_worker();
}

void AtlasPosterExporter::join_worker() {
  if (worker_.joinable()) worker_.join();
}

void AtlasPosterExporter::cancel() {
  cancel_requested_.store(true);
  job_gen_.fetch_add(1);
}

void AtlasPosterExporter::start_export(AtlasMapWidget::ExportSnapshot map_snap,
                                       PyramidSnapshot pyramid_snap,
                                       PosterExportSpec spec,
                                       std::filesystem::path target_path,
                                       std::filesystem::path repo_root) {
  cancel();
  join_worker();

  const uint64_t gen = job_gen_.fetch_add(1) + 1;
  cancel_requested_.store(false);
  running_.store(true);

  QPointer<AtlasPosterExporter> self(this);
  worker_ = std::thread([this, self, gen, map_snap = std::move(map_snap),
                         pyramid_snap = std::move(pyramid_snap), spec = std::move(spec),
                         target_path = std::move(target_path),
                         repo_root = std::move(repo_root)]() mutable {
    auto emit_progress = [&](int pct, const QString& stage) {
      if (!self || gen != job_gen_.load()) return;
      QMetaObject::invokeMethod(
          self,
          [self, gen, pct, stage]() {
            if (!self || gen != self->job_gen_.load()) return;
            emit self->progress_changed(pct, stage);
          },
          Qt::QueuedConnection);
    };

    QString err;
    QImage img = render_poster_image(map_snap, pyramid_snap, spec, &err, emit_progress,
                                     &cancel_requested_);
    bool ok = false;
    if (!img.isNull() && !cancel_requested_.load()) {
      emit_progress(94, QStringLiteral("Writing PNG to disk…"));
      ok = save_poster_png(img, target_path, repo_root, &err);
      if (ok) emit_progress(100, QStringLiteral("Export complete."));
    }

    running_.store(false);
    const QString out_q = ok ? QString::fromStdString(target_path.string()) : QString();
    if (!self) return;
    QMetaObject::invokeMethod(
        self,
        [self, gen, ok, out_q, err]() {
          if (!self || gen != self->job_gen_.load()) return;
          emit self->finished(ok, out_q, err);
        },
        Qt::QueuedConnection);
  });
}

}  // namespace rp::dashboard::atlas_tiles
