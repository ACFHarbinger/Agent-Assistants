#pragma once

#include <QComboBox>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QSpinBox>
#include <QWidget>

#include "bot_arena_model.hpp"
#include "core/screen.h"
#include "ui/frame/screen_status_strip.hpp"

namespace rp::dashboard {
class ApiClient;
}

namespace rp::dashboard::bot_arena {

class BotArenaWidget : public QWidget {
  Q_OBJECT

 public:
  explicit BotArenaWidget(QWidget* parent = nullptr);

  void set_api(ApiClient* api);
  void reload();
  void apply_catalog(const Catalog& catalog);
  void apply_match(const MatchResult& result);
  const Catalog& catalog() const { return catalog_; }
  const MatchResult& match() const { return match_; }
  QString result_text() const;
  QString summary_text() const;
  QString replay_seeds_text() const;
  QString stub_hint_text() const;

 private:
  void build_ui();
  void fill_combos();
  void run_match();

  ApiClient* api_ = nullptr;
  Catalog catalog_{};
  MatchResult match_{};
  rp::dashboard::common::ScreenStatusStrip* status_strip_ = nullptr;
  QLabel* notice_ = nullptr;
  QLabel* engine_ = nullptr;
  QLabel* stub_hint_ = nullptr;
  QLabel* result_ = nullptr;
  QLabel* summary_ = nullptr;
  QLabel* error_ = nullptr;
  QComboBox* player_box_ = nullptr;
  QLineEdit* player_path_ = nullptr;
  QComboBox* bot_box_ = nullptr;
  QComboBox* encounter_box_ = nullptr;
  QSpinBox* seed_box_ = nullptr;
  QSpinBox* games_box_ = nullptr;
  QLineEdit* seeds_edit_ = nullptr;
  QLineEdit* replay_seeds_ = nullptr;
  QPushButton* replay_button_ = nullptr;
  QPushButton* run_button_ = nullptr;
};

class BotArenaScreen : public rp::dashboard::Screen {
 public:
  explicit BotArenaScreen(QWidget* parent = nullptr);

  rp::dashboard::ScreenDescriptor descriptor() const override;
  QWidget* widget() override { return widget_; }
  void attach(const rp::dashboard::ScreenContext& ctx) override;
  void on_activated(const rp::dashboard::NavigationRequest& request) override;

 private:
  BotArenaWidget* widget_ = nullptr;
};

}  // namespace rp::dashboard::bot_arena
