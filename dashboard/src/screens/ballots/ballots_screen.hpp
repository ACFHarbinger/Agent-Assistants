#pragma once

#include <QWidget>

#include <array>
#include <functional>
#include <string>

#include "core/screen.h"
#include "screens/ballots/ballots_model.hpp"

class QCheckBox;
class QComboBox;
class QFrame;
class QLabel;
class QLineEdit;
class QListWidget;
class QPlainTextEdit;
class QProgressBar;
class QPushButton;
class QScrollArea;
class QVBoxLayout;
class QWidget;

namespace rp::dashboard {
class ApiClient;
namespace common {
class ScreenStatusStrip;
}
}  // namespace rp::dashboard

namespace rp::dashboard::ballots {

class BallotHubWidget final : public QWidget {
  Q_OBJECT
 public:
  explicit BallotHubWidget(QWidget* parent = nullptr);

  void set_api(ApiClient* api);
  void set_navigator(std::function<void(const NavigationRequest&)> nav);
  void reload_ballots();

  // Direct test/state hooks (zero network needed for GUI smoke tests)
  void apply_ballot_list(const BallotListState& state);
  void apply_ballot_detail(const BallotDetail& detail);
  void select_item(int index);
  void trigger_choice(int option_index);
  void submit_own_answer();

  int current_item_index() const { return current_index_; }
  const BallotDetail& current_detail() const { return detail_; }
  bool is_current_item_locked() const;

 private:
  void build_ui();
  void bind_shortcuts();
  void rebuild_ballot_list();
  void load_ballot(const std::string& slug);
  void load_item_images();
  void update_item_view();
  void update_answer_first_view(const BallotItem& item);
  void submit_vote(const std::string& choice);
  void export_current_ballot();
  void show_status(const QString& text, const char* tone = "muted");

  ApiClient* api_ = nullptr;
  std::function<void(const NavigationRequest&)> navigate_;

  BallotListState list_state_;
  std::vector<BallotSummary> visible_ballots_;
  BallotDetail detail_;
  int current_index_ = -1;

  rp::dashboard::common::ScreenStatusStrip* status_strip_ = nullptr;
  QComboBox* family_filter_ = nullptr;
  QLineEdit* search_edit_ = nullptr;
  QLineEdit* reviewer_edit_ = nullptr;
  QPushButton* reload_btn_ = nullptr;
  QPushButton* export_btn_ = nullptr;
  QListWidget* ballot_list_ = nullptr;

  QLabel* empty_label_ = nullptr;
  QWidget* workspace_ = nullptr;
  QLabel* title_label_ = nullptr;
  QLabel* issue_chip_ = nullptr;
  QLabel* progress_label_ = nullptr;
  QProgressBar* progress_bar_ = nullptr;
  QLabel* item_meta_label_ = nullptr;

  QWidget* image_compare_box_ = nullptr;
  QLabel* image_a_label_ = nullptr;
  QLabel* image_b_label_ = nullptr;
  QWidget* image_b_box_ = nullptr;

  // Answer-first gate & side-by-side comparison (#642 / HITL-DASH)
  QWidget* answer_first_box_ = nullptr;
  QFrame* prompt_card_ = nullptr;
  QLabel* prompt_kind_chip_ = nullptr;
  QLabel* gate_status_chip_ = nullptr;
  QLabel* prompt_label_ = nullptr;
  QLabel* context_label_ = nullptr;
  QFrame* human_pane_ = nullptr;
  QLabel* human_state_chip_ = nullptr;
  QPlainTextEdit* answer_edit_ = nullptr;
  QPushButton* submit_answer_btn_ = nullptr;
  QFrame* agent_pane_ = nullptr;
  QLabel* agent_state_chip_ = nullptr;
  QLabel* agent_sealed_label_ = nullptr;
  QScrollArea* agent_scroll_ = nullptr;
  QWidget* agent_cards_host_ = nullptr;
  QVBoxLayout* agent_cards_layout_ = nullptr;

  QWidget* tags_recall_box_ = nullptr;
  QCheckBox* a_prop_check_ = nullptr;
  QCheckBox* a_colour_check_ = nullptr;
  QCheckBox* b_prop_check_ = nullptr;
  QCheckBox* b_colour_check_ = nullptr;

  QCheckBox* draft_include_check_ = nullptr;
  QLineEdit* note_edit_ = nullptr;

  std::array<QPushButton*, 3> choice_buttons_{nullptr, nullptr, nullptr};
  QPushButton* prev_btn_ = nullptr;
  QPushButton* next_btn_ = nullptr;
  QPushButton* next_unvoted_btn_ = nullptr;
  QLabel* status_label_ = nullptr;
};

class BallotHubScreen final : public Screen {
 public:
  explicit BallotHubScreen(QWidget* parent = nullptr);
  ScreenDescriptor descriptor() const override {
    return {"ballots", "Ballot Hub", "Art Review",
            "Card bake-offs (#468-#470), identity pilot (#477), same-character trial (#521), tag proposals (#516), answer-first design gate (#642)"};
  }
  QWidget* widget() override { return widget_; }
  void attach(const ScreenContext& ctx) override;
  void on_activated(const NavigationRequest& request) override;
  std::vector<ScreenCommand> commands() override;
  std::vector<ShortcutHint> shortcuts() const override;

 private:
  BallotHubWidget* widget_ = nullptr;
};

}  // namespace rp::dashboard::ballots
