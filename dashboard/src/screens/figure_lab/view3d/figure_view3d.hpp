#pragma once
// Figure Lab 3D view (VIZ-STUDIO): a character GLB drawn on the CPU, so it needs no QML,
// Quick3D or OpenGL and runs in offscreen tests.
//
//   - Views: front, side, back and the two three-quarter views (orthographic), plus a slow
//     turntable.
//   - The FigureProfile warp is applied to every vertex (core apply()); the original mesh is
//     drawn under it as a ghost (translucent silhouette) with its outline on top.
//   - Overlay: a line at each band with the reading (body width and depth, cm when there is a
//     scale basis), its confidence and the card's grade or "no target"; never a cm target.
//     Unreliable readings are drawn in red and say why. A ruler on the left, the scale basis
//     and a "1 px = N mm" readout at the top, and the waist:hips and bust:waist ratios.
//   - Frozen ruler: the scale and the frame come from the original mesh. While setEditing(true)
//     they are also held against changes to the targets, like the 2D canvas.
//
// Changes are applied after a short throttle (about 30 ms), so dragging a slider re-renders at
// most once per frame; flush() applies them now (tests, screenshots).

#include <QByteArray>
#include <QImage>
#include <QString>
#include <QWidget>

#include <array>
#include <optional>
#include <vector>

#include "screens/figure_lab/core/figure_profile.hpp"
#include "screens/figure_lab/view3d/figure_measure.hpp"
#include "screens/figure_lab/view3d/figure_mesh.hpp"
#include "screens/figure_lab/view3d/figure_raster.hpp"

class QMouseEvent;
class QTimer;

namespace rp::dashboard::figure_lab {

class FigureView3D : public QWidget {
  Q_OBJECT

 public:
  explicit FigureView3D(QWidget* parent = nullptr);
  ~FigureView3D() override;

  // Model. Both read the whole mesh (up to kFigureMaxTriangles); false with lastError() set
  // when it cannot be read. The screen gets the bytes from GET /figure-lab/model.
  bool loadGlb(const QString& path);
  bool setGlbBytes(const QByteArray& bytes, const QString& label = QString());
  void clearModel();
  bool hasModel() const { return !original_.empty(); }
  QString lastError() const { return error_; }
  QString modelLabel() const { return label_; }
  const FigureMesh& originalMesh() const { return original_; }

  // What the card says (height_cm for the scale basis, the bust grade as the bust target).
  void setTargets(const CardTargets& targets);
  const CardTargets& targets() const { return targets_; }
  // The proportion change to preview. Band heights (band_at) are the landmarks.
  void setProfile(const FigureProfile& profile);
  const FigureProfile& profile() const { return profile_; }
  // Which band heights came from placed landmarks (the others are defaults: low confidence).
  void setPlacedBands(bool bust, bool waist, bool hips);

  void setView(FigureView view);
  FigureView view() const { return view_; }
  double yawDegrees() const { return yaw_deg_; }
  void setGhost(bool on, double opacity = 0.35);
  bool ghost() const { return ghost_; }
  void setOverlay(bool on);
  bool overlay() const { return overlay_; }
  void setTurntable(bool on);
  bool turntable() const { return turntable_; }
  void setMirrorOverlay(bool on);
  bool mirrorOverlay() const { return mirror_; }
  void setBandFraction(Band band, double at);
  void setCameraDistance(double distance);  // 0 = orthographic
  double cameraDistance() const { return camera_distance_; }
  void setLightPreset(LightPreset light);
  LightPreset lightPreset() const { return light_; }
  void setYawDegrees(double yaw_deg);
  void setWire(bool on);
  bool wire() const { return wire_; }
  bool cameraLocked() const;
  // While true the scale basis and frame stay as they were when it was set (frozen ruler).
  void setEditing(bool editing);
  bool editing() const { return editing_; }
  // The same, named as on the 2D canvas (FigureCanvas2D): call on slider press and release.
  void beginProfileEdit() { setEditing(true); }
  void endProfileEdit() { setEditing(false); }
  bool profileEditActive() const { return editing_; }

  // The latest readings (original and adjusted). Call flush() first for up-to-date values.
  const FigureReadings& readings() const { return readings_; }
  // Applies pending changes now and emits measurementsChanged() if readings changed.
  void flush();
  // The picture as the widget draws it, at `size`, in the current or a given view.
  QImage renderImage(const QSize& size);
  QImage renderImage(const QSize& size, FigureView view);
  // Pixels per model unit and "mm per pixel" of the last picture (nullopt without a scale).
  double pixelsPerUnit() const { return last_px_per_unit_; }
  std::optional<double> millimetresPerPixel() const;

  QSize sizeHint() const override { return {520, 720}; }
  QSize minimumSizeHint() const override { return {260, 360}; }

 signals:
  void measurementsChanged();
  void modelChanged();

 protected:
  void paintEvent(QPaintEvent* event) override;
  void resizeEvent(QResizeEvent* event) override;
  void mousePressEvent(QMouseEvent* event) override;
  void mouseMoveEvent(QMouseEvent* event) override;
  void mouseReleaseEvent(QMouseEvent* event) override;

 private:
  void scheduleUpdate(bool profile_changed);
  void applyPending();
  void recomputeReadings();
  const FigureMesh& shownMesh() const;
  QImage compose(const QSize& size, double yaw_deg, FigureView label_view);
  const std::vector<std::uint8_t>& ghostMask(const RasterFrame& frame);
  void paintOverlay(QImage& image, const RasterFrame& frame, FigureView label_view) const;
  int labelColumnWidth(int image_width) const;
  void afterModelChanged();

  FigureMesh original_;
  FigureMesh adjusted_;
  bool adjusted_valid_ = false;  // false: the profile is the identity, show original_
  FigureProfile profile_;
  CardTargets targets_;
  std::array<bool, 3> placed_{false, false, false};
  FigureView view_ = FigureView::Front;
  double yaw_deg_ = 0;
  bool ghost_ = true;
  double ghost_opacity_ = 0.35;
  bool overlay_ = true;
  bool turntable_ = false;
  bool mirror_ = false;
  double camera_distance_ = 0;
  LightPreset light_ = LightPreset::Default;
  bool wire_ = false;
  int drag_band_ = -1;
  bool editing_ = false;
  std::optional<ScaleInfo> frozen_scale_;
  FigureReadings readings_;
  QString error_;
  QString label_;

  bool profile_pending_ = false;
  bool readings_pending_ = false;
  QTimer* throttle_ = nullptr;
  QTimer* turntable_timer_ = nullptr;
  QImage image_;  // what paintEvent shows
  double last_px_per_unit_ = 0;

  // Ghost silhouette cache, keyed by the whole frame (size, yaw, scale and origin: the label
  // column moves the origin when the overlay is toggled).
  std::vector<std::uint8_t> ghost_mask_;
  bool ghost_valid_ = false;
  RasterFrame ghost_frame_;
};

}  // namespace rp::dashboard::figure_lab
