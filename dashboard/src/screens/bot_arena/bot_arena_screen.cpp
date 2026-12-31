#include "bot_arena_screen.hpp"

#include <QFormLayout>
#include <QHBoxLayout>
#include <QJsonDocument>
#include <QJsonObject>
#include <QVBoxLayout>

#include "core/json/json_lite.hpp"
#include "ui/theme/theme_colors.hpp"
#include "ui/theme/theme_metrics.hpp"

#if defined(RP_DASHBOARD_HAS_API_CLIENT) && RP_DASHBOARD_HAS_API_CLIENT
#include "net/api_client.hpp"
#endif

namespace rp::dashboard::bot_arena {

BotArenaWidget::BotArenaWidget(QWidget* parent) : QWidget(parent) {
  setObjectName("botArenaWidget");
  build_ui();
  Catalog fallback;
  fallback.notice =
      "Cross codes the player. This screen loads his file, runs a match, and shows the result. "
      "It never writes or fills in a player.";
  fallback.engine_status = "Connect to the control server to list player files and run a match.";
  fallback.bots = {"greedy", "mcts", "random"};
  fallback.encounters = {"sample_encounter.json"};
  apply_catalog(fallback);
}

void BotArenaWidget::build_ui() {
  auto* layout = new QVBoxLayout(this);
  ui::theme_gaps(this, layout, "space_sm", {"space_md"});
  status_strip_ = new rp::dashboard::common::ScreenStatusStrip(this);
  layout->addWidget(status_strip_);
  notice_ = new QLabel(this);
  notice_->setWordWrap(true);
  notice_->setObjectName("botArenaNotice");
  layout->addWidget(notice_);
  engine_ = new QLabel(this);
  engine_->setWordWrap(true);
  ui::set_caption(engine_, "muted");
  layout->addWidget(engine_);
  stub_hint_ = new QLabel(this);
  stub_hint_->setWordWrap(true);
  stub_hint_->setTextInteractionFlags(Qt::TextSelectableByMouse);
  stub_hint_->setObjectName("botArenaStubHint");
  ui::set_caption(stub_hint_, "muted");
  stub_hint_->hide();
  layout->addWidget(stub_hint_);

  auto* form = new QFormLayout();
  player_box_ = new QComboBox(this);
  player_box_->setObjectName("botArenaPlayerCombo");
  player_path_ = new QLineEdit(this);
  player_path_->setObjectName("botArenaPlayerPath");
  player_path_->setPlaceholderText("Path to the .py player file Cross wrote");
  bot_box_ = new QComboBox(this);
  encounter_box_ = new QComboBox(this);
  seed_box_ = new QSpinBox(this);
  seed_box_->setRange(0, 1000000000);
  seed_box_->setValue(1);
  games_box_ = new QSpinBox(this);
  games_box_->setObjectName("botArenaGames");
  games_box_->setRange(1, 200);
  games_box_->setValue(1);
  seeds_edit_ = new QLineEdit(this);
  seeds_edit_->setObjectName("botArenaSeeds");
  seeds_edit_->setPlaceholderText("Optional: e.g. 1, 7, 42 (overrides start seed + games)");
  form->addRow("Player file", player_box_);
  form->addRow("Or path", player_path_);
  form->addRow("rp_sim bot", bot_box_);
  form->addRow("Encounter", encounter_box_);
  form->addRow("Start seed", seed_box_);
  form->addRow("Games", games_box_);
  form->addRow("Replay seeds", seeds_edit_);
  layout->addLayout(form);

  run_button_ = new QPushButton("Run match", this);
  run_button_->setObjectName("botArenaRun");
  layout->addWidget(run_button_);
  result_ = new QLabel("No match yet.", this);
  result_->setObjectName("botArenaResult");
  result_->setWordWrap(true);
  layout->addWidget(result_);
  summary_ = new QLabel(this);
  summary_->setObjectName("botArenaSummary");
  summary_->setWordWrap(true);
  summary_->hide();
  layout->addWidget(summary_);
  auto* replay_row = new QHBoxLayout();
  replay_seeds_ = new QLineEdit(this);
  replay_seeds_->setObjectName("botArenaReplaySeeds");
  replay_seeds_->setReadOnly(true);
  replay_seeds_->setPlaceholderText("Last run seeds appear here for replay");
  replay_button_ = new QPushButton("Replay these seeds", this);
  replay_button_->setObjectName("botArenaReplayBtn");
  replay_button_->setEnabled(false);
  replay_row->addWidget(replay_seeds_, 1);
  replay_row->addWidget(replay_button_);
  layout->addLayout(replay_row);
  error_ = new QLabel(this);
  error_->setWordWrap(true);
  layout->addWidget(error_);
  layout->addStretch(1);

  connect(player_box_, &QComboBox::currentIndexChanged, this, [this](int index) {
    if (index >= 0) player_path_->setText(player_box_->itemData(index).toString());
  });
  connect(run_button_, &QPushButton::clicked, this, [this] { run_match(); });
  connect(replay_button_, &QPushButton::clicked, this, [this] {
    seeds_edit_->setText(replay_seeds_->text());
    run_match();
  });
}

void BotArenaWidget::set_api(ApiClient* api) { api_ = api; }

void BotArenaWidget::fill_combos() {
  player_box_->clear();
  for (const auto& player : catalog_.players) {
    player_box_->addItem(QString::fromStdString(player.name), QString::fromStdString(player.path));
  }
  bot_box_->clear();
  for (const auto& bot : catalog_.bots) bot_box_->addItem(QString::fromStdString(bot));
  encounter_box_->clear();
  for (const auto& encounter : catalog_.encounters) {
    encounter_box_->addItem(QString::fromStdString(encounter));
  }
}

void BotArenaWidget::apply_catalog(const Catalog& catalog) {
  catalog_ = catalog;
  notice_->setText(QString::fromStdString(catalog.notice));
  engine_->setText(QString::fromStdString(catalog.engine_status));
  if (!catalog.stub_path.empty()) {
    stub_hint_->setText(QStringLiteral("Example stub to copy and edit: %1")
                            .arg(QString::fromStdString(catalog.stub_path)));
    stub_hint_->show();
  } else {
    stub_hint_->clear();
    stub_hint_->hide();
  }
  fill_combos();
}

void BotArenaWidget::apply_match(const MatchResult& result) {
  match_ = result;
  const QString text = QString::fromStdString(format_side(result.player, "Your player")) + "\n" +
                       QString::fromStdString(format_side(result.bot, "rp_sim bot"));
  result_->setText(text);
  if (result.player_summary.valid || result.bot_summary.valid) {
    summary_->setText(
        QString::fromStdString(format_win_rate(result.player_summary, "Your player")) + "\n" +
        QString::fromStdString(format_win_rate(result.bot_summary, "rp_sim bot")));
    summary_->show();
  } else {
    summary_->clear();
    summary_->hide();
  }
  const QString replay = QString::fromStdString(format_replay_seeds(result.seeds));
  replay_seeds_->setText(replay);
  replay_button_->setEnabled(!replay.isEmpty());
}

QString BotArenaWidget::result_text() const { return result_->text(); }

QString BotArenaWidget::summary_text() const { return summary_->text(); }

QString BotArenaWidget::replay_seeds_text() const { return replay_seeds_->text(); }

QString BotArenaWidget::stub_hint_text() const { return stub_hint_->text(); }

void BotArenaWidget::reload() {
#if defined(RP_DASHBOARD_HAS_API_CLIENT) && RP_DASHBOARD_HAS_API_CLIENT
  if (!api_) return;
  status_strip_->set_loading(QStringLiteral("Loading bot arena…"));
  api_->get_json("/bot-arena", this, [this](const ApiResponse& resp) {
    if (!resp.ok) {
      status_strip_->set_error(resp.error.isEmpty() ? QStringLiteral("Cannot reach the control server")
                                                    : resp.error);
      error_->setText("catalog failed: " + resp.error);
      return;
    }
    rp::dashboard::json_lite::Value root;
    if (!rp::dashboard::json_lite::parse(resp.json.toJson(QJsonDocument::Compact).toStdString(), root)) {
      error_->setText("bot arena: invalid JSON");
      return;
    }
    Catalog catalog;
    if (!parse_catalog(root, catalog)) {
      error_->setText("bot arena: unexpected catalog");
      return;
    }
    error_->clear();
    status_strip_->settle();
    apply_catalog(catalog);
  });
#endif
}

void BotArenaWidget::run_match() {
  const std::string player = player_path_->text().trimmed().toStdString();
  if (player.empty()) {
    error_->setText("Select or enter the player file Cross wrote.");
    return;
  }
#if defined(RP_DASHBOARD_HAS_API_CLIENT) && RP_DASHBOARD_HAS_API_CLIENT
  if (!api_) {
    error_->setText("Connect to the control server to run a match.");
    return;
  }
  std::vector<int> explicit_seeds;
  const std::string seeds_raw = seeds_edit_->text().trimmed().toStdString();
  if (!seeds_raw.empty() && !parse_seed_list(seeds_raw, explicit_seeds)) {
    error_->setText("Replay seeds must be 1 to 200 non-negative integers separated by commas or spaces.");
    return;
  }
  const auto payload = build_match_payload(player, bot_box_->currentText().toStdString(),
                                           encounter_box_->currentText().toStdString(),
                                           seed_box_->value(), games_box_->value(), explicit_seeds);
  const QJsonObject obj =
      QJsonDocument::fromJson(QString::fromStdString(rp::dashboard::json_lite::dump(payload)).toUtf8())
          .object();
  status_strip_->set_loading(QStringLiteral("Running match…"));
  api_->post_json("/bot-arena/match", obj, this, [this](const ApiResponse& resp) {
    if (!resp.ok) {
      status_strip_->set_error(resp.error);
      error_->setText("match failed: " + resp.error);
      return;
    }
    rp::dashboard::json_lite::Value root;
    if (!rp::dashboard::json_lite::parse(resp.json.toJson(QJsonDocument::Compact).toStdString(), root)) {
      error_->setText("bot arena: invalid match JSON");
      return;
    }
    MatchResult result;
    if (!parse_match(root, result)) {
      error_->setText("bot arena: unexpected match shape");
      return;
    }
    error_->clear();
    status_strip_->settle();
    apply_match(result);
  });
#else
  error_->setText("This build has no control client.");
#endif
}

BotArenaScreen::BotArenaScreen(QWidget* parent) { widget_ = new BotArenaWidget(parent); }

rp::dashboard::ScreenDescriptor BotArenaScreen::descriptor() const {
  return {"bot_arena", "Bot Arena", "Command & Telemetry",
          "Load Cross's player file, run a match against rp_sim bots, show the result"};
}

void BotArenaScreen::attach(const rp::dashboard::ScreenContext& ctx) { widget_->set_api(ctx.api); }

void BotArenaScreen::on_activated(const rp::dashboard::NavigationRequest&) { widget_->reload(); }

}  // namespace rp::dashboard::bot_arena
