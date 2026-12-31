#include "economy_model.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>

namespace rp::dashboard::economy {

namespace {

double double_or(const json_lite::Value& obj, const char* key, double fallback) {
  const auto* v = obj.find(key);
  if (!v || !v->is_number()) return fallback;
  return v->type == json_lite::Value::Type::Int ? static_cast<double>(v->int_val) : v->double_val;
}

double round2(double value) { return std::round(value * 100.0) / 100.0; }

double round4(double value) { return std::round(value * 10000.0) / 10000.0; }

std::string fmt2(double value) {
  char buf[48];
  std::snprintf(buf, sizeof(buf), "%.2f", value);
  return buf;
}

std::string fmt1(double value) {
  char buf[48];
  std::snprintf(buf, sizeof(buf), "%.1f", value);
  return buf;
}

std::string sanitized_id(const std::string& raw) {
  std::string out;
  for (unsigned char ch : raw) {
    if (ch >= 'A' && ch <= 'Z') {
      out.push_back(static_cast<char>(ch - 'A' + 'a'));
    } else if ((ch >= 'a' && ch <= 'z') || (ch >= '0' && ch <= '9') || ch == '_') {
      out.push_back(static_cast<char>(ch));
    }
    if (out.size() >= 48) break;
  }
  return out.empty() ? std::string("custom_card") : out;
}

}  // namespace

bool parse_ledger(const json_lite::Value& root, Ledger& out) {
  if (!root.is_object()) return false;
  out = Ledger{};
  out.disclaimer = root.string_or("disclaimer");
  out.gross_cents = root.int_or("gross_cents");
  out.cost_cents = root.int_or("cost_cents");
  out.net_cents = root.int_or("net_cents");
  if (const auto* by = root.find("by_sku")) {
    if (by->is_array()) {
      for (const auto& r : by->arr_val) {
        out.by_sku.push_back({r.string_or("sku"), r.int_or("gross_cents"),
                              r.int_or("cost_cents"), r.int_or("units")});
      }
    }
  }
  if (const auto* entries = root.find("entries")) {
    if (entries->is_array()) {
      for (const auto& e : entries->arr_val) {
        out.entries.push_back({e.string_or("id"), e.string_or("sku"), e.string_or("kind"),
                               e.string_or("date"), e.int_or("units"),
                               e.int_or("price_cents"), e.string_or("note")});
      }
    }
  }
  return true;
}

std::string money(int64_t cents) {
  const int64_t abs_c = cents < 0 ? -cents : cents;
  char buf[40];
  std::snprintf(buf, sizeof(buf), "%s$%lld.%02lld", cents < 0 ? "-" : "",
                static_cast<long long>(abs_c / 100), static_cast<long long>(abs_c % 100));
  return buf;
}

int64_t dollars_to_cents(const std::string& dollars) {
  char* end = nullptr;
  const double d = std::strtod(dollars.c_str(), &end);
  if (end == dollars.c_str()) return 0;
  const double cents = d * 100.0;
  return static_cast<int64_t>(cents < 0 ? cents - 0.5 : cents + 0.5);
}

json_lite::Value build_entry_payload(const std::string& sku,
                                     const std::string& kind,
                                     const std::string& date,
                                     int64_t units,
                                     const std::string& dollars,
                                     const std::string& note) {
  return json_lite::Value::object({
      {"sku", json_lite::Value::string(sku)},
      {"kind", json_lite::Value::string(kind)},
      {"date", json_lite::Value::string(date)},
      {"units", json_lite::Value::integer(units)},
      {"price_cents", json_lite::Value::integer(dollars_to_cents(dollars))},
      {"note", json_lite::Value::string(note)},
  });
}

bool parse_card_draft(const json_lite::Value& obj, CardDraft& out) {
  if (!obj.is_object()) return false;
  out = CardDraft{};
  out.id = obj.string_or("id", "custom_card");
  out.name = obj.string_or("name", out.id);
  out.cost = static_cast<int>(std::clamp<int64_t>(obj.int_or("cost", 1), 0, 10));
  out.damage = static_cast<int>(std::clamp<int64_t>(obj.int_or("damage", 0), 0, 200));
  out.block = static_cast<int>(std::clamp<int64_t>(obj.int_or("block", 0), 0, 200));
  out.draw = static_cast<int>(std::clamp<int64_t>(obj.int_or("draw", 0), 0, 10));
  out.energy_gain = static_cast<int>(std::clamp<int64_t>(obj.int_or("energy_gain", 0), 0, 10));
  out.allure = static_cast<int>(std::clamp<int64_t>(obj.int_or("allure", 0), -10, 10));
  out.flip_stance = obj.bool_or("flip_stance", false);
  out.retain = obj.bool_or("retain", false);
  out.exhaust = obj.bool_or("exhaust", false);
  out.target = obj.string_or("target", "single_enemy");
  out.tempo_tag = obj.string_or("tempo_tag", "standard");
  out.text = obj.string_or("text");
  out.source = obj.string_or("source", "blank");
  return true;
}

bool parse_card_catalog(const json_lite::Value& root, CardCatalog& out) {
  if (!root.is_object()) return false;
  out = CardCatalog{};
  out.notice = root.string_or("notice");
  out.rp_sim_available = root.bool_or("rp_sim_available", false);
  out.rp_sim_status = root.string_or("rp_sim_status");
  if (const auto* loadouts = root.find("loadouts")) {
    if (loadouts->is_array()) {
      for (const auto& item : loadouts->arr_val) {
        if (item.is_string()) out.loadouts.push_back(item.str_val);
      }
    }
  }
  if (const auto* encounters = root.find("encounters")) {
    if (encounters->is_array()) {
      for (const auto& item : encounters->arr_val) {
        if (item.is_string()) out.encounters.push_back(item.str_val);
      }
    }
  }
  if (const auto* templates = root.find("templates")) {
    if (templates->is_array()) {
      for (const auto& item : templates->arr_val) {
        CardDraft d;
        if (parse_card_draft(item, d)) out.templates.push_back(std::move(d));
      }
    }
  }
  return true;
}

json_lite::Value build_card_draft_payload(const CardDraft& draft) {
  return json_lite::Value::object({
      {"id", json_lite::Value::string(sanitized_id(draft.id))},
      {"name", json_lite::Value::string(draft.name.empty() ? std::string("Untitled Card") : draft.name)},
      {"cost", json_lite::Value::integer(draft.cost)},
      {"damage", json_lite::Value::integer(draft.damage)},
      {"block", json_lite::Value::integer(draft.block)},
      {"draw", json_lite::Value::integer(draft.draw)},
      {"energy_gain", json_lite::Value::integer(draft.energy_gain)},
      {"allure", json_lite::Value::integer(draft.allure)},
      {"flip_stance", json_lite::Value::boolean(draft.flip_stance)},
      {"retain", json_lite::Value::boolean(draft.retain)},
      {"exhaust", json_lite::Value::boolean(draft.exhaust)},
      {"target", json_lite::Value::string(draft.target)},
      {"tempo_tag", json_lite::Value::string(draft.tempo_tag)},
      {"text", json_lite::Value::string(draft.text)},
  });
}

json_lite::Value build_card_eval_payload(const CardDraft& draft,
                                         const std::string& loadout,
                                         const std::string& encounter,
                                         int games,
                                         int seed) {
  auto payload = build_card_draft_payload(draft);
  payload.obj_val.emplace_back("loadout", json_lite::Value::string(loadout));
  payload.obj_val.emplace_back("encounter", json_lite::Value::string(encounter));
  payload.obj_val.emplace_back("games", json_lite::Value::integer(games));
  payload.obj_val.emplace_back("seed", json_lite::Value::integer(seed));
  return payload;
}

bool parse_card_eval_result(const json_lite::Value& root, CardEvalResult& out) {
  if (!root.is_object()) return false;
  out = CardEvalResult{};
  if (const auto* card = root.find("card")) {
    parse_card_draft(*card, out.card);
  }
  if (const auto* m = root.find("metrics")) {
    if (!m->is_object()) return false;
    out.metrics.damage_per_energy = double_or(*m, "damage_per_energy", 0.0);
    out.metrics.block_per_energy = double_or(*m, "block_per_energy", 0.0);
    out.metrics.value_per_energy = double_or(*m, "value_per_energy", 0.0);
    out.metrics.power_score = double_or(*m, "power_score", 0.0);
    out.metrics.win_rate_baseline = double_or(*m, "win_rate_baseline", 0.8125);
    out.metrics.win_rate_with_card = double_or(*m, "win_rate_with_card", 0.8125);
    out.metrics.win_rate_delta = double_or(*m, "win_rate_delta", 0.0);
    out.metrics.avg_turns_baseline = double_or(*m, "avg_turns_baseline", 11.94);
    out.metrics.avg_turns_with_card = double_or(*m, "avg_turns_with_card", 11.94);
    out.metrics.tempo_delta = double_or(*m, "tempo_delta", 0.0);
    out.metrics.avg_hp_lost_baseline = double_or(*m, "avg_hp_lost_baseline", 33.1);
    out.metrics.avg_hp_lost_with_card = double_or(*m, "avg_hp_lost_with_card", 33.1);
  }
  out.evaluator_mode = root.string_or("evaluator_mode", "analytical_fallback");
  out.rp_sim_available = root.bool_or("rp_sim_available", false);
  out.evaluator_label = root.string_or("evaluator_label");
  out.loadout = root.string_or("loadout", "p_a_start");
  out.encounter = root.string_or("encounter", "stage_3/michiko_izumi_tsuki.json");
  out.games = static_cast<int>(root.int_or("games", 16));
  out.seed = static_cast<int>(root.int_or("seed", 7));
  if (const auto* warnings = root.find("outlier_warnings")) {
    if (warnings->is_array()) {
      for (const auto& w : warnings->arr_val) {
        if (w.is_string()) out.outlier_warnings.push_back(w.str_val);
      }
    }
  }
  if (const auto* card_json = root.find("card_json")) {
    out.card_json_pretty = json_lite::dump(*card_json);
  } else {
    out.card_json_pretty = format_card_json_preview(out.card);
  }
  return true;
}

std::string format_card_json_preview(const CardDraft& draft) {
  std::vector<json_lite::Value> effects;
  if (draft.damage > 0) {
    const std::string dmg_target =
        (draft.target == "single_enemy" || draft.target == "all_enemies" || draft.target == "random_enemy")
            ? draft.target
            : std::string("single_enemy");
    effects.push_back(json_lite::Value::object({
        {"type", json_lite::Value::string("damage")},
        {"target", json_lite::Value::string(dmg_target)},
        {"amount", json_lite::Value::integer(draft.damage)},
    }));
  }
  if (draft.block > 0) {
    effects.push_back(json_lite::Value::object({
        {"type", json_lite::Value::string("block")},
        {"target", json_lite::Value::string("self")},
        {"amount", json_lite::Value::integer(draft.block)},
    }));
  }
  if (draft.draw > 0) {
    effects.push_back(json_lite::Value::object({
        {"type", json_lite::Value::string("draw")},
        {"amount", json_lite::Value::integer(draft.draw)},
    }));
  }
  if (draft.energy_gain > 0) {
    effects.push_back(json_lite::Value::object({
        {"type", json_lite::Value::string("energy")},
        {"amount", json_lite::Value::integer(draft.energy_gain)},
    }));
  }
  if (draft.allure != 0) {
    effects.push_back(json_lite::Value::object({
        {"type", json_lite::Value::string("allure")},
        {"amount", json_lite::Value::integer(draft.allure)},
    }));
  }
  if (draft.flip_stance) {
    effects.push_back(json_lite::Value::object({{"type", json_lite::Value::string("flip_stance")}}));
  }
  if (draft.exhaust) {
    effects.push_back(json_lite::Value::object({{"type", json_lite::Value::string("exhaust")}}));
  }
  std::vector<std::pair<std::string, json_lite::Value>> fields = {
      {"id", json_lite::Value::string(sanitized_id(draft.id))},
      {"name", json_lite::Value::string(draft.name)},
      {"cost", json_lite::Value::integer(draft.cost)},
      {"text", json_lite::Value::string(draft.text)},
      {"effects", json_lite::Value::array(std::move(effects))},
  };
  if (draft.retain) {
    fields.emplace_back("retain", json_lite::Value::boolean(true));
  }
  return json_lite::dump(json_lite::Value::object(std::move(fields)));
}

CardEvalResult evaluate_card_locally(const CardDraft& draft,
                                     const std::string& loadout,
                                     const std::string& encounter) {
  CardEvalResult out;
  out.card = draft;
  out.loadout = loadout;
  out.encounter = encounter;
  out.evaluator_mode = "analytical_fallback";
  out.rp_sim_available = false;
  out.evaluator_label = "Analytical preview (local heuristic; awaiting rp_sim)";
  out.card_json_pretty = format_card_json_preview(draft);

  const double eff_cost = std::max(0.5, static_cast<double>(draft.cost));
  const double aoe_mult = draft.target == "all_enemies" ? 1.35 : 1.0;
  const double power_score = round2(
      static_cast<double>(draft.damage) * aoe_mult +
      static_cast<double>(draft.block) * 0.95 +
      static_cast<double>(draft.draw) * 4.5 +
      static_cast<double>(draft.energy_gain) * 5.5 +
      static_cast<double>(std::abs(draft.allure)) * 1.2 +
      (draft.flip_stance ? 2.5 : 0.0) +
      (draft.retain ? 1.5 : 0.0) -
      (draft.exhaust ? 1.0 : 0.0));

  out.metrics.damage_per_energy = round2(static_cast<double>(draft.damage) / eff_cost);
  out.metrics.block_per_energy = round2(static_cast<double>(draft.block) / eff_cost);
  out.metrics.power_score = power_score;
  out.metrics.value_per_energy = round2(power_score / eff_cost);

  const double power_delta = out.metrics.value_per_energy - 6.0;
  out.metrics.win_rate_baseline = 0.8125;
  out.metrics.win_rate_delta = round4(std::clamp(power_delta * 0.025, -0.5, 0.1875));
  out.metrics.win_rate_with_card =
      round4(std::clamp(out.metrics.win_rate_baseline + out.metrics.win_rate_delta, 0.0, 1.0));
  out.metrics.avg_turns_baseline = 11.94;
  out.metrics.tempo_delta = round2(std::clamp(power_delta * 0.35, -5.0, 5.0));
  out.metrics.avg_turns_with_card =
      round2(std::max(1.0, out.metrics.avg_turns_baseline - out.metrics.tempo_delta));
  out.metrics.avg_hp_lost_baseline = 33.1;
  out.metrics.avg_hp_lost_with_card =
      std::round(std::max(0.0, out.metrics.avg_hp_lost_baseline - power_delta * 1.6) * 10.0) / 10.0;

  if (draft.damage == 0 && draft.block == 0 && draft.draw == 0 && draft.energy_gain == 0 &&
      draft.allure == 0 && !draft.flip_stance) {
    out.outlier_warnings.push_back(
        "Zero-effect card: adds no combat, draw, energy, allure, or stance output.");
  }
  if (draft.cost == 0 && (draft.damage >= 6 || draft.block >= 6)) {
    out.outlier_warnings.push_back("0-cost outlier: >=6 damage or block for 0 energy.");
  }
  if (draft.cost == 0 && draft.draw > 0 && draft.energy_gain > 0) {
    out.outlier_warnings.push_back(
        "Free-cycle outlier: 0-cost draw + energy gain risks infinite loops.");
  }
  if (out.metrics.damage_per_energy > 9.0) {
    out.outlier_warnings.push_back(
        "High damage efficiency (" + fmt2(out.metrics.damage_per_energy) + " dmg/E > 9.0 baseline ceiling).");
  }
  if (out.metrics.block_per_energy > 8.0) {
    out.outlier_warnings.push_back(
        "High block efficiency (" + fmt2(out.metrics.block_per_energy) + " blk/E > 8.0 baseline ceiling).");
  }
  if (draft.cost > 0 &&
      static_cast<double>(draft.damage + draft.block) / static_cast<double>(draft.cost) < 3.5 &&
      draft.draw == 0 && draft.energy_gain == 0 && !draft.flip_stance && draft.allure == 0 &&
      out.outlier_warnings.empty()) {
    out.outlier_warnings.push_back(
        "Under-tuned output: <3.5 damage+block per energy with no utility tags.");
  }
  if (out.metrics.win_rate_delta >= 0.15) {
    out.outlier_warnings.push_back(
        "Large win-rate spike (+" + fmt1(out.metrics.win_rate_delta * 100.0) + " pp vs baseline).");
  } else if (out.metrics.win_rate_delta <= -0.15) {
    out.outlier_warnings.push_back(
        "Large win-rate drop (" + fmt1(out.metrics.win_rate_delta * 100.0) + " pp vs baseline).");
  }
  if (out.metrics.tempo_delta <= -1.5) {
    out.outlier_warnings.push_back(
        "Slows fight tempo (" + fmt2(out.metrics.tempo_delta) + " turns vs baseline).");
  }
  return out;
}

}  // namespace rp::dashboard::economy
