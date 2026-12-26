#pragma once
// Figure Lab screen: thin adapters over the 2D canvas and the 3D view.
//
// Each adapter's .cpp includes only its own widget's header, and the screen talks to the
// views through these adapters, which turn each view's readings (canvas2d's BandReading,
// view3d's MeshBandReading) into the screen's own ViewReadings. The rest of the screen sees
// neither view's types.

#include <QByteArray>
#include <QImage>
#include <QJsonObject>
#include <QObject>
#include <QSize>
#include <QString>

#include <array>
#include <optional>

#include "screens/figure_lab/canvas2d/canvas2d_model.hpp"
#include "screens/figure_lab/core/figure_profile.hpp"
#include "screens/figure_lab/screen/figure_lab_api.hpp"

class QWidget;

namespace rp::dashboard::figure_lab {

class FigureCanvas2D;
class FigureView3D;
struct FigureMesh;

class Pane2D : public QObject {
  Q_OBJECT

 public:
  explicit Pane2D(QWidget* parent);
  QWidget* widget() const;
  FigureCanvas2D* canvas() const { return canvas_; }

  void setImage(const QImage& image);  // resets the landmarks to the defaults
  void clearImage();
  bool hasImage() const;
  QSize imageSize() const;
  void setSide(bool side);
  bool side() const;
  void setTargets(const CardTargets& targets);
  void setProfile(const FigureProfile& profile);
  FigureProfile profile() const;  // what the canvas was last given
  // `base` with its band heights taken from the canvas's placed landmarks.
  FigureProfile effectiveFor(const FigureProfile& base) const;
  std::array<bool, 3> placedBands() const;
  void setGhost(bool on, double opacity);
  void setOverlay(bool on);
  void beginEdit();
  void endEdit();
  bool editing() const;

  QJsonObject landmarksJson() const;  // frame, bands, placed
  bool setLandmarksJson(const QJsonObject& json, QString* error);
  void resetLandmarks();
  int autoFitEdges();  // bands fitted from the alpha outline
  CanvasLandmarks landmarks() const;
  double frameHeightPx() const;
  void setBandFractions(const std::array<double, 3>& bands);
  QImage sourceImage() const;
  QImage previewImage() const;

  ViewReadings readings() const;
  QString pixelBudget() const;

 signals:
  void landmarksChanged();
  void measurementsChanged();

 private:
  FigureCanvas2D* canvas_ = nullptr;
};

class Pane3D : public QObject {
  Q_OBJECT

 public:
  explicit Pane3D(QWidget* parent);
  QWidget* widget() const;

  bool setGlbBytes(const QByteArray& bytes, const QString& label);
  QString lastError() const;
  void clearModel();
  bool hasModel() const;
  const FigureMesh& originalMesh() const;
  QString modelLabel() const;
  void setTargets(const CardTargets& targets);
  void setProfile(const FigureProfile& profile);
  FigureProfile profile() const;
  void setPlacedBands(const std::array<bool, 3>& placed);
  // 0 front, 1 side, 2 back, 3 three-quarter left, 4 three-quarter right.
  void setViewIndex(int index);
  int viewIndex() const;
  static QStringList viewNames();
  void setGhost(bool on, double opacity);
  void setOverlay(bool on);
  void setTurntable(bool on);
  void beginEdit();
  void endEdit();
  bool editing() const;
  void flush();
  QImage renderImage(const QSize& size);

  ViewReadings readings() const;
  QString pixelBudget() const;
  ScaleBasis scaleBasis() const;
  double modelHeight() const;
  double yawDegrees() const;
  bool turntable() const;
  bool cameraLocked() const;
  std::optional<double> measuredHeadHeight() const;
  std::optional<double> waistPercentH() const;
  std::optional<double> benchFrontWaistError() const;
  std::optional<double> measureWaistPercentH(const QByteArray& bytes) const;
  void setMirrorOverlay(bool on);
  void setBandFraction(Band band, double at);
  void setCameraDistance(double distance);
  double cameraDistance() const;
  void setLightPreset(int light);  // 0 default, 1 flat, 2 top-down, 3 rim, 4 cel
  void setYawDegrees(double yaw_deg);
  void setWire(bool on);
  std::optional<double> bandWidth(Band band, bool adjusted) const;
  std::optional<double> bandDepth(Band band, bool adjusted) const;
  std::optional<double> bandPerimeter(Band band) const;
  std::optional<double> envelopeWidth(Band band) const;
  std::optional<double> bodyWidth(Band band) const;

 signals:
  void measurementsChanged();
  void modelChanged();

 private:
  FigureView3D* view_ = nullptr;
  std::array<bool, 3> placed_{false, false, false};
};

}  // namespace rp::dashboard::figure_lab
