// Qt-free ctest for the Stats screen core (#230) and Colour Study (#648).

#include <cmath>
#include <cstdlib>
#include <iostream>
#include <string>
#include <vector>

#include "core/json/json_lite.hpp"
#include "screens/stats/stats_model.hpp"

using namespace rp::dashboard::stats;

namespace {

void expect(bool cond, const char* msg) {
  if (!cond) {
    std::cerr << "FAIL: " << msg << "\n";
    std::exit(1);
  }
}

bool near(double a, double b, double eps = 1e-2) { return std::abs(a - b) <= eps; }

}  // namespace

int main() {
  // ---- Existing Telemetry Report tests (#230) -------------------------------
  const std::string body = R"({
    "events": 120, "runs": 6, "wins": 5, "losses": 1, "fights": 40,
    "win_rate": 0.8333, "rejected_lines": 3, "source": "local",
    "cards": [{"id": "strike", "count": 9}, {"id": "block", "count": 4}],
    "bands": [{"band": 1, "count": 7}],
    "encounters": [{"id": "annex-gate", "wins": 5, "losses": 1}],
    "benchmarks": [{"name": "rp_sim", "games_per_min": 12.5, "lines": 300, "verdict": "pass", "source": "ci"}],
    "disclaimer": "advisory only"
  })";
  rp::dashboard::json_lite::Value root;
  expect(rp::dashboard::json_lite::parse(body, root), "parse body");
  StatsReport r;
  expect(parse_stats_report(root, r), "parse report");
  expect(r.runs == 6 && r.wins == 5 && r.losses == 1 && r.fights == 40, "counts");
  expect(r.win_rate.has_value() && *r.win_rate > 0.833 && *r.win_rate < 0.834, "win_rate");
  expect(format_win_rate(r.win_rate) == "83.3%", "win rate format");
  expect(format_win_rate(std::nullopt) == "no finished runs", "null win rate");
  expect(r.cards.size() == 2 && r.cards[0].id == "strike" && r.cards[0].count == 9, "cards");
  expect(r.bands.size() == 1 && r.bands[0].band == 1, "bands");
  expect(r.encounters.size() == 1 && format_encounter_rate(5, 1) == "83%", "encounter rate");
  expect(format_encounter_rate(0, 0) == "—", "empty encounter rate");
  expect(r.benchmarks.size() == 1 && r.benchmarks[0].games_per_min == 12.5, "benchmarks");
  expect(r.disclaimer == "advisory only" && r.source == "local", "strings");

  expect(!parse_stats_report(rp::dashboard::json_lite::Value::array(), r), "reject non-object");

  const auto ingest = build_ingest_payload("{\"a\":1}", "");
  expect(ingest.find("text") && ingest.find("text")->is_string(), "ingest text");
  expect(ingest.find("path") == nullptr, "ingest omits empty path");
  const auto both = build_ingest_payload("", "/tmp/x.jsonl");
  expect(both.find("text") == nullptr && both.find("path"), "ingest path only");
  expect(rp::dashboard::json_lite::dump(build_ingest_payload("", "")) == "{}", "ingest empty object");

  // ---- HITL Colour Study Core tests (#648) --------------------------------
  {
    const RgbColor c1{210, 95, 45};
    const HsvColor hsv = rgb_to_hsv(c1);
    const RgbColor rt = hsv_to_rgb(hsv);
    expect(std::abs(int(rt.r) - int(c1.r)) <= 1 && std::abs(int(rt.g) - int(c1.g)) <= 1 &&
               std::abs(int(rt.b) - int(c1.b)) <= 1,
           "hsv roundtrip");
    expect(hsv_to_rgb({0.0, 0.0, 0.0}) == (RgbColor{0, 0, 0}), "hsv black");
    expect(hsv_to_rgb({0.0, 0.0, 100.0}) == (RgbColor{255, 255, 255}), "hsv white");
  }

  {
    const RgbColor black{0, 0, 0};
    const RgbColor white{255, 255, 255};
    const RgbColor warm{200, 120, 60};
    expect(near(delta_e_cie76(warm, warm), 0.0, 1e-6), "cie76 identical is 0");
    expect(near(delta_e_oklab(warm, warm), 0.0, 1e-6), "oklab identical is 0");
    expect(near(delta_e_cie76(black, white), 100.0, 0.5), "cie76 black-white ~100");
    expect(near(delta_e_oklab(black, white), 100.0, 0.5), "oklab black-white ~100");
    expect(near(signed_hue_delta_deg(10.0, 350.0), 20.0, 1e-6), "hue wrap +20");
    expect(near(signed_hue_delta_deg(350.0, 10.0), -20.0, 1e-6), "hue wrap -20");
    expect(format_hex(RgbColor{15, 160, 255}) == "#0fa0ff", "format hex");
  }

  // Deterministic k-means palette extraction
  {
    std::vector<RgbColor> pixels;
    const std::vector<RgbColor> seeds = {
        {20, 24, 42}, {72, 66, 118}, {140, 92, 74}, {198, 168, 92}, {240, 232, 212}};
    for (const auto& s : seeds) {
      for (int k = 0; k < 20; ++k) pixels.push_back(s);
    }
    const auto pal_a = extract_palette_kmeans(pixels, kColourStudySwatches);
    const auto pal_b = extract_palette_kmeans(pixels, kColourStudySwatches);
    expect(pal_a.size() == 5 && pal_b.size() == 5, "extract 5 swatches");
    for (size_t i = 0; i < pal_a.size(); ++i) {
      expect(pal_a[i].color == pal_b[i].color, "deterministic extraction");
      expect(delta_e_cie76(pal_a[i].color, seeds[i]) < 2.0, "extracted matches seed");
    }
    const auto empty_pal = extract_palette_kmeans({}, kColourStudySwatches);
    expect(empty_pal.size() == 5, "empty pixel fallback has 5 swatches");
  }

  // Blindness contract + accuracy + directional eye-bias diagnostics
  {
    const auto& packs = builtin_colour_study_packs();
    expect(packs.size() >= 5, "builtin packs available");

    ColourStudySession session;
    expect(!session.is_locked(), "starts unlocked/blind");
    expect(!session.revealed_targets().has_value(), "targets strictly hidden before lock");
    expect(!session.evaluation().has_value(), "evaluation strictly hidden before lock");
    expect(session.swatch_count() == 5, "5 swatch slots");
    for (const auto& u : session.user_swatches()) {
      expect(u == (RgbColor{128, 128, 128}), "initial user swatches neutral grey");
    }

    // Round 1: exact match on pack 0
    const auto& pack0 = packs[0];
    for (int i = 0; i < 5; ++i) {
      session.set_user_swatch(i, pack0.swatches[static_cast<size_t>(i)].color);
    }
    expect(!session.revealed_targets().has_value(), "still hidden prior to lock");
    const auto& ev1 = session.lock_and_evaluate();
    expect(session.is_locked(), "locked after evaluate");
    expect(session.revealed_targets().has_value(), "targets revealed after lock");
    expect(session.evaluation().has_value(), "eval revealed after lock");
    expect(near(ev1.mean_delta_e_cie76, 0.0, 1e-4), "exact match cie76 == 0");
    expect(near(ev1.mean_delta_e_oklab, 0.0, 1e-4), "exact match oklab == 0");
    expect(near(ev1.overall_accuracy_pct, 100.0, 1e-4), "exact match 100%");
    expect(session.history().size() == 1, "history recorded round 1");

    // Mutating after lock must be ignored
    const RgbColor before_attempt = session.user_swatches()[0];
    session.set_user_swatch(0, {255, 0, 0});
    expect(session.user_swatches()[0] == before_attempt, "locked attempt immutable");

    // Round 2: deliberate positive lightness + positive saturation bias on custom study
    session.load_custom_study("Warm Test", {
        {"1 · Dark", {40, 35, 35}},
        {"2 · Mid", {110, 80, 70}},
        {"3 · Base", {130, 100, 90}},
        {"4 · Lit", {160, 120, 105}},
        {"5 · High", {190, 155, 135}},
    });
    expect(!session.is_locked(), "new custom study resets lock");
    expect(!session.revealed_targets().has_value(), "targets hidden again on new study");
    expect(session.history().size() == 1, "history preserved across studies");

    // Mix noticeably brighter & more saturated swatches
    session.set_user_swatch(0, {95, 50, 40});
    session.set_user_swatch(1, {175, 105, 75});
    session.set_user_swatch(2, {195, 125, 95});
    session.set_user_swatch(3, {225, 150, 110});
    session.set_user_swatch(4, {245, 195, 160});

    const auto& ev2 = session.lock_and_evaluate();
    expect(ev2.mean_value_delta > 8.0, "detects positive lightness bias");
    expect(ev2.mean_chroma_delta > 4.0, "detects positive saturation bias");
    expect(ev2.overall_accuracy_pct < 85.0 && ev2.overall_accuracy_pct > 10.0,
           "bounded accuracy score");
    expect(session.history().size() == 2, "history recorded round 2");

    session.reset_attempt();
    expect(!session.is_locked(), "reset unlocks for blind retry");
    expect(!session.revealed_targets().has_value(), "reset re-hides targets");
    expect(session.history().size() == 2, "reset keeps history");
  }

  std::cout << "stats_core_test OK\n";
  return 0;
}
