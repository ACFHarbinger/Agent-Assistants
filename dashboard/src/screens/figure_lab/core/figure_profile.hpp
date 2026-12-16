#pragma once
// Figure Lab core (VIZ-STUDIO): the one proportion model that the 2D canvas and the 3D view
// both apply, so "+4 cm at the hips" means the same thing in both. Qt-free.
//
// A figure stands on the floor (y = 0) and reaches its crown at y = height. Its centre line is
// x = 0 (left/right) and z = 0 (front/back). A FigureProfile changes it in four ways:
//   - height_scale stretches every y;
//   - each band (bust, waist, hips) scales x by `width` and z by `depth` near its height;
//   - between and around the bands the change fades out smoothly, so nothing tears.
// The 2D front view uses the width factor on x; the 2D side view uses the depth factor on its
// horizontal axis; the 3D view uses both on vertex x and z. Band heights are fractions of the
// figure's height, measured from the floor, and come from landmarks when there are any.
//
// Measurements carry a confidence and a scale basis. Cards hold height_cm and grades (bust,
// build, height_class) but no centimetre value for bust, waist or hips, so a band's target is
// a grade or nothing; this file never invents a centimetre target.

#include <array>
#include <optional>
#include <string>
#include <vector>

namespace rp::dashboard::figure_lab {

enum class Band { Bust = 0, Waist = 1, Hips = 2 };
inline constexpr std::array<Band, 3> kBands{Band::Bust, Band::Waist, Band::Hips};
const char* band_name(Band band);  // "bust", "waist", "hips"

struct BandScale {
  double width = 1.0;  // multiplier on x (front view)
  double depth = 1.0;  // multiplier on z (side view)
};

struct FigureProfile {
  double height_scale = 1.0;
  // Band centres as fractions of height from the floor. Defaults are a standing adult;
  // landmarks override them (see with_landmarks).
  std::array<double, 3> band_at{0.72, 0.62, 0.52};
  // Half-width of each band's influence, as a fraction of height. A band has no effect
  // further than this from its centre.
  double falloff = 0.07;
  std::array<BandScale, 3> bands{};

  BandScale& band(Band b) { return bands[static_cast<int>(b)]; }
  const BandScale& band(Band b) const { return bands[static_cast<int>(b)]; }
  bool is_identity() const;
};

// The width and depth multipliers at normalised height t (0 = floor, 1 = crown). Each band
// contributes a smooth bump, (1 - (d/falloff)^2)^2 for distance d < falloff; where bumps
// overlap they are averaged by weight, so a factor never goes past the largest band's.
BandScale scale_at(const FigureProfile& profile, double t);

struct Point3 {
  double x = 0, y = 0, z = 0;
};

// Moves one point of a figure of the given height (same units as the point). The band
// scales use the point's height before height_scale is applied.
Point3 apply(const FigureProfile& profile, double height, Point3 p);

// 2D: a point on a front (or side) image in pixels. centre_x is the figure's centre line,
// floor_y and crown_y the image rows of the floor and the crown (floor_y > crown_y in image
// coordinates). `side` picks depth instead of width.
struct Point2 {
  double x = 0, y = 0;
};
struct ImageFrame {
  double centre_x = 0;
  double floor_y = 0;
  double crown_y = 0;
};
Point2 apply_image(const FigureProfile& profile, const ImageFrame& frame, Point2 p, bool side);
// The inverse along x only, for a warp that samples the source image per destination pixel:
// given a destination point, the source point it came from. y is inverted for height_scale.
Point2 unapply_image(const FigureProfile& profile, const ImageFrame& frame, Point2 dest,
                     bool side);

// ---------------------------------------------------------------------------
// Measurements, targets and confidence: the shapes the 2D and 3D views both report.
// ---------------------------------------------------------------------------

enum class Confidence { Good, Low, Unreliable };
const char* confidence_name(Confidence c);  // "good", "low", "unreliable"

// How a length in pixels or model units became centimetres.
enum class ScaleBasis {
  None,         // no scale: only ratios are shown
  CardHeight,   // crown-to-floor matched to the card's height_cm
  ModelMetres,  // the model's own units are metres (checked: plausible height)
};
const char* scale_basis_name(ScaleBasis s);  // "none", "card_height", "model_metres"

struct Measurement {
  Band band = Band::Waist;
  double width_units = 0;  // across the front, in the view's own units (px or model units)
  double depth_units = 0;  // front to back; 0 when the view has no side information
  std::optional<double> width_cm;  // set only when a scale basis exists
  std::optional<double> depth_cm;
  Confidence confidence = Confidence::Low;
  std::vector<std::string> reasons;  // why the confidence is not Good, in plain words
};

// What the card says about the figure. Grades are the card's own words (e.g. bust "large");
// an empty string means the card has no value (null / TBD).
struct CardTargets {
  std::string id;
  std::optional<double> height_cm;
  std::string height_class;
  std::string build;
  std::string bust_grade;
};

// Centimetres per unit from a crown-to-floor length and a card height; nullopt without both.
std::optional<double> cm_per_unit(double crown_to_floor_units, const CardTargets& targets);

// Band heights from landmark heights (fractions from the floor). Missing landmarks keep the
// profile's defaults; the order bust > waist > hips is enforced by clamping.
FigureProfile with_landmarks(FigureProfile profile, std::optional<double> bust_at,
                             std::optional<double> waist_at, std::optional<double> hips_at);

}  // namespace rp::dashboard::figure_lab
