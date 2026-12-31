#pragma once

// Qt 6 Widgets screen for the advisory training report card and blind
// checkpoint tournament (#553). Neither view picks a winner.

#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QPushButton>
#include <QVBoxLayout>
#include <QWidget>

#include <array>

#include "report_card_model.hpp"
#include "ui/frame/screen_status_strip.hpp"

#include "core/screen.h"

namespace rp::dashboard {
class ApiClient;
}

namespace rp::dashboard::report_card {

class ReportCardWidget : public QWidget {
  Q_OBJECT

 public:
  explicit ReportCardWidget(QWidget* parent = nullptr);

  void set_api(ApiClient* api);
  void reload();
  void set_card(const ReportCard& card);
  void set_tournament(const TournamentView& view);
  const ReportCard& card() const { return card_; }
  const TournamentView& tournament() const { return tournament_; }
  QString evidence_text() const;

 private:
  void build_ui();
  void render_card();
  void render_tournament();
  void show_evidence(int answer_index, int chip_index);
  void pick(bool left);

  ApiClient* api_ = nullptr;
  ReportCard card_{};
  TournamentView tournament_{};
  bool card_loaded_ = false;

  rp::dashboard::common::ScreenStatusStrip* status_strip_ = nullptr;
  QLabel* note_ = nullptr;
  QLineEdit* run_edit_ = nullptr;
  QPushButton* load_btn_ = nullptr;
  std::array<QLabel*, 3> question_{};
  std::array<QLabel*, 3> answer_{};
  std::array<QLabel*, 3> threshold_{};
  std::array<QLabel*, 3> source_{};
  std::array<QWidget*, 3> chips_{};
  QLabel* evidence_ = nullptr;
  QLabel* pair_label_ = nullptr;
  QPushButton* left_btn_ = nullptr;
  QPushButton* right_btn_ = nullptr;
  QListWidget* ranking_ = nullptr;
  QLabel* error_ = nullptr;
};

class ReportCardScreen : public rp::dashboard::Screen {
 public:
  explicit ReportCardScreen(QWidget* parent = nullptr);

  rp::dashboard::ScreenDescriptor descriptor() const override;
  QWidget* widget() override { return widget_; }
  void attach(const rp::dashboard::ScreenContext& ctx) override;
  void on_activated(const rp::dashboard::NavigationRequest& request) override;

 private:
  ReportCardWidget* widget_ = nullptr;
  rp::dashboard::ScreenContext ctx_{};
};

}  // namespace rp::dashboard::report_card
