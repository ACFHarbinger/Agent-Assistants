#pragma once
// Figure Lab 2D canvas, Qt-free part (VIZ-STUDIO): landmarks on a concept image, the readings
// taken from the edge handles, the frozen ruler and the pixel budget. The widget
// (figure_canvas2d.hpp) draws and edits these; everything that is arithmetic lives here so it
// can be tested without Qt.
//
// Image coordinates: x to the right, y down, in source-image pixels. The frame (centre line,
// crown row, floor row) is the core's ImageFrame. Band heights are fractions of the
// crown-to-floor length, measured up from the floor, as in FigureProfile::band_at.
//
// Rules the readings follow (README "Targets, scale and confidence"):
//   - a band whose left or right edge handle is not placed has no reading at all;
//   - a centimetre needs the crown and floor lines placed AND the card's height_cm; without
//     both the basis is "none" and only pixels and ratios are shown;
//   - a band line that was not placed (still the default height) gives a "low" reading;
//   - edges taken from the alpha channel are an envelope (hair, arms, props count); more than
//     one solid span on the row drops the reading to "low";
//   - the bust prints the card's grade; waist and hips print "no target". No centimetre target
//     is ever made up.

#include <array>
#include <optional>
#include <string>
#include <vector>

#include "screens/figure_lab/core/figure_profile.hpp"

namespace rp::dashboard::figure_lab {

// Names used in the landmark JSON's "placed" list.
inline constexpr const char* kPlacedCrown = "crown";
inline constexpr const char* kPlacedFloor = "floor";
inline constexpr const char* kPlacedCentre = "centre";

// The contract's landmark fields: frame + bands + placed (README, /figure-lab/landmarks).
struct CanvasLandmarks {
  ImageFrame frame;                          // centre_x, floor_y, crown_y in image px
  std::array<double, 3> bands{0.72, 0.62, 0.52};  // bust, waist, hips: fractions from floor
  std::vector<std::string> placed;           // "crown", "floor", "centre", "bust", ...

  bool is_placed(const std::string& name) const;
  void mark_placed(const std::string& name);  // no duplicates; keeps the order of first placing
  bool band_placed(Band b) const { return is_placed(band_name(b)); }
};

// Defaults for a fresh image: centre line in the middle, crown 4 % and floor 96 % down, the
// profile's band heights. Nothing is marked placed.
CanvasLandmarks default_landmarks(int image_width, int image_height,
                                  const FigureProfile& profile = FigureProfile{});

// Image row of a band and the band fraction of an image row (no clamping).
double band_row(const ImageFrame& frame, double fraction);
double band_fraction_at_row(const ImageFrame& frame, double row);

// Sets one band's height from a row, then restores bust > waist > hips with with_landmarks.
void set_band_row(CanvasLandmarks& landmarks, Band band, double row);

// Rows for a dragged crown or floor line. The line stays within [-image_height,
// 2 * image_height] and at least min_frame from the other line; when a stored frame lies
// outside that range, keeping the frame valid (crown above floor) wins.
double dragged_crown_row(double row, double floor_y, double image_height, double min_frame);
double dragged_floor_row(double row, double crown_y, double image_height, double min_frame);

// The profile with its band heights taken from the landmarks that were placed. Unplaced bands
// keep the profile's own heights.
FigureProfile effective_profile(const FigureProfile& profile, const CanvasLandmarks& landmarks);

// Left and right edge handles of one band, in image x. Unset means not placed.
struct EdgeHandles {
  std::optional<double> left;
  std::optional<double> right;
  bool from_alpha = false;  // set by the alpha auto-fit (an envelope, not a body line)
  int alpha_spans = 0;      // solid spans the auto-fit saw on the row (0 when not auto-fit)
  bool placed() const { return left.has_value() && right.has_value(); }
};
using BandEdges = std::array<EdgeHandles, 3>;  // indexed by Band

// Where a centimetre comes from on this image.
struct RulerScale {
  std::optional<double> cm_per_px;
  ScaleBasis basis = ScaleBasis::None;
  std::string reason;  // why there is no scale; empty when there is one
};
RulerScale ruler_scale(const CanvasLandmarks& landmarks, const CardTargets& targets);

// The frozen ruler (Codex): while a profile edit is in progress the cm-per-px stays the one
// from before the edit, whatever happens to the landmarks or the preview meanwhile.
class FrozenRuler {
 public:
  void begin(const RulerScale& current);  // starts an edit; a second begin keeps the first
  void end();
  bool frozen() const { return frozen_.has_value(); }
  // The scale to use: the frozen one during an edit, otherwise the live one.
  RulerScale effective(const RulerScale& live) const { return frozen_ ? *frozen_ : live; }

 private:
  std::optional<RulerScale> frozen_;
};

// The card's word for a band: the bust grade, or "no target". Never a centimetre value.
std::string band_target(const CardTargets& targets, Band band);

// One band's reading. `measurement` is in the core's shape: in the front view the handle
// distance is width_units/width_cm; in the side view it is depth_units/depth_cm.
struct BandReading {
  Band band = Band::Waist;
  bool has_reading = false;  // false when an edge handle is missing
  Measurement measurement;
  ScaleBasis basis = ScaleBasis::None;
  std::string target;  // card grade or "no target"
  std::string status;  // "no reading: ..." when has_reading is false
};

// Reading of the original image at a band.
BandReading read_band(const CanvasLandmarks& landmarks, const BandEdges& edges, Band band,
                      const CardTargets& targets, const RulerScale& ruler, bool side);

// Reading of the warped preview at the same band: the original handle distance times the
// profile's factor at the band (width in front, depth in side), on the SAME ruler. It never
// re-fits the ruler to the warped crown and floor, which would cancel height_scale.
BandReading preview_band(const BandReading& before, const FigureProfile& effective, bool side);

// All three bands, before and after.
std::array<BandReading, 3> read_bands(const CanvasLandmarks& landmarks, const BandEdges& edges,
                                      const CardTargets& targets, const RulerScale& ruler,
                                      bool side);
std::array<BandReading, 3> preview_bands(const std::array<BandReading, 3>& before,
                                         const FigureProfile& effective, bool side);

// Waist:hips and bust:waist from the readings' pixel lengths; nullopt when either is missing.
std::optional<double> band_ratio(const std::array<BandReading, 3>& readings, Band num, Band den);

// The handle distance of a reading in its own view's units (width in front, depth in side).
double reading_units(const BandReading& r);
std::optional<double> reading_cm(const BandReading& r);

// One line for the overlay, e.g. "waist width 212 px = 31.4 cm | target: no target | low:
// the waist line is the default, not placed". Numbers always use a decimal point.
std::string format_reading(const BandReading& r, bool side);

// Millimetres per screen pixel at a zoom (screen px per image px); nullopt without a scale.
std::optional<double> mm_per_screen_px(const std::optional<double>& cm_per_px, double zoom);
// "1 px = 0.84 mm (zoom 2.00x, card_height)" or "1 px = ? mm (no scale: ...)".
std::string pixel_budget_text(const RulerScale& ruler, double zoom);

}  // namespace rp::dashboard::figure_lab
