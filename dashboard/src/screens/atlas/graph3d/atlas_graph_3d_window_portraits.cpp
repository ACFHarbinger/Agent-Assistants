// Portrait medallions: image provider, controller rendering and portrait loading.
#include "screens/atlas/graph3d/atlas_graph_3d_window.hpp"

#include <QCloseEvent>
#include <QColor>
#include <QFileInfo>
#include <QFont>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QImageReader>
#include <QKeySequence>
#include <QLabel>
#include <QPainter>
#include <QPainterPath>
#include <QPen>
#include <QPushButton>
#include <QQmlContext>
#include <QQmlEngine>
#include <QQmlError>
#include <QQuickWidget>
#include <QRadialGradient>
#include <QShortcut>
#include <QUrl>
#include <QUrlQuery>
#include <QVBoxLayout>
#include <QVariantMap>

#include <algorithm>
#include <cmath>
#include <utility>

#include "net/api_client.hpp"

namespace rp::dashboard::atlas_graph_3d {

namespace {

constexpr int kPortraitTexSize = 160;

QImage build_safe_mask_placeholder(const QString& monogram) {
  QImage img(kPortraitTexSize, kPortraitTexSize, QImage::Format_ARGB32_Premultiplied);
  img.fill(Qt::transparent);
  QPainter p(&img);
  p.setRenderHint(QPainter::Antialiasing, true);

  QRadialGradient bg(kPortraitTexSize * 0.5, kPortraitTexSize * 0.45, kPortraitTexSize * 0.5);
  bg.setColorAt(0.0, QColor("#2a2433"));
  bg.setColorAt(1.0, QColor("#141118"));
  p.setBrush(bg);
  p.setPen(Qt::NoPen);
  p.drawEllipse(0, 0, kPortraitTexSize, kPortraitTexSize);

  // Subtle diagonal hatch + T0 SAFE shield label.
  p.setPen(QPen(QColor(158, 134, 196, 48), 2.0));
  for (int i = -kPortraitTexSize; i < kPortraitTexSize * 2; i += 16) {
    p.drawLine(i, 0, i - kPortraitTexSize, kPortraitTexSize);
  }

  QFont f;
  f.setPixelSize(34);
  f.setBold(true);
  p.setFont(f);
  p.setPen(QColor("#d9c8f4"));
  p.drawText(QRect(0, 26, kPortraitTexSize, 62), Qt::AlignCenter,
             monogram.isEmpty() ? QStringLiteral("?") : monogram);

  QFont sub;
  sub.setPixelSize(13);
  sub.setBold(true);
  p.setFont(sub);
  p.setPen(QColor("#a678e2"));
  p.drawText(QRect(0, 96, kPortraitTexSize, 26), Qt::AlignCenter, QStringLiteral("T0 MASK"));
  return img;
}

}  // namespace

// ===========================================================================
// AtlasPortraitImageProvider
// ===========================================================================
AtlasPortraitImageProvider::AtlasPortraitImageProvider()
    : QQuickImageProvider(QQuickImageProvider::Image) {}

void AtlasPortraitImageProvider::set_layout(const Graph3DLayout& layout) {
  meta_.clear();
  for (const auto& n : layout.nodes) {
    NodeVisualMeta m;
    m.display = QString::fromStdString(n.display);
    m.kind = QString::fromStdString(n.kind);
    m.monogram = QString::fromStdString(n.monogram);
    m.accent_hex = QString::fromStdString(n.accent_hex);
    m.conf = n.confidence_visual;
    m.has_portrait = n.has_portrait;
    meta_.insert(QString::fromStdString(n.id), m);
  }
}

void AtlasPortraitImageProvider::set_portrait_image(const QString& id, const QImage& img,
                                                    bool masked) {
  PortraitCacheEntry entry;
  entry.image = img;
  entry.masked = masked;
  entry.loaded = !img.isNull();
  cache_.insert(id, entry);
}

void AtlasPortraitImageProvider::clear_portraits() { cache_.clear(); }

QImage AtlasPortraitImageProvider::requestImage(const QString& raw_id, QSize* size,
                                                const QSize& requested_size) {
  Q_UNUSED(requested_size);
  const QUrl u(QStringLiteral("image://atlas_portraits/") + raw_id);
  QString node_id = u.path();
  if (node_id.startsWith('/')) node_id.remove(0, 1);
  const QUrlQuery q(u);
  const bool selected = (q.queryItemValue(QStringLiteral("selected")) == QStringLiteral("1"));
  const bool safe = (q.queryItemValue(QStringLiteral("safe")) == QStringLiteral("1"));

  const NodeVisualMeta meta = meta_.value(node_id);
  const QColor accent(meta.accent_hex.isEmpty() ? QStringLiteral("#8c7565") : meta.accent_hex);

  QImage out(kPortraitTexSize, kPortraitTexSize, QImage::Format_ARGB32_Premultiplied);
  out.fill(Qt::transparent);

  QPainter p(&out);
  p.setRenderHint(QPainter::Antialiasing, true);
  p.setRenderHint(QPainter::SmoothPixmapTransform, true);

  const qreal pad = selected ? 14.0 : 10.0;
  const QRectF disc(pad, pad, kPortraitTexSize - 2.0 * pad, kPortraitTexSize - 2.0 * pad);

  // Outer luminous halo when selected.
  if (selected) {
    QRadialGradient glow(kPortraitTexSize * 0.5, kPortraitTexSize * 0.5, kPortraitTexSize * 0.5);
    glow.setColorAt(0.72, QColor(246, 211, 123, 185));
    glow.setColorAt(0.92, QColor(246, 211, 123, 70));
    glow.setColorAt(1.0, QColor(246, 211, 123, 0));
    p.setPen(Qt::NoPen);
    p.setBrush(glow);
    p.drawEllipse(QRectF(1.0, 1.0, kPortraitTexSize - 2.0, kPortraitTexSize - 2.0));
  }

  // Dark obsidian base disc.
  QRadialGradient disc_bg(disc.center().x(), disc.center().y() - 12.0, disc.width() * 0.65);
  disc_bg.setColorAt(0.0, QColor("#2c211b"));
  disc_bg.setColorAt(1.0, QColor("#140e0c"));
  p.setPen(Qt::NoPen);
  p.setBrush(disc_bg);
  p.drawEllipse(disc);

  // Portrait image (or masked / monogram fallback) clipped cleanly inside the circular frame.
  const QRectF inner = disc.adjusted(4.0, 4.0, -4.0, -4.0);
  const auto it = cache_.constFind(node_id);
  if (it != cache_.constEnd() && it->loaded && !it->image.isNull()) {
    QPainterPath clip;
    clip.addEllipse(inner);
    p.save();
    p.setClipPath(clip);
    const QImage& src = it->image;
    // Top-weighted square face crop so character heads frame naturally in circles.
    const int side = std::min(src.width(), src.height());
    const int sx = (src.width() - side) / 2;
    const int sy = std::min(std::max(0, (src.height() - side) / 6), src.height() - side);
    p.drawImage(inner, src, QRect(sx, sy, side, side));
    p.restore();
  } else if (safe && meta.has_portrait) {
    QPainterPath clip;
    clip.addEllipse(inner);
    p.save();
    p.setClipPath(clip);
    p.drawImage(inner, build_safe_mask_placeholder(meta.monogram));
    p.restore();
  } else {
    // Rich monogram / "?" mystery medallion.
    QRadialGradient mg(inner.center().x(), inner.center().y() - 10.0, inner.width() * 0.6);
    QColor c0 = accent;
    c0.setAlpha(68);
    mg.setColorAt(0.0, c0);
    mg.setColorAt(1.0, QColor(20, 14, 12, 235));
    p.setBrush(mg);
    p.setPen(Qt::NoPen);
    p.drawEllipse(inner);

    QFont mf;
    mf.setPixelSize(meta.monogram == QStringLiteral("?") ? 56 : 44);
    mf.setBold(true);
    p.setFont(mf);
    p.setPen(selected ? QColor("#fff4d6") : QColor("#f2e3d0"));
    p.drawText(inner, Qt::AlignCenter,
               meta.monogram.isEmpty() ? QStringLiteral("?") : meta.monogram);
  }

  // Confidence-coded rim (Roadmap Rule 3):
  //   Decided  -> solid accent rim
  //   Inferred -> dashed amber rim
  //   Open     -> dotted slate rim
  QPen rim_pen(selected ? QColor("#f6d37b") : accent, selected ? 6.0 : 5.0);
  rim_pen.setCapStyle(Qt::RoundCap);
  if (meta.conf == ConfidenceVisual::Inferred) {
    rim_pen.setStyle(Qt::DashLine);
    rim_pen.setDashPattern({4.0, 2.5});
  } else if (meta.conf == ConfidenceVisual::Open) {
    rim_pen.setStyle(Qt::DotLine);
    rim_pen.setDashPattern({1.4, 2.4});
  }
  p.setBrush(Qt::NoBrush);
  p.setPen(rim_pen);
  p.drawEllipse(disc.adjusted(2.5, 2.5, -2.5, -2.5));

  if (size) *size = out.size();
  return out;
}

void Graph3DController::set_portrait_image(const QString& id, const QImage& img, bool masked) {
  PortraitCacheEntry entry;
  entry.image = img;
  entry.masked = masked;
  entry.loaded = !img.isNull();
  portrait_cache_.insert(id, entry);
  ++texture_rev_;
  rebuild_scene();
}

void Graph3DController::clear_portraits() {
  portrait_cache_.clear();
  ++texture_rev_;
  rebuild_scene();
}

QImage Graph3DController::medallion_image_for(const QString& id) const {
  const int ni = find_node_3d_index(layout_, id.toStdString());
  if (ni < 0) return {};
  const auto& n = layout_.nodes[static_cast<std::size_t>(ni)];
  const bool is_sel = (!filter_.selected_id.empty() &&
                       (n.id == filter_.selected_id || n.mermaid_id == filter_.selected_id));
  return render_medallion(n, is_sel);
}

QImage Graph3DController::render_medallion(const Graph3DNode& node, bool selected) const {
  const QString nid = QString::fromStdString(node.id);
  const QColor accent(node.accent_hex.empty() ? QStringLiteral("#8c7565")
                                              : QString::fromStdString(node.accent_hex));

  QImage out(kPortraitTexSize, kPortraitTexSize, QImage::Format_RGBA8888_Premultiplied);
  out.fill(Qt::transparent);

  QPainter p(&out);
  p.setRenderHint(QPainter::Antialiasing, true);
  p.setRenderHint(QPainter::SmoothPixmapTransform, true);

  const qreal pad = selected ? 14.0 : 9.0;
  const QRectF disc(pad, pad, kPortraitTexSize - 2.0 * pad, kPortraitTexSize - 2.0 * pad);

  if (selected) {
    QRadialGradient glow(kPortraitTexSize * 0.5, kPortraitTexSize * 0.5, kPortraitTexSize * 0.5);
    glow.setColorAt(0.72, QColor(246, 211, 123, 210));
    glow.setColorAt(0.92, QColor(246, 211, 123, 85));
    glow.setColorAt(1.0, QColor(246, 211, 123, 0));
    p.setPen(Qt::NoPen);
    p.setBrush(glow);
    p.drawEllipse(QRectF(1.0, 1.0, kPortraitTexSize - 2.0, kPortraitTexSize - 2.0));
  }

  QRadialGradient disc_bg(disc.center().x(), disc.center().y() - 12.0, disc.width() * 0.65);
  disc_bg.setColorAt(0.0, QColor("#2c211b"));
  disc_bg.setColorAt(1.0, QColor("#140e0c"));
  p.setPen(Qt::NoPen);
  p.setBrush(disc_bg);
  p.drawEllipse(disc);

  const QRectF inner = disc.adjusted(4.5, 4.5, -4.5, -4.5);
  const auto it = portrait_cache_.constFind(nid);
  if (it != portrait_cache_.constEnd() && it->loaded && !it->image.isNull()) {
    QPainterPath clip;
    clip.addEllipse(inner);
    p.save();
    p.setClipPath(clip);
    const QImage& src = it->image;
    // Top-weighted square face crop so character heads frame naturally in circular medallions.
    const int side = std::min(src.width(), src.height());
    const int sx = (src.width() - side) / 2;
    const int sy = std::min(std::max(0, (src.height() - side) / 8), src.height() - side);
    p.drawImage(inner, src, QRect(sx, sy, side, side));
    p.restore();
  } else if (safe_share_ && node.has_portrait) {
    QPainterPath clip;
    clip.addEllipse(inner);
    p.save();
    p.setClipPath(clip);
    p.drawImage(inner, build_safe_mask_placeholder(QString::fromStdString(node.monogram)));
    p.restore();
  } else {
    QRadialGradient mg(inner.center().x(), inner.center().y() - 10.0, inner.width() * 0.6);
    QColor c0 = accent;
    c0.setAlpha(85);
    mg.setColorAt(0.0, c0);
    mg.setColorAt(1.0, QColor(20, 14, 12, 240));
    p.setBrush(mg);
    p.setPen(Qt::NoPen);
    p.drawEllipse(inner);

    const QString mono = QString::fromStdString(node.monogram.empty() ? "?" : node.monogram);
    QFont mf;
    mf.setPixelSize(mono == QStringLiteral("?") ? 56 : 44);
    mf.setBold(true);
    p.setFont(mf);
    p.setPen(selected ? QColor("#fff4d6") : QColor("#f2e3d0"));
    p.drawText(inner, Qt::AlignCenter, mono);
  }

  // Confidence-coded rim (Roadmap Rule 3).
  QPen rim_pen(selected ? QColor("#f6d37b") : accent, selected ? 6.5 : 5.5);
  rim_pen.setCapStyle(Qt::RoundCap);
  if (node.confidence_visual == ConfidenceVisual::Inferred) {
    rim_pen.setStyle(Qt::DashLine);
    rim_pen.setDashPattern({3.8, 2.4});
  } else if (node.confidence_visual == ConfidenceVisual::Open) {
    rim_pen.setStyle(Qt::DotLine);
    rim_pen.setDashPattern({1.3, 2.3});
  }
  p.setBrush(Qt::NoBrush);
  p.setPen(rim_pen);
  p.drawEllipse(disc.adjusted(2.5, 2.5, -2.5, -2.5));
  p.end();

  return out.convertToFormat(QImage::Format_RGBA8888);
}

void AtlasGraph3DWindow::load_portraits() {
  const uint64_t gen = ++portrait_fetch_gen_;
  const auto& layout = controller_->layout();

  if (api_) {
    // Live server mode: ALWAYS request `/lore/portrait/<id>?size=thumb&safe=0|1` so the
    // control server enforces Rule 7 masking server-side.
    for (const auto& n : layout.nodes) {
      if (!n.has_portrait) continue;
      const QString nid = QString::fromStdString(n.id);
      rp::dashboard::ApiRequest request;
      request.path =
          QString::fromStdString(build_portrait_request_path(n.id, safe_share_, "thumb"));
      request.parse_json = false;
      const bool req_safe = safe_share_;
      // The control client outlives this pop-out. Drop replies after its destruction.
      api_->send(request, this, [this, gen, nid, req_safe](const rp::dashboard::ApiResponse& resp) {
        if (gen != portrait_fetch_gen_) return;
        if (!resp.ok || resp.raw_body.isEmpty()) return;
        QImage img;
        if (!img.loadFromData(resp.raw_body)) return;
        if (portrait_provider_) portrait_provider_->set_portrait_image(nid, img, req_safe);
        controller_->set_portrait_image(nid, img, req_safe);
      });
    }
    return;
  }

  // Offline / standalone demo fallback (no control server attached):
  // Still enforces Rule 7 locally — if safe_share_ is ON and tier != "T0", never load raw image!
  for (const auto& n : layout.nodes) {
    if (!n.has_portrait || n.portrait_path.empty()) continue;
    apply_offline_portrait(n);
  }
}

void AtlasGraph3DWindow::apply_offline_portrait(const Graph3DNode& node) {
  const QString nid = QString::fromStdString(node.id);
  if (safe_share_ && node.portrait_tier != "T0") {
    const QImage masked = build_safe_mask_placeholder(QString::fromStdString(node.monogram));
    if (portrait_provider_) portrait_provider_->set_portrait_image(nid, masked, true);
    controller_->set_portrait_image(nid, masked, true);
    return;
  }
  if (repo_root_.empty()) return;
  const auto resolved =
      rp::dashboard::atlas_shell::resolve_source_path(repo_root_, node.portrait_path);
  if (!resolved.ok || !resolved.exists) return;

  // Decode-time downscale to 256px max so loading 17 stills is instant and low-RAM.
  QImageReader reader(QString::fromStdString(resolved.absolute_path.string()));
  reader.setAutoTransform(true);
  const QSize orig = reader.size();
  if (orig.isValid() && (orig.width() > 256 || orig.height() > 256)) {
    reader.setScaledSize(orig.scaled(256, 256, Qt::KeepAspectRatio));
  }
  const QImage img = reader.read();
  if (!img.isNull()) {
    if (portrait_provider_) portrait_provider_->set_portrait_image(nid, img, false);
    controller_->set_portrait_image(nid, img, false);
  }
}

}  // namespace rp::dashboard::atlas_graph_3d
