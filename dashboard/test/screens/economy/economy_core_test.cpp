// Qt-free ctest for the Economy & Hand-Built Card Designer core (#230, #643).

#include <cmath>
#include <cstdlib>
#include <iostream>
#include <string>

#include "core/json/json_lite.hpp"
#include "screens/economy/economy_model.hpp"

using namespace rp::dashboard::economy;
using rp::dashboard::json_lite::Value;

namespace {

void expect(bool cond, const char* msg) {
  if (!cond) {
    std::cerr << "FAIL: " << msg << "\n";
    std::exit(1);
  }
}

bool near(double a, double b, double eps = 1e-3) { return std::fabs(a - b) <= eps; }

bool has_warning(const CardEvalResult& r, const std::string& needle) {
  for (const auto& w : r.outlier_warnings) {
    if (w.find(needle) != std::string::npos) return true;
  }
  return false;
}

}  // namespace

int main() {
  // 1. Existing ledger tests (#230).
  const std::string body = R"({
    "disclaimer": "not a Steamworks report",
    "gross_cents": 12345, "cost_cents": 500, "net_cents": 11845,
    "by_sku": [{"sku": "base", "gross_cents": 12345, "cost_cents": 500, "units": 3}],
    "entries": [{"id": "e1", "sku": "base", "kind": "sale", "date": "2026-11-06",
                 "units": 1, "price_cents": 4115, "note": "launch"}]
  })";
  Value root;
  expect(rp::dashboard::json_lite::parse(body, root), "parse body");
  Ledger l;
  expect(parse_ledger(root, l), "parse ledger");
  expect(l.gross_cents == 12345 && l.net_cents == 11845, "totals");
  expect(l.by_sku.size() == 1 && l.by_sku[0].sku == "base", "by_sku");
  expect(l.entries.size() == 1 && l.entries[0].price_cents == 4115, "entries");
  expect(money(12345) == "$123.45", "money positive");
  expect(money(-50) == "-$0.50", "money negative");
  expect(money(0) == "$0.00", "money zero");
  expect(dollars_to_cents("12.50") == 1250, "dollars to cents");
  expect(dollars_to_cents("0.01") == 1, "dollars rounding");
  expect(dollars_to_cents("abc") == 0, "dollars invalid");
  const auto payload = build_entry_payload("ao_dlc", "cost", "2026-11-25", 2, "9.99", "fee");
  expect(payload.string_or("sku") == "ao_dlc" && payload.int_or("units") == 2, "payload fields");
  expect(payload.int_or("price_cents") == 999, "payload cents");
  expect(payload.string_or("note") == "fee", "payload note");
  expect(!parse_ledger(Value::array(), l), "reject non-object");

  // 2. Card Designer catalog parsing (#643).
  const std::string cat_json = R"json({
    "notice": "Hand-authored card designer only.",
    "rp_sim_available": true,
    "rp_sim_status": "rp_sim binary ready (live simulation)",
    "loadouts": ["p_a_start", "p_a_full"],
    "encounters": ["stage_3/michiko_izumi_tsuki.json", "sample_encounter.json"],
    "templates": [
      {"id": "strike", "name": "Strike", "cost": 1, "damage": 6, "block": 0, "draw": 0,
       "energy_gain": 0, "allure": 0, "flip_stance": false, "retain": false, "exhaust": false,
       "target": "single_enemy", "tempo_tag": "standard", "text": "Deal 6 damage", "source": "p_a"}
    ]
  })json";
  Value cat_root;
  expect(rp::dashboard::json_lite::parse(cat_json, cat_root), "parse catalog");
  CardCatalog catalog;
  expect(parse_card_catalog(cat_root, catalog), "parse_card_catalog");
  expect(catalog.rp_sim_available, "rp_sim_available");
  expect(catalog.templates.size() == 1 && catalog.templates[0].id == "strike", "template strike");
  expect(catalog.templates[0].damage == 6 && catalog.templates[0].cost == 1, "strike stats");

  // 3. Local balance evaluation & outlier detection.
  CardDraft strike = catalog.templates[0];
  const CardEvalResult strike_eval = evaluate_card_locally(strike);
  expect(near(strike_eval.metrics.damage_per_energy, 6.0), "strike dmg/E");
  expect(near(strike_eval.metrics.block_per_energy, 0.0), "strike blk/E");
  expect(strike_eval.outlier_warnings.empty(), "strike has no outlier warnings");

  CardDraft broken;
  broken.id = "broken_0";
  broken.name = "Broken Zero";
  broken.cost = 0;
  broken.damage = 12;
  broken.draw = 1;
  broken.energy_gain = 1;
  const CardEvalResult broken_eval = evaluate_card_locally(broken);
  expect(near(broken_eval.metrics.damage_per_energy, 24.0), "0-cost 12dmg = 24 dmg/E");
  expect(has_warning(broken_eval, "0-cost outlier"), "0-cost outlier warning");
  expect(has_warning(broken_eval, "Free-cycle outlier"), "free-cycle outlier warning");
  expect(has_warning(broken_eval, "High damage efficiency"), "high dmg/E warning");

  CardDraft blank_zero;
  blank_zero.cost = 1;
  blank_zero.damage = 0;
  blank_zero.block = 0;
  const CardEvalResult zero_eval = evaluate_card_locally(blank_zero);
  expect(has_warning(zero_eval, "Zero-effect"), "zero-effect warning");

  // 4. Payload building & server eval result parsing (rp_sim + analytical fallback).
  const Value eval_req =
      build_card_eval_payload(strike, "p_a_start", "stage_3/michiko_izumi_tsuki.json", 16, 7);
  expect(eval_req.string_or("id") == "strike", "eval req id");
  expect(eval_req.string_or("loadout") == "p_a_start", "eval req loadout");
  expect(eval_req.int_or("games") == 16, "eval req games");

  const std::string sim_resp = R"json({
    "card": {"id": "strike", "name": "Strike+", "cost": 1, "damage": 9, "block": 0, "draw": 0},
    "metrics": {
      "damage_per_energy": 9.0, "block_per_energy": 0.0, "value_per_energy": 9.0, "power_score": 9.0,
      "win_rate_baseline": 0.8125, "win_rate_with_card": 0.9375, "win_rate_delta": 0.125,
      "avg_turns_baseline": 11.94, "avg_turns_with_card": 9.5, "tempo_delta": 2.44,
      "avg_hp_lost_baseline": 33.1, "avg_hp_lost_with_card": 24.0
    },
    "evaluator_mode": "rp_sim",
    "rp_sim_available": true,
    "evaluator_label": "Live rp_sim (greedy, 16 games, seed 7)",
    "outlier_warnings": [],
    "loadout": "p_a_start",
    "encounter": "stage_3/michiko_izumi_tsuki.json"
  })json";
  Value sim_root;
  expect(rp::dashboard::json_lite::parse(sim_resp, sim_root), "parse sim resp");
  CardEvalResult parsed_sim;
  expect(parse_card_eval_result(sim_root, parsed_sim), "parse_card_eval_result");
  expect(parsed_sim.evaluator_mode == "rp_sim" && parsed_sim.rp_sim_available, "sim mode");
  expect(near(parsed_sim.metrics.win_rate_delta, 0.125), "sim win_rate_delta");
  expect(near(parsed_sim.metrics.tempo_delta, 2.44), "sim tempo_delta");

  std::cout << "economy_core_test OK\n";
  return 0;
}
