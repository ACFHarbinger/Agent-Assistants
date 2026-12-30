#include "bot_arena_model.hpp"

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

}  // namespace

bool parse_catalog(const json_lite::Value& root, Catalog& out) {
  if (!root.is_object()) return false;
  out = Catalog{};
  out.notice = root.string_or("notice");
  out.engine_status = root.string_or("engine_status");
  out.players_dir = root.string_or("players_dir");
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
  out.authors_player = root.bool_or("authors_player");
  if (const auto* player = root.find("player"); player && player->is_object()) {
    parse_side(*player, out.player);
  }
  if (const auto* bot = root.find("bot"); bot && bot->is_object()) {
    parse_side(*bot, out.bot);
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

json_lite::Value build_match_payload(const std::string& player, const std::string& bot,
                                     const std::string& encounter, int seed) {
  return json_lite::Value::object({
      {"player", json_lite::Value::string(player)},
      {"bot", json_lite::Value::string(bot)},
      {"encounter", json_lite::Value::string(encounter)},
      {"seed", json_lite::Value::integer(seed)},
  });
}

}  // namespace rp::dashboard::bot_arena
