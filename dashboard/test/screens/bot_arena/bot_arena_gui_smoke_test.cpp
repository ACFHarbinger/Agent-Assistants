#include <QApplication>
#include <QDir>
#include <QSize>
#include <iostream>

#include "core/theme.hpp"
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
  catalog.stub_path = "control/src/dashboard/bot_arena_stub.py.example";
  catalog.players = {{"fixture_player.py", "/tmp/fixture_player.py"}};
  catalog.bots = {"greedy"};
  catalog.encounters = {"sample_encounter.json"};
  widget.apply_catalog(catalog);

  rp::dashboard::bot_arena::MatchResult match;
  match.games = 5;
  match.seeds = {10, 11, 12, 13, 14};
  match.player.outcome = "win";
  match.player.engine = "rules_core";
  match.player.turns = 4;
  match.player.has_turns = true;
  match.player.player_hp = 30;
  match.player.has_hp = true;
  match.bot.outcome = "win";
  match.bot.policy = "greedy";
  match.bot.engine = "rp_sim";
  match.player_summary = {3, 2, 0, 5, 0.6, 0.2307, 0.8824, 0.95, true};
  match.bot_summary = {4, 1, 0, 5, 0.8, 0.3755, 0.9638, 0.95, true};
  widget.apply_match(match);
  check(widget.result_text().contains("Your player"), "shows player result");
  check(widget.result_text().contains("rp_sim bot"), "shows bot result");
  check(widget.summary_text().contains("95% CI"), "shows win-rate confidence interval");
  check(widget.replay_seeds_text() == "10, 11, 12, 13, 14", "shows replayable seeds");
  check(widget.stub_hint_text().contains("bot_arena_stub.py.example"), "shows copyable stub path");
  check(widget.catalog().authors_player == false, "tool does not author the player");

  const QString shot_dir = qEnvironmentVariable("BOT_ARENA_SCREENSHOT_DIR");
  if (!shot_dir.isEmpty()) {
    QDir().mkpath(shot_dir);
    for (const char* theme_id : {"velvet", "parchment"}) {
      rp::dashboard::ThemeOptions opts;
      opts.theme_id = theme_id;
      app.setStyleSheet(QString::fromStdString(rp::dashboard::stylesheet_for_theme(opts)));
      for (const QSize sz : {QSize(1280, 800), QSize(1920, 1080)}) {
        widget.resize(sz);
        widget.show();
        app.processEvents();
        const QString out = QString("%1/bot_arena_%2_%3x%4.png")
                                .arg(shot_dir, QString::fromLatin1(theme_id))
                                .arg(sz.width())
                                .arg(sz.height());
        check(widget.grab().save(out), "save screenshot");
      }
    }
  }

  if (failures == 0) std::cout << "bot_arena_gui_smoke_test OK\n";
  return failures == 0 ? 0 : 1;
}
