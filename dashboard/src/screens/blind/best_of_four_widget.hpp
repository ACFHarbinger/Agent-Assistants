#pragma once

#include <QComboBox>
#include <QDoubleSpinBox>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QPixmap>
#include <QPushButton>
#include <QStackedWidget>
#include <QWidget>

#include <array>
#include <string>
#include <vector>

#include "best_of_four_compare.hpp"
#include "best_of_four_model.hpp"

namespace rp::dashboard {
class ApiClient;
}

namespace rp::dashboard::blind {

class BestOfFourWidget : public QWidget {
  Q_OBJECT

 public:
  explicit BestOfFourWidget(QWidget* parent = nullptr);

  void set_api(ApiClient* api);
  void set_sheet(const FourSheet& sheet);
  void set_slot_image(int slot, const QPixmap& image);
  // Queue flow: the server picks the next unpicked sheet; the widget never sees recipes or scores.
  void set_next(const FourNext& next, const QString& note = QString());
  void trigger_next();
  void trigger_queue();
  QString progress_text() const;
  bool manual_form_hidden() const;
  void trigger_create();
  void trigger_pick(int selected_slot);
  QString sheet_id() const;
  QString status_text() const;
  int displayed_candidate_count() const;
  int last_selected_slot() const { return last_selected_slot_; }
  FourCompare* compare() const { return compare_; }
  // Keys 1 to 4 pick that candidate and 0 rejects all; the shortcuts call this. A logged pick is
  // final, so the first press only selects and the same key again logs it.
  void press_digit(int digit);
  bool comparing() const;

 protected:
  void showEvent(QShowEvent* event) override;

 private:
  struct CandidateEditors {
    QLineEdit* run = nullptr;
    QLineEdit* file = nullptr;
    QLineEdit* recipe = nullptr;
    QLineEdit* seed = nullptr;
    QDoubleSpinBox* score = nullptr;
  };

  void build_ui();
  void fetch_next(const QString& note);
  void build_queue();
  void create_sheet();
  bool can_pick(int selected_slot);
  void submit_pick(int selected_slot);
  void load_images();
  void set_error(const QString& text);
  void build_compare(QWidget* grid_page);
  void reset_compare();
  void show_reason_chips(const std::string& sheet_id, const std::string& reviewer, int slot,
                         const std::vector<std::string>& reasons);
  void hide_reason_chips();
  void update_save_reasons();
  void save_reasons();

  ApiClient* api_ = nullptr;
  FourSheet sheet_{};
  bool active_ = false;
  int last_selected_slot_ = -1;
  std::array<CandidateEditors, 4> editors_;
  std::array<QLabel*, 4> image_labels_ = {nullptr, nullptr, nullptr, nullptr};
  std::array<QPushButton*, 4> pick_buttons_ = {nullptr, nullptr, nullptr, nullptr};
  QLineEdit* reviewer_edit_ = nullptr;
  QLineEdit* set_id_edit_ = nullptr;
  QGroupBox* setup_box_ = nullptr;
  QPushButton* create_button_ = nullptr;
  QPushButton* reset_button_ = nullptr;
  QComboBox* reject_reason_box_ = nullptr;
  QPushButton* reject_button_ = nullptr;
  QLabel* status_label_ = nullptr;
  QLabel* progress_label_ = nullptr;
  QPushButton* next_button_ = nullptr;
  QPushButton* queue_button_ = nullptr;
  QPushButton* manual_button_ = nullptr;
  QComboBox* view_box_ = nullptr;
  QComboBox* slot_a_box_ = nullptr;
  QComboBox* slot_b_box_ = nullptr;
  QStackedWidget* stack_ = nullptr;
  FourCompare* compare_ = nullptr;
  unsigned loaded_slots_ = 0;    // bit per slot whose image is on screen
  bool reason_chosen_ = false;   // the reject-all reason was picked from the list for this sheet
  int armed_digit_ = -1;         // the key pressed once and waiting for its second press
  QGroupBox* reasons_box_ = nullptr;
  QHBoxLayout* chips_row_ = nullptr;
  QLineEdit* reasons_note_ = nullptr;
  QPushButton* reasons_save_ = nullptr;
  std::vector<QPushButton*> chips_;
  std::string reasons_sheet_;
  std::string reasons_reviewer_;
};

}  // namespace rp::dashboard::blind
