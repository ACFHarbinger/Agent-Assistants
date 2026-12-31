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
  expect(catalog.players.size() == 1, "one player file");
  expect(catalog.players[0].name == "fixture_player.py", "player name");
  expect(catalog.bots.size() == 2, "two bots");

  const std::string match_json = R"({
    "notice": "Cross codes the player.",
    "authors_player": false,
    "player_path": "/tmp/players/fixture_player.py",
    "engine": "rules_core",
    "encounter": "sample_encounter.json",
    "seed": 1,
    "player": {"engine": "rules_core", "outcome": "win", "turns": 6, "player_hp": 22},
    "bot": {"engine": "rp_sim", "policy": "greedy", "outcome": "win", "turns": 5, "player_hp": 28}
  })";
  expect(rp::dashboard::json_lite::parse(match_json, root), "parse match");
  MatchResult match;
  expect(parse_match(root, match), "match shape");
  expect(match.player.outcome == "win", "player outcome");
  expect(match.bot.policy == "greedy", "bot policy");
  expect(format_side(match.player, "Your player").find("win") != std::string::npos, "format player");
  const auto payload = build_match_payload("/tmp/p.py", "greedy", "sample_encounter.json", 1);
  expect(payload.string_or("player") == "/tmp/p.py", "payload player");
  if (g_failures == 0) std::cout << "bot_arena_core_test OK\n";
  return g_failures == 0 ? 0 : 1;
}
