#pragma once

// Qt-free core for the native Economy & Hand-Built Card Designer screen (#230, #643):
// - GET /economy ledger parsing, money formatting, and POST /economy/entries payload.
// - GET /economy/cards catalog parsing, POST /economy/cards/evaluate & /drafts payloads,
//   and deterministic local balance metrics + outlier warnings (never agent-authored cards).

#include <cstdint>
#include <string>
#include <vector>

#include "core/json/json_lite.hpp"

namespace rp::dashboard::economy {

struct SkuRow {
  std::string sku;
  int64_t gross_cents = 0;
  int64_t cost_cents = 0;
  int64_t units = 0;
};

struct Entry {
  std::string id;
  std::string sku;
  std::string kind;
  std::string date;
  int64_t units = 0;
  int64_t price_cents = 0;
  std::string note;
};

struct Ledger {
  std::string disclaimer;
  int64_t gross_cents = 0;
  int64_t cost_cents = 0;
  int64_t net_cents = 0;
  std::vector<SkuRow> by_sku;
  std::vector<Entry> entries;
};

struct CardDraft {
  std::string id = "custom_card";
  std::string name = "Blank Card";
  int cost = 1;
  int damage = 6;
  int block = 0;
  int draw = 0;
  int energy_gain = 0;
  int allure = 0;
  bool flip_stance = false;
  bool retain = false;
  bool exhaust = false;
  std::string target = "single_enemy";
  std::string tempo_tag = "standard";
  std::string text = "Deal 6 damage.";
  std::string source = "blank";
};

struct CardBalanceMetrics {
  double damage_per_energy = 0.0;
  double block_per_energy = 0.0;
  double value_per_energy = 0.0;
  double power_score = 0.0;
  double win_rate_baseline = 0.8125;
  double win_rate_with_card = 0.8125;
  double win_rate_delta = 0.0;
  double avg_turns_baseline = 11.94;
  double avg_turns_with_card = 11.94;
  double tempo_delta = 0.0;
  double avg_hp_lost_baseline = 33.1;
  double avg_hp_lost_with_card = 33.1;
};

struct CardEvalResult {
  CardDraft card{};
  CardBalanceMetrics metrics{};
  std::string evaluator_mode = "analytical_fallback";
  bool rp_sim_available = false;
  std::string evaluator_label = "Analytical preview (local)";
  std::vector<std::string> outlier_warnings;
  std::string card_json_pretty;
  std::string loadout = "p_a_start";
  std::string encounter = "stage_3/michiko_izumi_tsuki.json";
  int games = 16;
  int seed = 7;
};

struct CardCatalog {
  std::string notice;
  bool rp_sim_available = false;
  std::string rp_sim_status;
  std::vector<std::string> loadouts;
  std::vector<std::string> encounters;
  std::vector<CardDraft> templates;
};

bool parse_ledger(const json_lite::Value& root, Ledger& out);

// "$12.34"; negative amounts keep the sign ("-$1.00").
std::string money(int64_t cents);

// POST /economy/entries payload. `dollars` is a decimal string like "12.50";
// price_cents = round(dollars * 100). Invalid dollars -> 0 cents.
json_lite::Value build_entry_payload(const std::string& sku,
                                     const std::string& kind,
                                     const std::string& date,
                                     int64_t units,
                                     const std::string& dollars,
                                     const std::string& note);

int64_t dollars_to_cents(const std::string& dollars);

bool parse_card_draft(const json_lite::Value& obj, CardDraft& out);
bool parse_card_catalog(const json_lite::Value& root, CardCatalog& out);
json_lite::Value build_card_draft_payload(const CardDraft& draft);
json_lite::Value build_card_eval_payload(const CardDraft& draft,
                                         const std::string& loadout,
                                         const std::string& encounter,
                                         int games = 16,
                                         int seed = 7);
bool parse_card_eval_result(const json_lite::Value& root, CardEvalResult& out);
CardEvalResult evaluate_card_locally(const CardDraft& draft,
                                     const std::string& loadout = "p_a_start",
                                     const std::string& encounter = "stage_3/michiko_izumi_tsuki.json");
std::string format_card_json_preview(const CardDraft& draft);

}  // namespace rp::dashboard::economy
