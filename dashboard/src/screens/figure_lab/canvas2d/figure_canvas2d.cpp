// FigureCanvas2D: state, readings and the throttled warp preview.

#include "screens/figure_lab/canvas2d/figure_canvas2d.hpp"

#include <algorithm>
#include <cmath>

#include "screens/figure_lab/canvas2d/canvas2d_warp.hpp"

namespace rp::dashboard::figure_lab {

namespace {

constexpr int kWarpDelayMs = 30;   // at most ~30 previews a second while dragging
constexpr int kIdleDelayMs = 180;  // full-quality render after the last fast one
constexpr int kFastMaxSide = 900;  // longest side of a fast preview, in px

PixelBuffer buffer_of(const QImage& image) {
  return PixelBuffer{reinterpret_cast<const std::uint32_t*>(image.constBits()), image.width(),
                     image.height(), static_cast<int>(image.bytesPerLine() / 4)};
}

}  // namespace

FigureCanvas2D::FigureCanvas2D(QWidget* parent) : QWidget(parent) {
  setMouseTracking(true);
  setFocusPolicy(Qt::StrongFocus);
  setAttribute(Qt::WA_OpaquePaintEvent);
  warp_timer_.setSingleShot(true);
  warp_timer_.setInterval(kWarpDelayMs);
  idle_timer_.setSingleShot(true);
  idle_timer_.setInterval(kIdleDelayMs);
  connect(&warp_timer_, &QTimer::timeout, this, [this] {
    const bool fast = profileEditActive() || drag_.drag != Drag::None;
    renderPreview(fast);
    if (fast) idle_timer_.start();
    update();
  });
  connect(&idle_timer_, &QTimer::timeout, this, [this] {
    if (profileEditActive() || drag_.drag != Drag::None) {
      idle_timer_.start();
      return;
    }
    if (!preview_full_) {
      renderPreview(false);
      update();
    }
  });
  recompute();
}

FigureCanvas2D::~FigureCanvas2D() = default;

// ---- inputs ---------------------------------------------------------------------------

void FigureCanvas2D::setImage(const QImage& image) {
  guides_ = {};
  drag_ = {};
  source_ = image.isNull() ? QImage() : image.convertToFormat(QImage::Format_ARGB32_Premultiplied);
  has_alpha_ = !source_.isNull() && image.hasAlphaChannel() && has_transparency(buffer_of(source_));
  landmarks_ = default_landmarks(source_.width(), source_.height(), profile_);
  edges_ = BandEdges{};
  preview_ = QImage();
  preview_full_ = false;
  fitted_ = true;
  fitToView();
  recompute();
  requestWarp();
  emit landmarksChanged();
  emit measurementsChanged();
}

void FigureCanvas2D::setSide(bool side) {
  if (side == side_) return;
  side_ = side;
  recompute();
  requestWarp();
  emit measurementsChanged();
}

void FigureCanvas2D::setTargets(const CardTargets& targets) {
  targets_ = targets;
  recompute();
  update();
  emit measurementsChanged();
}

void FigureCanvas2D::setProfile(const FigureProfile& profile) {
  profile_ = profile;
  const auto bands_before = landmarks_.bands;
  syncUnplacedBands();
  recompute();
  requestWarp();
  if (bands_before != landmarks_.bands) emit landmarksChanged();
  emit measurementsChanged();
}

FigureProfile FigureCanvas2D::effectiveProfile() const {
  return effective_profile(profile_, landmarks_);
}

void FigureCanvas2D::setGhost(bool on, double opacity) {
  ghost_ = on;
  ghost_opacity_ = std::clamp(opacity, 0.0, 1.0);
  update();
}

void FigureCanvas2D::setOverlay(bool on) {
  overlay_ = on;
  update();
}

// ---- frozen ruler -----------------------------------------------------------------------

void FigureCanvas2D::beginProfileEdit() {
  frozen_.begin(liveRuler());
  recompute();
  update();
}

void FigureCanvas2D::endProfileEdit() {
  frozen_.end();
  recompute();
  requestWarp();
  emit measurementsChanged();
}

RulerScale FigureCanvas2D::liveRuler() const { return ruler_scale(landmarks_, targets_); }

RulerScale FigureCanvas2D::ruler() const { return frozen_.effective(liveRuler()); }

// ---- landmarks ----------------------------------------------------------------------------

void FigureCanvas2D::setLandmarks(const CanvasLandmarks& landmarks) {
  landmarks_ = landmarks;
  syncUnplacedBands();
  recompute();
  requestWarp();
  emit landmarksChanged();
  emit measurementsChanged();
}

bool FigureCanvas2D::setLandmarksJson(const QJsonObject& json, QString* error) {
  const auto lm = landmarks_from_json(json, error);
  if (!lm) return false;
  setLandmarks(*lm);
  return true;
}

void FigureCanvas2D::resetLandmarks() {
  guides_ = {};
  emit guidesEdited();
  setLandmarks(default_landmarks(source_.width(), source_.height(), profile_));
}

void FigureCanvas2D::setArtTools(bool enabled) {
  if (enabled == art_tools_) return;
  art_tools_ = enabled;
  if (fitted_) fitToView();
  requestWarp();
}

void FigureCanvas2D::setArtGuides(const ArtGuides& guides) {
  guides_ = guides;
  update();
}

void FigureCanvas2D::setReference(double height_cm, double tolerance) {
  reference_cm_ = height_cm;
  tolerance_ = tolerance;
  update();
}

void FigureCanvas2D::setSilhouette(const QImage& mask, const ImageFrame& frame) {
  silhouette_ = mask;
  silhouette_frame_ = frame;
  update();
}

void FigureCanvas2D::setSilhouetteOpacity(double opacity) {
  silhouette_opacity_ = std::clamp(opacity, 0.0, 1.0);
  update();
}

void FigureCanvas2D::setBandEdges(const BandEdges& edges) {
  edges_ = edges;
  recompute();
  update();
  emit landmarksChanged();
  emit measurementsChanged();
}

void FigureCanvas2D::clearBandEdges() { setBandEdges(BandEdges{}); }

bool FigureCanvas2D::autoFitEdges(Band band) {
  if (!has_alpha_ || source_.isNull()) return false;
  const int row = static_cast<int>(
      std::floor(band_row(landmarks_.frame, landmarks_.bands[static_cast<int>(band)])));
  const AlphaRowFit fit = fit_edges_from_alpha(buffer_of(source_), row, landmarks_.frame.centre_x);
  if (!fit.left || !fit.right) return false;
  EdgeHandles& e = edges_[static_cast<int>(band)];
  e.left = fit.left;
  e.right = fit.right;
  e.from_alpha = true;
  e.alpha_spans = fit.spans;
  recompute();
  update();
  emit landmarksChanged();
  emit measurementsChanged();
  return true;
}

int FigureCanvas2D::autoFitAllEdges() {
  int n = 0;
  for (Band b : kBands) n += autoFitEdges(b) ? 1 : 0;
  return n;
}

void FigureCanvas2D::syncUnplacedBands() {
  for (Band b : kBands) {
    if (!landmarks_.band_placed(b)) {
      landmarks_.bands[static_cast<int>(b)] = profile_.band_at[static_cast<int>(b)];
    }
  }
  // Placed bands win; the effective profile's order clamp is the one to show.
  landmarks_.bands = effectiveProfile().band_at;
}

// ---- readings -----------------------------------------------------------------------------

void FigureCanvas2D::refitAlphaEdges() {
  if (source_.isNull()) return;
  for (Band b : kBands) {
    EdgeHandles& e = edges_[static_cast<int>(b)];
    if (!e.from_alpha) continue;
    const int row = static_cast<int>(
        std::floor(band_row(landmarks_.frame, landmarks_.bands[static_cast<int>(b)])));
    const AlphaRowFit fit =
        fit_edges_from_alpha(buffer_of(source_), row, landmarks_.frame.centre_x);
    if (fit.left && fit.right) {
      e.left = fit.left;
      e.right = fit.right;
      e.alpha_spans = fit.spans;
    } else {
      e = EdgeHandles{};  // nothing under the centre line there: no reading, not old numbers
    }
  }
}

void FigureCanvas2D::recompute() {
  // An alpha fit belongs to its row: when the band, crown, floor or centre moves, fit again.
  refitAlphaEdges();
  const RulerScale r = ruler();
  before_ = read_bands(landmarks_, edges_, targets_, r, side_);
  after_ = preview_bands(before_, effectiveProfile(), side_);
}

QString FigureCanvas2D::pixelBudgetText() const {
  return QString::fromStdString(pixel_budget_text(ruler(), zoom_));
}

QStringList FigureCanvas2D::readingLines() const {
  QStringList lines;
  const bool changed = !effectiveProfile().is_identity();
  for (Band b : kBands) {
    const BandReading& before = before_[static_cast<int>(b)];
    QString line = QString::fromStdString(format_reading(before, side_));
    if (changed && before.has_reading) {
      const BandReading& after = after_[static_cast<int>(b)];
      line += QStringLiteral(" | preview %1 px").arg(reading_units(after), 0, 'f', 0);
      if (const auto cm = reading_cm(after)) line += QStringLiteral(" = %1 cm").arg(*cm, 0, 'f', 1);
    }
    lines << line;
  }
  const auto ratio_text = [&](Band num, Band den, const QString& label) {
    const auto before = band_ratio(before_, num, den);
    if (!before) return label + QStringLiteral(": -");
    QString text = label + QStringLiteral(": %1").arg(*before, 0, 'f', 3);
    if (changed) {
      if (const auto after = band_ratio(after_, num, den)) {
        text += QStringLiteral(" -> %1").arg(*after, 0, 'f', 3);
      }
    }
    return text;
  };
  lines << ratio_text(Band::Waist, Band::Hips, QStringLiteral("waist:hips")) + QStringLiteral("   ") +
               ratio_text(Band::Bust, Band::Waist, QStringLiteral("bust:waist"));
  return lines;
}

// ---- view ---------------------------------------------------------------------------------

QPointF FigureCanvas2D::imageToWidget(QPointF p) const { return offset_ + p * zoom_; }

QPointF FigureCanvas2D::widgetToImage(QPointF p) const {
  return zoom_ > 0 ? (p - offset_) / zoom_ : QPointF();
}

void FigureCanvas2D::fitToView() {
  fitted_ = true;
  if (source_.isNull() || width() <= 0 || height() <= 0) {
    zoom_ = 1.0;
    offset_ = QPointF();
    update();
    return;
  }
  const double margin = 12.0;
  const double reserve = art_tools_ ? 0.10 : 0.;
  const double zx = (width() - 2 * margin) / (source_.width() * (1 + reserve));
  const double zy = (height() - 2 * margin) / (source_.height() * (1 + reserve));
  zoom_ = std::max(0.01, std::min(zx, zy));
  offset_ = QPointF((width() - source_.width() * zoom_) / 2.0,
                    (height() - source_.height() * zoom_ * (1 - reserve)) / 2.0);
  update();
}

void FigureCanvas2D::setZoom(double zoom) { zoomAbout(zoom, QPointF(width() / 2.0, height() / 2.0)); }

void FigureCanvas2D::zoomAbout(double new_zoom, QPointF anchor) {
  new_zoom = std::clamp(new_zoom, 0.02, 40.0);
  const QPointF image_anchor = widgetToImage(anchor);
  zoom_ = new_zoom;
  offset_ = anchor - image_anchor * zoom_;
  fitted_ = false;
  update();
}

// ---- preview ------------------------------------------------------------------------------

void FigureCanvas2D::requestWarp() {
  preview_full_ = false;
  if (!warp_timer_.isActive()) warp_timer_.start();
  update();
}

void FigureCanvas2D::renderPreview(bool fast) {
  const FigureProfile eff = effectiveProfile();
  if (source_.isNull() || eff.is_identity()) {
    preview_ = QImage();
    preview_full_ = true;
    return;
  }
  QSize size = source_.size();
  if (fast) {
    const int longest = std::max(size.width(), size.height());
    if (longest > kFastMaxSide) {
      size = size.scaled(kFastMaxSide, kFastMaxSide, Qt::KeepAspectRatio).expandedTo(QSize(1, 1));
    }
  }
  // Keep the frame fixed as the preview grows beyond the original image bounds.
  const int gutter = art_tools_ ? qCeil(size.width() * 0.15) : 0;
  const int headroom = art_tools_ ? qCeil(size.height() * std::max(0., eff.height_scale - 1.)) : 0;
  const double dx = gutter * double(source_.width()) / size.width();
  const double dy = headroom * double(source_.height()) / size.height();
  preview_bounds_ = QRectF(-dx, -dy, source_.width() + 2 * dx, source_.height() + dy);
  size += QSize(2 * gutter, headroom);
  if (preview_.size() != size || preview_.format() != QImage::Format_ARGB32_Premultiplied) {
    preview_ = QImage(size, QImage::Format_ARGB32_Premultiplied);
  }
  warp_pixels(buffer_of(source_),
              MutablePixelBuffer{reinterpret_cast<std::uint32_t*>(preview_.bits()),
                                 preview_.width(), preview_.height(),
                                 static_cast<int>(preview_.bytesPerLine() / 4), gutter, headroom},
              eff, landmarks_.frame, side_, fast ? Sampling::Nearest : Sampling::Bilinear);
  preview_full_ = !fast;
}

void FigureCanvas2D::renderPreviewNow() {
  warp_timer_.stop();
  idle_timer_.stop();
  renderPreview(false);
  update();
}

}  // namespace rp::dashboard::figure_lab
