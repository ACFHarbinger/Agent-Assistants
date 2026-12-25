#pragma once
// Figure Lab M4 (VIZ-STUDIO): proxy fit notes, blend, handoff, held-out angle, lighting
// labels, pose-corrected ghost, wire vs texture, synced yaw, cast ripple, mannequins and
// turnaround plates. Qt-free.
//
// Measurements never write a card. Missing marks, missing references and missing angles stay
// missing: this file never invents a centimetre, a B/W/H target, or a reference proportion.

#include <array>
#include <optional>
#include <string>
#include <vector>

#include "screens/figure_lab/core/figure_profile.hpp"
#include "screens/figure_lab/core/m3.hpp"

namespace rp::dashboard::figure_lab {

// ---- measured spans used by M4 ------------------------------------------------------------

struct MeasuredSpans {
  std::optional<double> height;     // crown-to-floor in the view's units, or cm when scaled
  std::optional<double> bust_w;
  std::optional<double> bust_d;
  std::optional<double> waist_w;
  std::optional<double> waist_d;
  std::optional<double> hip_w;
  std::optional<double> hip_d;
  std::optional<double> shoulder_w;
  std::optional<double> underbust_w;
  std::optional<double> leg_length;
  std::string unit;  // "units", "cm", or empty
};

std::vector<std::string> missing_span_names(const MeasuredSpans& spans);

// ---- A36 proxy fit notes ------------------------------------------------------------------

struct ProxyFitNote {
  bool fitted = false;
  std::vector<std::string> missing;
  std::optional<double> residual;  // mean |proxy - measured| / measured, when both exist
  std::string licence;             // hand-made; no third-party mesh
  std::string note;
};

ProxyFitNote proxy_fit_note(const MeasuredSpans& measured, const MeasuredSpans& proxy_read);

// ---- A37 blend triangle and match-this-reference ------------------------------------------

inline constexpr int kMaxBlendRefs = 3;

struct BlendRef {
  std::string id;
  MeasuredSpans spans;
  bool captured = false;  // true only when live measurements were stored
};

struct BlendWeights {
  double a = 1.0;
  double b = 0.0;
  double c = 0.0;
};

struct BlendLock {
  std::string measurement;  // "bust_w", "waist_w", ...
  int corner = 0;           // 0, 1 or 2
};

struct BlendResult {
  MeasuredSpans mixed;
  BlendWeights weights;
  std::vector<std::string> missing;
  std::string note;
};

// Barycentric mix of up to three captured references. A missing reference is named; its
// weight is not redistributed onto invented numbers.
BlendResult blend_references(const std::array<BlendRef, kMaxBlendRefs>& refs, BlendWeights weights,
                             const std::vector<BlendLock>& locks);

struct MatchReference {
  bool applied = false;
  FigureProfile profile;
  std::string note;
};

// Copies measured span ratios onto slider factors. Refuses when the reference or the current
// figure has no measured span for that band.
MatchReference match_this_reference(const FigureProfile& current, const MeasuredSpans& live,
                                    const BlendRef& reference);

// ---- A38 handoff card ---------------------------------------------------------------------

struct HandoffCard {
  std::string json;          // proportion deltas
  std::string instructions;  // plain words
  bool wrote_card = false;
  std::string note;
};

HandoffCard proportion_handoff(const std::string& id, const FigureProfile& before,
                               const FigureProfile& after, const MeasuredSpans& before_spans,
                               const MeasuredSpans& after_spans);

// ---- A46 held-out angle -------------------------------------------------------------------

struct HeldOutAngle {
  bool revealed = false;
  std::optional<double> front_width;
  std::optional<double> side_width;
  std::optional<double> three_quarter_width;
  std::optional<double> residual;
  std::string note;
};

HeldOutAngle held_out_angle(std::optional<double> front_width, std::optional<double> side_width,
                            std::optional<double> three_quarter_width);

// ---- A47 lighting labels ------------------------------------------------------------------

enum class LightName { NeutralFlat, TopDown, Rim, Cel };

const char* light_preset_name(LightName p);

// ---- A22 pose-corrected ghost -------------------------------------------------------------

struct PoseChain {
  std::optional<double> crown;
  std::optional<double> neck;
  std::optional<double> waist;
  std::optional<double> hip;
  std::optional<double> knee;
  std::optional<double> ankle;
  std::optional<double> floor;
};

struct PoseGhost {
  bool drawn = false;
  std::optional<double> chain_length;
  std::optional<double> planted_stature;
  std::vector<std::string> missing;
  std::string note;  // always labelled "correction" when drawn
};

PoseGhost pose_corrected_ghost(const PoseChain& chain);

// ---- A23 wire vs texture span -------------------------------------------------------------

struct SpanGap {
  std::optional<double> wire;
  std::optional<double> texture;
  std::optional<double> gap;
  std::string note;
};

SpanGap wire_vs_texture(std::optional<double> wire, std::optional<double> texture, bool line_layer);

// ---- A50 synced yaw -----------------------------------------------------------------------

struct SyncedYaw {
  double yaw_deg = 0;
  int models_shown = 0;
  std::vector<std::string> missing;
  std::string note;
};

SyncedYaw synced_turntable(double yaw_deg, const std::vector<std::string>& loaded_ids,
                           const std::vector<std::string>& unloaded_ids);

// ---- A51 cast ripple ----------------------------------------------------------------------

struct RippleFigure {
  std::string id;
  std::optional<double> height_cm;
  bool edited = false;
};

struct CastRipple {
  std::vector<RippleFigure> figures;
  std::optional<double> edited_height_cm;
  std::string nearest_id;
  std::optional<double> nearest_delta_cm;
  std::string note;
  bool wrote = false;
};

CastRipple cast_ripple(const std::vector<RippleFigure>& cast, const std::string& current_id,
                       double height_scale);

// ---- A52 mannequin for an empty cell ------------------------------------------------------

struct MannequinPlace {
  std::string x;
  std::string y;
  bool placed = false;
  std::optional<double> height_cm;  // never invented from a grade
  std::string note;
};

MannequinPlace empty_cell_mannequin(const std::string& x, const std::string& y,
                                    std::optional<double> height_cm);

// ---- A35 height divider -------------------------------------------------------------------

struct HeightSplit {
  std::optional<double> extra;
  std::optional<double> legs;
  std::optional<double> torso;
  std::string note;
};

HeightSplit spend_extra_height(std::optional<double> extra, double divider,
                               std::optional<double> knee_mark);

// ---- A57 plate names ----------------------------------------------------------------------

std::vector<std::string> turnaround_plate_names();

}  // namespace rp::dashboard::figure_lab
