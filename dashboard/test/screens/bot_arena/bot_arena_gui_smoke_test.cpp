#include <QApplication>
#include <iostream>

#include "screens/bot_arena/bot_arena_screen.hpp"
#include "screens/bot_arena/register.hpp"
#include "support/isolated_settings.hpp"

int main(int argc, char* argv[]) {
  rp::dashboard::test::IsolatedSettings isolated_settings;
  qputenv("QT_QPA_PLATFORM", "offscreen");
  QApplication app(argc, argv);

  auto screen = rp::dashboard::bot_arena::create_bot_arena_screen();
  int failures = 0;
  auto check = [&](bool cond, const char* msg) {
    if (!cond) {
      std::cerr << "GUI SMOKE FAIL: " << msg << "\n";
      ++failures;
    }
  };
  check(screen->descriptor().id == "bot_arena", "descriptor id");
  check(screen->widget() != nullptr, "widget exists");

  rp::dashboard::bot_arena::BotArenaWidget widget;
  rp::dashboard::bot_arena::Catalog catalog;
  catalog.notice = "Cross codes the player. This screen never writes one.";
  catalog.engine_status = "fixture";
  catalog.authors_player = false;
  catalog.players = {{"fixture_player.py", "/tmp/fixture_player.py"}};
  catalog.bots = {"greedy"};
  catalog.encounters = {"sample_encounter.json"};
  widget.apply_catalog(catalog);

  rp::dashboard::bot_arena::MatchResult match;
  match.player.outcome = "win";
  match.player.engine = "rules_core";
  match.player.turns = 4;
  match.player.has_turns = true;
  match.player.player_hp = 30;
  match.player.has_hp = true;
  match.bot.outcome = "win";
  match.bot.policy = "greedy";
  match.bot.engine = "rp_sim";
  widget.apply_match(match);
  check(widget.result_text().contains("Your player"), "shows player result");
  check(widget.result_text().contains("rp_sim bot"), "shows bot result");
  check(widget.catalog().authors_player == false, "tool does not author the player");

  if (failures == 0) std::cout << "bot_arena_gui_smoke_test OK\n";
  return failures == 0 ? 0 : 1;
}
