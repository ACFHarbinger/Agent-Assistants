#pragma once

// Qt-free core for the HITL bot arena (#651): catalog and match-result parsing.
// The screen never writes a player file.

#include <string>
#include <vector>

#include "core/json/json_lite.hpp"

namespace rp::dashboard::bot_arena {

struct PlayerFile {
  std::string name;
  std::string path;
};

struct SideResult {
  std::string engine;
  std::string outcome;
  std::string policy;
  std::string note;
  int turns = 0;
  int player_hp = 0;
  bool has_turns = false;
  bool has_hp = false;
};

struct Catalog {
  std::string notice;
  std::string engine_status;
  std::string players_dir;
  bool authors_player = false;
  bool rp_sim_available = false;
  std::vector<PlayerFile> players;
  std::vector<std::string> bots;
  std::vector<std::string> encounters;
};

struct MatchResult {
  std::string notice;
  std::string player_path;
  std::string engine;
  std::string encounter;
  int seed = 0;
  bool authors_player = false;
  SideResult player;
  SideResult bot;
};

bool parse_catalog(const json_lite::Value& root, Catalog& out);
bool parse_match(const json_lite::Value& root, MatchResult& out);
std::string format_side(const SideResult& side, const std::string& label);
json_lite::Value build_match_payload(const std::string& player, const std::string& bot,
                                     const std::string& encounter, int seed);

}  // namespace rp::dashboard::bot_arena
