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

struct WinRateSummary {
  int wins = 0;
  int losses = 0;
  int timeouts = 0;
  int total = 0;
  double rate = 0.0;
  double ci_low = 0.0;
  double ci_high = 0.0;
  double confidence = 0.95;
  bool valid = false;
};

struct SeedMatchRow {
  int seed = 0;
  std::string player_outcome;
  std::string bot_outcome;
  int player_turns = 0;
  bool has_player_turns = false;
};

struct Catalog {
  std::string notice;
  std::string engine_status;
  std::string players_dir;
  std::string stub_path;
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
  int games = 1;
  std::vector<int> seeds;
  bool authors_player = false;
  SideResult player;
  SideResult bot;
  WinRateSummary player_summary;
  WinRateSummary bot_summary;
  std::vector<SeedMatchRow> matches;
};

bool parse_catalog(const json_lite::Value& root, Catalog& out);
bool parse_match(const json_lite::Value& root, MatchResult& out);
std::string format_side(const SideResult& side, const std::string& label);
std::string format_win_rate(const WinRateSummary& summary, const std::string& label);
std::string format_replay_seeds(const std::vector<int>& seeds);
bool parse_seed_list(const std::string& text, std::vector<int>& out);
json_lite::Value build_match_payload(const std::string& player, const std::string& bot,
                                     const std::string& encounter, int seed, int games = 1,
                                     const std::vector<int>& seeds = {});

}  // namespace rp::dashboard::bot_arena
