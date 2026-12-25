#pragma once
// Figure Lab 3D: readings at the bust, waist and hip bands of a figure mesh, with the scale
// basis, confidence and card target the README asks for. Qt-free.
//
// Scale basis (README "Targets, scale and confidence"):
//   - model_metres when the model is 1.2-2.4 units high AND within 10 % of the card height;
//   - else card_height: crown-to-floor matched to the card's height_cm (cm_per_unit);
//   - else none, and only ratios are shown.
// The scale always comes from the ORIGINAL mesh, never the adjusted one (frozen ruler):
// a profile with height_scale 1.05 therefore reads 1.05 x the card height in cm.
//
// Targets: bust shows the card's bust grade; waist and hips have no card field, so they
// show "no target". Nothing here makes up a centimetre target.

#include <array>
#include <optional>
#include <string>

#include "screens/figure_lab/view3d/figure_mesh.hpp"
#include "screens/figure_lab/view3d/figure_slice.hpp"

namespace rp::dashboard::figure_lab {

struct ScaleInfo {
  ScaleBasis basis = ScaleBasis::None;
  std::optional<double> cm_per_unit;
  double model_height_units = 0;        // crown-to-floor of the original mesh
  std::optional<double> card_height_cm;
  // Plain words for the overlay, e.g. "model 1.81 m, card 170 cm (+11 cm)".
  std::string note;
};

ScaleInfo choose_scale(double model_height_units, const CardTargets& targets);

struct MeshBandReading {
  Band band = Band::Waist;
  double at = 0;          // band height as a fraction of the figure's height
  double y_units = 0;     // where the cut was made, in the measured figure
  bool placed = false;    // the band height came from a placed landmark
  // Body width and depth (the part at the centre line), with cm when there is a scale, and
  // the confidence with its reasons.
  Measurement m;
  // Where the body part lies in the cut (figure units), for drawing the measured span.
  double body_min_x = 0, body_max_x = 0, body_min_z = 0, body_max_z = 0;
  double envelope_width_units = 0;  // everything in the cut (arms, hair, props too)
  double envelope_depth_units = 0;
  int spans = 0;                    // solid spans along x
  int behind = 0;                   // parts behind or in front of the body
  // The figure's facing from its shoulder and hip cuts (figure_facing; F8: facing from the
  // slice axes, not the camera). The same for every band.
  std::optional<double> facing_deg;
  std::string target;               // the card's grade, or "no target"
  double perimeter_units = 0;       // body outer loop of the cut
  double half_left = 0;             // body half-span left of the centre line
  double half_right = 0;
  std::string station_source = "proxy";  // marked, derived, proxy
};

using MeshBandReadings = std::array<MeshBandReading, 3>;

struct FigureReadings {
  ScaleInfo scale;
  bool truncated = false;
  int triangles = 0;
  MeshBandReadings original{};   // the mesh as loaded
  MeshBandReadings adjusted{};   // with the profile applied
};

// The card's target text for a band: the bust grade, or "no target".
std::string band_target(Band band, const CardTargets& targets);

// Reads the three bands of `figure`. Band heights are `profile.band_at` times the figure's
// own height (pass the adjusted mesh for adjusted readings: its height includes
// height_scale). `scale` must be the original mesh's (frozen ruler).
MeshBandReadings measure_bands(const FigureMesh& figure, const FigureProfile& profile,
                           const ScaleInfo& scale, const CardTargets& targets,
                           const std::array<bool, 3>& placed, double reference_height = 0);

// Both sets of readings plus the scale chosen from `original`.
FigureReadings measure_figure(const FigureMesh& original, const FigureMesh& adjusted,
                              const FigureProfile& profile, const CardTargets& targets,
                              const std::array<bool, 3>& placed);

// Width (front) ratio between two bands, e.g. waist : hips; nullopt when either is missing.
std::optional<double> width_ratio(const MeshBandReadings& readings, Band numerator, Band denominator);

// "1 px = N mm" on screen: millimetres per pixel at `px_per_unit`; nullopt without a scale.
std::optional<double> mm_per_pixel(const ScaleInfo& scale, double px_per_unit);

}  // namespace rp::dashboard::figure_lab
