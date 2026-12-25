#pragma once
// Figure Lab M2 (VIZ-STUDIO): honest-number rules. Qt-free.
//
// Pose and form groups, landmark hashes, dropout disclosure, the flip test, split scores,
// half-spans, body versus envelope, the measurement camera, the tolerance corridor,
// proportion readouts, replayable proposal shots, and single- versus multi-view comparison.
// None of these write a card. Confidence, groups and corridor colours are labels.

#include <array>
#include <optional>
#include <string>
#include <vector>

#include "screens/figure_lab/core/figure_profile.hpp"

namespace rp::dashboard::figure_lab {

// ---- A03 landmark records -----------------------------------------------------------------

struct LandmarkMeta {
  std::string sha256;
  std::string source;  // path relative to `root`
  std::string root;    // declared root, e.g. "repo" or "studio"
  int width = 0;
  int height = 0;
  std::string form;
  std::string pose;
  std::optional<double> yaw;
  std::optional<double> heel_offset;
  std::string station_source;  // "marked", "derived", "proxy"
  Confidence confidence = Confidence::Low;
};

// Empty when the stored marks may be reused. Otherwise plain words, including "stale marks".
std::string landmark_stale_reason(const LandmarkMeta& stored, const std::string& sha256, int width,
                                  int height);

// ---- A05 pose and form groups -------------------------------------------------------------

struct AssetTag {
  std::string id;
  std::string form;
  std::string pose;
};

struct PoseFormGroup {
  std::string form;
  std::string pose;
  std::vector<std::string> ids;
};

std::vector<PoseFormGroup> group_by_pose_form(const std::vector<AssetTag>& assets);
bool mixed_pose_or_form(const std::vector<AssetTag>& assets);
// "scores are not a ranking" when the comparison mixes poses or forms; empty otherwise.
std::string ranking_banner(const std::vector<AssetTag>& assets);
// Drift is computed only inside one form. Empty when the two assets share a form.
std::string drift_block_reason(const AssetTag& a, const AssetTag& b);

// ---- A06 dropout disclosure ---------------------------------------------------------------

struct SpanScore {
  std::string id;
  std::optional<double> span;  // nullopt: no usable span
  std::string drop_reason;     // why the span was dropped; empty when kept
};

struct DropoutReport {
  std::optional<double> printed_average;  // kept figures only
  double range_low = 0;                   // dropouts put back at zero
  double range_high = 0;
  std::vector<std::string> dropped;       // "id: reason"
  std::vector<std::string> grey_places;   // figures with no usable span
  int kept = 0;
};

DropoutReport disclose_dropouts(const std::vector<SpanScore>& scores);

// ---- A07 flip test ------------------------------------------------------------------------

struct FlipResult {
  bool tie = false;
  std::string winner;        // empty on a tie
  std::string recheck_edge;  // the endpoint worth rechecking
  double score_a = 0;
  double score_b = 0;
};

// Recompute both scores with endpoint nudges of `nudge` (for example one annotation pixel).
// Prints a tie when the order can flip. `pose_only` is used when there are pose points but
// no comparable spans: the pose result stands alone.
FlipResult flip_test(double score_a, double score_b, double nudge, bool pose_only = false);

// ---- A08 split scores ---------------------------------------------------------------------

struct SplitScores {
  std::optional<double> pose;   // hands, feet, knees
  std::optional<double> head;   // eyes, chin, crown
  std::optional<double> shape;  // spans
};

// A sentence generated from the three scores. Never a fixed verdict.
std::string generated_verdict(const SplitScores& scores);

// ---- A09 half-spans -----------------------------------------------------------------------

struct HalfSpans {
  double left = 0;
  double right = 0;
  double gap = 0;
  std::string carries;  // "left", "right", or "both"
};

HalfSpans half_spans(double min_x, double max_x, double centre_x = 0);

// ---- A10 body versus envelope -------------------------------------------------------------

struct BodyEnvelope {
  double body = 0;
  double envelope = 0;
  bool single_outline = false;  // no mask / no part cuts
  std::string label;            // "body", "envelope", or "single outline"
};

BodyEnvelope body_vs_envelope(double body, double envelope, bool segmentation_present);

// ---- A13 measurement camera ---------------------------------------------------------------

inline constexpr double kCameraLockDeg = 2.0;

bool camera_on_preset(double yaw_deg, double preset_yaw_deg, double lock_deg = kCameraLockDeg);
// Percent of height per pixel at the current 2D scale. nullopt when the figure has no height.
std::optional<double> percent_h_per_pixel(double crown_to_floor_px);

// ---- A15 tolerance corridor ---------------------------------------------------------------

enum class Corridor { Within, Borderline, Drift, Grey };
const char* corridor_name(Corridor c);  // "within", "borderline", "drift", "grey"

inline constexpr double kDefaultToleranceH = 0.02;  // ±2 %H until Cross sets one

// `measured` and `target` are fractions of height (or any shared unit). Low-confidence
// readings are grey, not red. Display only.
Corridor tolerance_corridor(double measured, double target, double tolerance = kDefaultToleranceH,
                            Confidence confidence = Confidence::Good);

// ---- A16 proportion readouts --------------------------------------------------------------

struct ProportionInput {
  double height = 0;       // crown to floor, any unit
  double head = 0;         // crown to chin
  double chin = 0;         // chin height from the floor
  double shoulder = 0;
  double bust = 0;
  double waist = 0;
  double hips = 0;
  double knee = 0;
  double ankle = 0;
  double underbust = 0;
  double bust_span = 0;
  double waist_span = 0;
  double hips_span = 0;
  double shoulder_span = 0;
  double heel_offset = 0;  // subtracted from height when heels are off
};

struct ProportionReadout {
  std::optional<double> head_units;
  std::optional<double> waist_to_hip;
  std::optional<double> bust_to_waist;
  std::optional<double> bust_to_underbust;
  std::optional<double> shoulder_to_hip;
  std::optional<double> leg_to_torso;
  double stature = 0;  // height, or height minus heel_offset when heels are off
};

ProportionReadout proportion_readout(const ProportionInput& in, bool heels_on);

// ---- A26 replayable proposals -------------------------------------------------------------

struct ProposalShot {
  std::string camera_preset;
  std::array<double, 3> station_fractions{0.72, 0.62, 0.52};
  std::vector<std::string> excluded_spans;
  std::string crop;
  std::string image_sha256;
  std::string mesh_sha256;
};

struct ReplayCheck {
  bool can_replay = false;
  std::string reason;  // empty when the shot can be replayed
};

ReplayCheck replay_shot(const ProposalShot& shot, const std::string& image_sha256,
                        const std::string& mesh_sha256);

// ---- A45 single vs multi comparison -------------------------------------------------------

struct MakerReading {
  std::string id;
  std::string maker;  // invented maker ids in tests, e.g. "alpha", "beta"
  std::string form;
  std::string pose;
  double shape_score = 0;
};

struct MakerCompare {
  std::vector<PoseFormGroup> groups;
  std::string banner;
  FlipResult flip;
  std::string verdict;
};

MakerCompare compare_makers(const MakerReading& a, const MakerReading& b, double nudge);

// ---- Q7 height difference -----------------------------------------------------------------

// Plain words for card vs model vs an optional lineup-table height. Never edits either side.
std::string height_difference_text(std::optional<double> card_cm, std::optional<double> model_cm,
                                   std::optional<double> lineup_cm);

}  // namespace rp::dashboard::figure_lab
