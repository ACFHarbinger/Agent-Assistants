#include "bot_arena_model.hpp"

#include <cctype>
#include <iomanip>
#include <sstream>

namespace rp::dashboard::bot_arena {
namespace {

void parse_side(const json_lite::Value& root, SideResult& out) {
  out = SideResult{};
  out.engine = root.string_or("engine");
  out.outcome = root.string_or("outcome");
  out.policy = root.string_or("policy");
  out.note = root.string_or("note");
  if (root.find("turns") && root.find("turns")->is_number()) {
    out.turns = static_cast<int>(root.int_or("turns"));
    out.has_turns = true;
  }
  if (root.find("player_hp") && root.find("player_hp")->is_number()) {
    out.player_hp = static_cast<int>(root.int_or("player_hp"));
    out.has_hp = true;
  }
}

double number_or(const json_lite::Value& root, const char* key, double fallback = 0.0) {
  const auto* value = root.find(key);
  if (!value || !value->is_number()) return fallback;
  return value->type == json_lite::Value::Type::Int
             ? static_cast<double>(value->int_val)
             : value->double_val;
}

void parse_summary(const json_lite::Value& root, WinRateSummary& out) {
  out = WinRateSummary{};
  if (!root.is_object()) return;
  out.wins = static_cast<int>(root.int_or("wins"));
  out.losses = static_cast<int>(root.int_or("losses"));
  out.timeouts = static_cast<int>(root.int_or("timeouts"));
  out.total = static_cast<int>(root.int_or("total"));
  out.rate = number_or(root, "rate");
  out.ci_low = number_or(root, "low");
  out.ci_high = number_or(root, "high");
  out.confidence = number_or(root, "confidence", 0.95);
  out.valid = root.find("total") != nullptr && out.total > 0;
}

}  // namespace

bool parse_catalog(const json_lite::Value& root, Catalog& out) {
  if (!root.is_object()) return false;
  out = Catalog{};
  out.notice = root.string_or("notice");
  out.engine_status = root.string_or("engine_status");
  out.players_dir = root.string_or("players_dir");
  out.stub_path = root.string_or("stub_path");
  out.authors_player = root.bool_or("authors_player");
  out.rp_sim_available = root.bool_or("rp_sim_available");
  if (const auto* players = root.find("players"); players && players->is_array()) {
    for (const auto& row : players->arr_val) {
      out.players.push_back({row.string_or("name"), row.string_or("path")});
    }
  }
  if (const auto* bots = root.find("bots"); bots && bots->is_array()) {
    for (const auto& row : bots->arr_val) {
      if (row.is_string()) out.bots.push_back(row.str_val);
    }
  }
  if (const auto* encounters = root.find("encounters"); encounters && encounters->is_array()) {
    for (const auto& row : encounters->arr_val) {
      if (row.is_string()) out.encounters.push_back(row.str_val);
    }
  }
  return true;
}

bool parse_match(const json_lite::Value& root, MatchResult& out) {
  if (!root.is_object()) return false;
  out = MatchResult{};
  out.notice = root.string_or("notice");
  out.player_path = root.string_or("player_path");
  out.engine = root.string_or("engine");
  out.encounter = root.string_or("encounter");
  out.seed = static_cast<int>(root.int_or("seed"));
  out.games = root.find("games") ? static_cast<int>(root.int_or("games")) : 1;
  out.authors_player = root.bool_or("authors_player");
  if (const auto* seeds = root.find("seeds"); seeds && seeds->is_array()) {
    for (const auto& item : seeds->arr_val) {
      if (item.is_number()) out.seeds.push_back(static_cast<int>(item.int_val));
    }
  } else if (root.find("seed")) {
    out.seeds.push_back(out.seed);
  }
  if (const auto* player = root.find("player"); player && player->is_object()) {
    parse_side(*player, out.player);
  }
  if (const auto* bot = root.find("bot"); bot && bot->is_object()) {
    parse_side(*bot, out.bot);
  }
  if (const auto* summary = root.find("player_summary"); summary && summary->is_object()) {
    parse_summary(*summary, out.player_summary);
  }
  if (const auto* summary = root.find("bot_summary"); summary && summary->is_object()) {
    parse_summary(*summary, out.bot_summary);
  }
  if (const auto* rows = root.find("matches"); rows && rows->is_array()) {
    for (const auto& row : rows->arr_val) {
      if (!row.is_object()) continue;
      SeedMatchRow item;
      item.seed = static_cast<int>(row.int_or("seed"));
      if (const auto* p = row.find("player"); p && p->is_object()) {
        item.player_outcome = p->string_or("outcome");
        if (const auto* t = p->find("turns"); t && t->is_number()) {
          item.player_turns = static_cast<int>(p->int_or("turns"));
          item.has_player_turns = true;
        }
      }
      if (const auto* b = row.find("bot"); b && b->is_object()) {
        item.bot_outcome = b->string_or("outcome");
      }
      out.matches.push_back(item);
    }
  }
  return true;
}

std::string format_side(const SideResult& side, const std::string& label) {
  std::ostringstream out;
  out << label << ": " << (side.outcome.empty() ? "no result" : side.outcome);
  if (!side.policy.empty()) out << " (" << side.policy << ")";
  if (side.has_turns) out << ", turns " << side.turns;
  if (side.has_hp) out << ", HP " << side.player_hp;
  if (!side.engine.empty()) out << " [" << side.engine << "]";
  if (!side.note.empty()) out << " — " << side.note;
  return out.str();
}

std::string format_win_rate(const WinRateSummary& summary, const std::string& label) {
  if (!summary.valid || summary.total <= 0) {
    return label + ": no games";
  }
  const int pct_conf = static_cast<int>(summary.confidence * 100.0 + 0.5);
  std::ostringstream out;
  out << std::fixed << std::setprecision(1);
  out << label << ": " << summary.wins << "/" << summary.total << " wins ("
      << (summary.rate * 100.0) << "%, " << pct_conf << "% CI "
      << (summary.ci_low * 100.0) << "%\xe2\x80\x93" << (summary.ci_high * 100.0) << "%)";
  return out.str();
}

std::string format_replay_seeds(const std::vector<int>& seeds) {
  std::ostringstream out;
  for (size_t i = 0; i < seeds.size(); ++i) {
    if (i > 0) out << ", ";
    out << seeds[i];
  }
  return out.str();
}

bool parse_seed_list(const std::string& text, std::vector<int>& out) {
  out.clear();
  std::string token;
  auto flush = [&]() -> bool {
    size_t start = 0;
    while (start < token.size() && std::isspace(static_cast<unsigned char>(token[start]))) ++start;
    size_t end = token.size();
    while (end > start && std::isspace(static_cast<unsigned char>(token[end - 1]))) --end;
    if (start == end) {
      token.clear();
      return true;
    }
    int value = 0;
    for (size_t i = start; i < end; ++i) {
      const unsigned char ch = static_cast<unsigned char>(token[i]);
      if (!std::isdigit(ch)) return false;
      if (value > 100000000) return false;
      value = value * 10 + static_cast<int>(ch - '0');
    }
    out.push_back(value);
    token.clear();
    return true;
  };
  for (char ch : text) {
    if (ch == ',' || std::isspace(static_cast<unsigned char>(ch))) {
      if (!flush()) return false;
    } else {
      token.push_back(ch);
    }
  }
  if (!flush()) return false;
  return !out.empty() && out.size() <= 200;
}

json_lite::Value build_match_payload(const std::string& player, const std::string& bot,
                                     const std::string& encounter, int seed, int games,
                                     const std::vector<int>& seeds) {
  std::vector<std::pair<std::string, json_lite::Value>> fields = {
      {"player", json_lite::Value::string(player)},
      {"bot", json_lite::Value::string(bot)},
      {"encounter", json_lite::Value::string(encounter)},
      {"seed", json_lite::Value::integer(seed)},
      {"games", json_lite::Value::integer(games)},
  };
  if (!seeds.empty()) {
    std::vector<json_lite::Value> arr;
    arr.reserve(seeds.size());
    for (int s : seeds) arr.push_back(json_lite::Value::integer(s));
    fields.push_back({"seeds", json_lite::Value::array(std::move(arr))});
  }
  return json_lite::Value::object(std::move(fields));
}

}  // namespace rp::dashboard::bot_arena
