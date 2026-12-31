#include "screens/bot_arena/bot_arena_model.hpp"

#include <iostream>
#include <string>

using namespace rp::dashboard::bot_arena;
using rp::dashboard::json_lite::Value;

namespace {

int g_failures = 0;

void expect(bool cond, const char* msg) {
  if (!cond) {
    std::cerr << "FAIL: " << msg << "\n";
    ++g_failures;
  }
}

}  // namespace

int main() {
  const std::string catalog_json = R"({
    "notice": "Cross codes the player.",
    "authors_player": false,
    "engine_status": "rules core host ready",
    "players_dir": "/tmp/players",
    "stub_path": "control/src/dashboard/bot_arena_stub.py.example",
    "rp_sim_available": true,
    "players": [{"name": "fixture_player.py", "path": "/tmp/players/fixture_player.py"}],
    "bots": ["greedy", "mcts"],
    "encounters": ["sample_encounter.json"]
  })";
  Value root;
  expect(rp::dashboard::json_lite::parse(catalog_json, root), "parse catalog");
  Catalog catalog;
  expect(parse_catalog(root, catalog), "catalog shape");
  expect(!catalog.authors_player, "does not author the player");
  expect(catalog.stub_path == "control/src/dashboard/bot_arena_stub.py.example", "stub path");
  expect(catalog.players.size() == 1, "one player file");
  expect(catalog.players[0].name == "fixture_player.py", "player name");
  expect(catalog.bots.size() == 2, "two bots");

  const std::string match_json = R"({
    "notice": "Cross codes the player.",
    "authors_player": false,
    "player_path": "/tmp/players/fixture_player.py",
    "engine": "rules_core",
    "encounter": "sample_encounter.json",
    "seed": 3,
    "games": 2,
    "seeds": [3, 9],
    "player": {"engine": "rules_core", "outcome": "win", "turns": 6, "player_hp": 22},
    "bot": {"engine": "rp_sim", "policy": "greedy", "outcome": "win", "turns": 5, "player_hp": 28},
    "player_summary": {"wins": 1, "losses": 1, "timeouts": 0, "total": 2, "rate": 0.5, "low": 0.0945, "high": 0.9055, "confidence": 0.95},
    "bot_summary": {"wins": 2, "losses": 0, "timeouts": 0, "total": 2, "rate": 1.0, "low": 0.3424, "high": 1.0, "confidence": 0.95},
    "matches": [
      {"seed": 3, "player": {"outcome": "win", "turns": 6}, "bot": {"outcome": "win"}},
      {"seed": 9, "player": {"outcome": "loss", "turns": 8}, "bot": {"outcome": "win"}}
    ]
  })";
  expect(rp::dashboard::json_lite::parse(match_json, root), "parse match");
  MatchResult match;
  expect(parse_match(root, match), "match shape");
  expect(match.player.outcome == "win", "player outcome");
  expect(match.bot.policy == "greedy", "bot policy");
  expect(match.games == 2 && match.seeds.size() == 2 && match.seeds[1] == 9, "replay seeds");
  expect(match.matches.size() == 2 && match.matches[1].player_outcome == "loss", "per-seed rows");
  expect(match.player_summary.valid && match.player_summary.wins == 1 && match.player_summary.total == 2,
         "player summary");
  expect(format_win_rate(match.player_summary, "Your player").find("95% CI") != std::string::npos,
         "format win rate CI");
  expect(format_replay_seeds(match.seeds) == "3, 9", "format replay seeds");
  std::vector<int> parsed_seeds;
  expect(parse_seed_list("1, 7 42", parsed_seeds) && parsed_seeds.size() == 3 && parsed_seeds[2] == 42,
         "parse seed list valid");
  expect(!parse_seed_list("1, bad", parsed_seeds), "parse seed list rejects alpha");
  expect(!parse_seed_list("  ", parsed_seeds), "parse seed list rejects empty");
  expect(format_side(match.player, "Your player").find("win") != std::string::npos, "format player");
  const auto payload = build_match_payload("/tmp/p.py", "greedy", "sample_encounter.json", 1, 2, {3, 9});
  expect(payload.string_or("player") == "/tmp/p.py", "payload player");
  expect(payload.int_or("games") == 2, "payload games");
  const auto* seeds_arr = payload.find("seeds");
  expect(seeds_arr && seeds_arr->is_array() && seeds_arr->arr_val.size() == 2, "payload seeds");
  if (g_failures == 0) std::cout << "bot_arena_core_test OK\n";
  return g_failures == 0 ? 0 : 1;
}
