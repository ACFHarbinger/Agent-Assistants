#pragma once
// Figure Lab 2D canvas (VIZ-STUDIO): concept art with landmark lines, edge handles, the warp
// preview over a ghost of the original, and readings against the card. QPainter only.
//
// What it shows:
//   - the image, fitted to the widget; wheel zooms about the cursor, a drag on empty space
//     (or the middle button) pans, double-click or F fits again;
//   - horizontal lines for crown, floor, bust, waist and hips and a vertical centre line, all
//     draggable; a line that was never placed is dashed;
//   - a left and a right edge handle on each band; their distance is the band's width (front)
//     or depth (side). Unplaced handles are hollow and give no reading. With an alpha channel
//     the context menu (or autoFitEdges) fits them to the outline along the band row;
//   - the warp preview: the image drawn through the FigureProfile (unapply_image, one factor
//     per row), over the original at the ghost opacity. Rendering is throttled (about 30 ms,
//     nearest and downscaled while an edit is in progress, full bilinear when idle);
//   - per band: px, cm when there is a scale basis, the confidence with its reasons, and the
//     card's grade or "no target"; the pixel budget "1 px = N mm" at the current zoom.
//
// The frozen ruler: beginProfileEdit() fixes cm-per-px until endProfileEdit(). A screen
// calls them on slider press and release.

#include <QImage>
#include <QJsonObject>
#include <QPointF>
#include <QString>
#include <QStringList>
#include <QTimer>
#include <QWidget>
#include <array>
#include <optional>

#include "screens/figure_lab/canvas2d/art_comparison.hpp"

class QPainter;

namespace rp::dashboard::figure_lab {

// The contract's landmark fields (README, /figure-lab/landmarks): "frame", "bands" and
// "placed". The id, asset, view and updated fields belong to the caller.
QJsonObject landmarks_to_json(const CanvasLandmarks& landmarks);
std::optional<CanvasLandmarks> landmarks_from_json(const QJsonObject& json,
                                                   QString* error = nullptr);

class FigureCanvas2D : public QWidget {
  Q_OBJECT

 public:
  explicit FigureCanvas2D(QWidget* parent = nullptr);
  ~FigureCanvas2D() override;

  // ---- inputs -------------------------------------------------------------------------
  // A new image resets the landmarks to the defaults (nothing placed), clears the edge
  // handles and fits the view.
  void setImage(const QImage& image);
  QImage image() const { return source_; }
  bool hasImage() const { return !source_.isNull(); }
  // Side view: the handle distance is a depth, and the warp uses the depth factors.
  void setSide(bool side);
  bool side() const { return side_; }
  void setTargets(const CardTargets& targets);
  const CardTargets& targets() const { return targets_; }
  // Unplaced band lines follow the profile's band_at; placed ones override it.
  void setProfile(const FigureProfile& profile);
  const FigureProfile& profile() const { return profile_; }
  FigureProfile effectiveProfile() const;
  void setGhost(bool on, double opacity = 0.35);
  bool ghost() const { return ghost_; }
  double ghostOpacity() const { return ghost_opacity_; }
  void setOverlay(bool on);
  bool overlay() const { return overlay_; }
  void setArtTools(bool enabled);
  void setArtGuides(const ArtGuides& guides);
  const ArtGuides& artGuides() const { return guides_; }
  void setReference(double height_cm, double tolerance);
  void setSilhouette(const QImage& mask, const ImageFrame& frame);
  void setSilhouetteOpacity(double opacity);
  bool hasSilhouette() const { return !silhouette_.isNull(); }

  // ---- frozen ruler -------------------------------------------------------------------
  void beginProfileEdit();
  void endProfileEdit();
  bool profileEditActive() const { return frozen_.frozen(); }

  // ---- landmarks ----------------------------------------------------------------------
  CanvasLandmarks landmarks() const { return landmarks_; }
  void setLandmarks(const CanvasLandmarks& landmarks);
  QJsonObject landmarksJson() const { return landmarks_to_json(landmarks_); }
  bool setLandmarksJson(const QJsonObject& json, QString* error = nullptr);
  void resetLandmarks();
  // Edge handles are not part of the landmark JSON; the caller keeps them if it needs to.
  BandEdges bandEdges() const { return edges_; }
  void setBandEdges(const BandEdges& edges);
  void clearBandEdges();
  bool hasAlpha() const { return has_alpha_; }
  // Fits a band's edges to the alpha outline on its row; false without alpha or when the
  // centre line is over a transparent pixel there. Fitted edges follow their row: when the
  // band, crown, floor or centre line moves they are fitted again (or cleared when the row has
  // nothing under the centre line). Dragging a fitted handle makes it a hand-placed one.
  bool autoFitEdges(Band band);
  int autoFitAllEdges();  // number of bands fitted

  // ---- readings -----------------------------------------------------------------------
  const std::array<BandReading, 3>& measurements() const { return before_; }
  const std::array<BandReading, 3>& previewMeasurements() const { return after_; }
  RulerScale ruler() const;      // the one in use (frozen during an edit)
  RulerScale liveRuler() const;  // from the current landmarks, never frozen
  QString pixelBudgetText() const;
  QStringList readingLines() const;  // one line per band, plus ratios

  // ---- view ---------------------------------------------------------------------------
  double zoom() const { return zoom_; }
  void setZoom(double zoom);  // about the widget centre
  void fitToView();
  QPointF imageToWidget(QPointF p) const;
  QPointF widgetToImage(QPointF p) const;

  // ---- preview ------------------------------------------------------------------------
  // Renders the warp now at full quality (tests, screenshots). The preview is null while the
  // profile is the identity.
  void renderPreviewNow();
  QImage previewImage() const { return preview_; }

  QSize sizeHint() const override { return {520, 720}; }
  QSize minimumSizeHint() const override { return {240, 320}; }

 signals:
  void guidesEdited();
  void landmarksChanged();
  void measurementsChanged();

 protected:
  void paintEvent(QPaintEvent* event) override;
  void resizeEvent(QResizeEvent* event) override;
  void mousePressEvent(QMouseEvent* event) override;
  void mouseMoveEvent(QMouseEvent* event) override;
  void mouseReleaseEvent(QMouseEvent* event) override;
  void mouseDoubleClickEvent(QMouseEvent* event) override;
  void wheelEvent(QWheelEvent* event) override;
  void keyPressEvent(QKeyEvent* event) override;
  void contextMenuEvent(QContextMenuEvent* event) override;

 private:
  enum class Drag { None, Pan, Crown, Floor, Centre, Band, EdgeLeft, EdgeRight, GuideRow };
  struct Hit {
    Drag drag = Drag::None;
    Band band = Band::Waist;
    Guide guide = Guide::Chin;
  };

  void recompute();        // also re-fits alpha edges to their band's current row
  void refitAlphaEdges();
  void requestWarp();
  void renderPreview(bool fast);
  Hit hitTest(QPointF widget_pos) const;
  double displayedEdge(Band band, bool left) const;  // placed or default x of a handle
  void dragTo(QPointF widget_pos);
  void zoomAbout(double new_zoom, QPointF widget_anchor);
  void syncUnplacedBands();

  void paintImage(QPainter& p) const;
  void paintOverlay(QPainter& p) const;
  void paintReadout(QPainter& p) const;
  void paintArtGuides(QPainter& p) const;
  void paintSilhouette(QPainter& p) const;

  ArtGuides guides_;
  bool art_tools_ = false;
  double reference_cm_ = 0;
  double tolerance_ = 0.03;
  QImage silhouette_;
  ImageFrame silhouette_frame_;
  double silhouette_opacity_ = 0.55;

  QImage source_;   // ARGB32_Premultiplied
  QImage preview_;  // warped, possibly smaller than source_; null for the identity
  QRectF preview_bounds_;
  bool preview_full_ = false;
  bool has_alpha_ = false;
  bool side_ = false;
  CardTargets targets_;
  FigureProfile profile_;
  bool ghost_ = true;
  double ghost_opacity_ = 0.35;
  bool overlay_ = true;

  CanvasLandmarks landmarks_;
  BandEdges edges_{};
  FrozenRuler frozen_;
  std::array<BandReading, 3> before_{};
  std::array<BandReading, 3> after_{};

  double zoom_ = 1.0;
  QPointF offset_;  // widget position of image (0, 0)
  bool fitted_ = true;

  Hit drag_;
  QPointF drag_last_;
  QTimer warp_timer_;  // coalesces warp requests (~30 ms)
  QTimer idle_timer_;  // full-quality render after the last fast one
};

}  // namespace rp::dashboard::figure_lab
