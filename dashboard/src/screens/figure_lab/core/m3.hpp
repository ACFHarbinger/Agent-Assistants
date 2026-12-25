#pragma once
// Figure Lab M3 (VIZ-STUDIO): adjust, compare, lineup, versions and readings. Qt-free.
//
// Measurements never write a card. Missing marks stay missing: this file never invents a
// centimetre, a B/W/H target, or a landmark. Snap-to-grade restores the locked art (identity
// bust factors) and names the card's bust grade, or says there is no grade.

#include <array>
#include <optional>
#include <string>
#include <vector>

#include "screens/figure_lab/core/figure_profile.hpp"
#include "screens/figure_lab/core/honest.hpp"

namespace rp::dashboard::figure_lab {

// ---- A27 snap to grade --------------------------------------------------------------------

struct SnapToGrade {
  FigureProfile profile;
  std::string note;  // the card grade, or "no grade"
};

// Restores bust width and depth to 1.0 (the locked concept is the grade). Never invents cm.
SnapToGrade snap_to_grade(FigureProfile profile, const std::string& bust_grade);

// ---- A28 caliper handles ------------------------------------------------------------------

struct CaliperPill {
  std::string text;     // live ±%H or ±mm, or "no reading"
  bool snapped = false; // true when the handle sits on the grade (identity) tick
  bool warm = false;    // crossing away from the locked art
};

CaliperPill caliper_pill(Band band, double factor, std::optional<double> measured_pct_h,
                         std::optional<double> cm_per_unit, const std::string& bust_grade);

// Snap a width/depth factor to 1.0 when it is within `eps` of the grade tick.
double snap_factor_to_grade(double factor, double eps = 0.01);

// ---- A29 width and depth drag pads --------------------------------------------------------

struct DragPad {
  double request_width = 1.0;
  double request_depth = 1.0;
  std::optional<double> result_width;  // sampled after/before span; missing if no reading
  std::optional<double> result_depth;
  bool pin_width = false;
  bool pin_depth = false;
  bool front_only = false;  // no side depth: horizontal track only
  std::string note;
};

DragPad drag_pad(Band band, double request_width, double request_depth,
                 std::optional<double> before_width, std::optional<double> after_width,
                 std::optional<double> before_depth, std::optional<double> after_depth,
                 bool pin_width, bool pin_depth, bool has_side);

// ---- A30 ratio lock and coupling ----------------------------------------------------------

enum class CoupleMode { None, Silhouette, Adjacent };

struct PinSet {
  bool height = false;
  std::array<bool, 3> width{false, false, false};
  std::array<bool, 3> depth{false, false, false};
};

// Keep width/depth factors while height changes (silhouette). Adjacent: a moved band pulls
// its neighbours by the profile falloff weight. Pinned sliders stay put.
FigureProfile couple_profile(const FigureProfile& before, const FigureProfile& after,
                             CoupleMode mode, const PinSet& pins);

// ---- A31 deformation heat map -------------------------------------------------------------

struct HeatSample {
  double t = 0;       // fraction of height from the floor
  double stretch = 0; // max |scale-1| of width, depth and height
};

struct HeatMap {
  std::vector<HeatSample> samples;
  bool face_pinned = true;
  bool hands_pinned = true;
  bool feet_pinned = true;
  std::string note;
};

HeatMap deformation_heat(const FigureProfile& profile, int rows = 32);

// ---- A32 snapshots ------------------------------------------------------------------------

inline constexpr int kMaxSnapshots = 4;

struct SnapshotBank {
  std::array<std::optional<FigureProfile>, kMaxSnapshots> stash{};
};

bool stash_snapshot(SnapshotBank& bank, int slot, const FigureProfile& profile);
std::optional<FigureProfile> recall_snapshot(const SnapshotBank& bank, int slot);

// ---- A33 squint strip ---------------------------------------------------------------------

inline constexpr int kSquintMinPx = 120;
inline constexpr int kSquintMaxPx = 180;

struct SquintFigure {
  std::string id;
  std::optional<double> height_cm;
  int display_px = 150;
  bool has_art = false;
  std::string note;
};

SquintFigure squint_figure(const std::string& id, std::optional<double> height_cm, bool has_art,
                           int display_px = 150);

// ---- A34 turnaround strip -----------------------------------------------------------------

struct AngleSlot {
  std::string angle;  // front, side, back, three-quarter left, three-quarter right
  bool present = false;
  std::string pose;
  std::string note;  // empty when present; "missing angle" or a pose mismatch
};

std::vector<AngleSlot> turnaround_slots(const std::vector<std::string>& present_angles,
                                        const std::string& current_pose,
                                        const std::vector<std::pair<std::string, std::string>>& plate_poses);

// ---- A39 / A40 / A41 / A42 compare --------------------------------------------------------

struct WipeState {
  double curtain = 0.5;  // 0 = left only, 1 = right only
  bool contour = false;
};

struct LightLayer {
  std::string id;
  std::string angle;
  double opacity = 1.0;
  bool included = true;
  std::string note;
};

// A layer whose angle does not match the peg is left out, not warped in.
std::vector<LightLayer> light_table(const std::vector<LightLayer>& layers, const std::string& peg_angle);

struct AlignMarks {
  std::optional<double> crown;
  std::optional<double> eye;
  std::optional<double> floor;
  std::optional<double> bust;
};

struct AlignResult {
  bool matched = false;
  std::optional<double> residual;  // remaining offset after the chosen peg
  std::string note;
};

AlignResult align_on_peg(const AlignMarks& a, const AlignMarks& b, const std::string& peg);

struct CropBookmark {
  std::string name;  // eyes, bust line, hem, full figure
  double t0 = 0;
  double t1 = 1;
};

std::vector<CropBookmark> default_bookmarks();
std::optional<CropBookmark> bookmark_named(const std::string& name);

// ---- A43 focal length ---------------------------------------------------------------------

enum class FocalPreset { Orthographic, Game35, Portrait85 };

const char* focal_name(FocalPreset p);
// Camera distance in model units for a focal length. Orthographic returns 0.
double focal_camera_distance(FocalPreset p, double figure_height);

struct PerspectivePoint {
  double x = 0, y = 0;
};

// Orthographic when camera_distance is 0. look_y is the look-at height.
PerspectivePoint project_focal(double x, double y, double z, double yaw_deg, double camera_distance,
                               double look_y);

// ---- A44 same / real height ---------------------------------------------------------------

enum class HeightMode { Same, Real };

struct HeightScale {
  std::string id;
  std::optional<double> height_cm;
  double draw_scale = 1.0;  // 1 = same-height unit; real uses cm / tallest
  std::string note;
};

std::vector<HeightScale> height_scales(const std::vector<std::pair<std::string, std::optional<double>>>& figures,
                                       HeightMode mode);

// ---- A48 lineup, A12 station, Q7 ----------------------------------------------------------

struct LineupFigure {
  std::string id;
  std::string name;
  std::optional<double> card_height_cm;
  std::optional<double> lineup_height_cm;
  std::string bust_grade;  // empty: no target
  bool has_art = false;
  bool empty_place = false;
  std::string height_diff;  // Q7: difference only, never an edit
  double station = 0.62;    // A12: shared percent of height
};

struct LineupStage {
  std::vector<LineupFigure> figures;
  std::string note;
};

LineupStage build_lineup(const std::vector<LineupFigure>& in, double station);
// Copies the ring's height fraction to every figure. A figure with no art keeps an empty place.
LineupStage copy_station(LineupStage stage, double station);

// ---- A49 stand-next-to ghost --------------------------------------------------------------

struct NeighbourGhost {
  std::string id;
  std::optional<double> height_cm;
  std::optional<double> current_height_cm;
  std::optional<double> eye_delta_cm;
  std::string note;
};

NeighbourGhost neighbour_ghost(const std::string& id, std::optional<double> neighbour_cm,
                               std::optional<double> current_cm);

// ---- A53 onion / drift, A54 forms, A55 angles ---------------------------------------------

struct VersionSample {
  std::string id;
  std::string form;
  std::optional<double> waist_pct_h;
};

struct DriftChart {
  std::vector<std::string> labels;
  std::vector<std::optional<double>> waist;
  std::string banner;  // mixed form, or empty
};

DriftChart onion_drift(const std::vector<VersionSample>& versions);

struct FormRow {
  std::string form;
  std::optional<double> height_cm;
  std::string note;
};

std::vector<FormRow> forms_strip(const std::vector<FormRow>& forms);

struct AngleBand {
  std::string angle;
  std::optional<double> bust;
  std::optional<double> waist;
  std::optional<double> hips;
  std::string note;
};

std::vector<AngleBand> angle_strip(const std::vector<AngleBand>& angles);

// ---- A18 gauge, A19 loops, A20 stature, A21 clothing --------------------------------------

struct GaugeReading {
  std::string band;
  std::string tick;  // card grade or "no target"
  std::optional<double> envelope_pct_h;
  std::optional<double> body_pct_h;
  std::string note;
};

GaugeReading station_gauge(Band band, const std::string& tick, std::optional<double> envelope_pct_h,
                           std::optional<double> body_pct_h);

struct LoopReading {
  std::string band;
  std::optional<double> width;
  std::optional<double> depth;
  std::optional<double> perimeter;
  bool estimated_ellipse = false;
  std::string note;
};

LoopReading section_loop(Band band, std::optional<double> width, std::optional<double> depth,
                         std::optional<double> perimeter, bool from_mesh);

struct StatureChain {
  std::optional<double> crown;
  std::optional<double> neck;
  std::optional<double> waist;
  std::optional<double> hip;
  std::optional<double> knee;
  std::optional<double> ankle;
  std::optional<double> heel_offset;
};

struct StatureReading {
  std::optional<double> pixel_height;
  std::optional<double> chain_minus_heel;
  std::string note;
};

StatureReading stature_ruler(const StatureChain& chain);

struct ClothingAllowance {
  std::optional<double> body;
  std::optional<double> envelope;
  std::optional<double> allowance;
  bool single_outline = false;
  std::string note;
};

ClothingAllowance clothing_allowance(std::optional<double> body, std::optional<double> envelope,
                                     bool segmentation_present);

// ---- Q5 card diff (review only) -----------------------------------------------------------

struct CardDiffField {
  std::string field;
  std::string old_value;
  std::string new_value;
};

struct CardDiff {
  std::string id;
  std::vector<CardDiffField> fields;
  bool wrote_card = false;
  std::string note;
};

CardDiff proposal_card_diff(const std::string& id, const FigureProfile& before,
                            const FigureProfile& after);

}  // namespace rp::dashboard::figure_lab
