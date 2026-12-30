#pragma once

// Qt 6 Widgets Economy & Hand-Built Card Designer screen (#230, #643):
// - Hand-Built Card Designer (cost, damage, block, draw, energy/tempo tags, card text)
//   with live rp_sim / clearly labeled analytical balance telemetry beside the editor.
// - GET /economy ledger view + POST /economy/entries form.

#include <QCheckBox>
#include <QComboBox>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QSpinBox>
#include <QTabWidget>
#include <QTableWidget>
#include <QTimer>
#include <QVBoxLayout>
#include <QWidget>

#include "economy_model.hpp"
#include "ui/frame/screen_status_strip.hpp"

#include "core/screen.h"

namespace rp::dashboard {
class ApiClient;
}

namespace rp::dashboard::economy {

class EconomyWidget : public QWidget {
  Q_OBJECT

 public:
  explicit EconomyWidget(QWidget* parent = nullptr);

  void set_api(ApiClient* api);
  void reload();
  void reload_cards();
  void set_ledger(const Ledger& ledger);
  const Ledger& ledger() const { return ledger_; }

  // Hand-authored Card Designer state & test hooks (zero AI card authoring).
  void apply_card_catalog(const CardCatalog& catalog, bool reset_editor = true);
  void apply_card_eval_result(const CardEvalResult& result);
  CardDraft current_card_draft() const;
  const CardEvalResult& current_card_eval() const { return card_eval_; }
  const CardCatalog& card_catalog() const { return card_catalog_; }
  void trigger_card_evaluation();
  void set_active_tab(int index);

 signals:
  void card_edited(const rp::dashboard::economy::CardDraft& draft);
  void evaluation_updated(const rp::dashboard::economy::CardEvalResult& result);

 private:
  void build_ui();
  QWidget* build_card_designer_tab();
  QWidget* build_ledger_tab();
  void render();
  void render_card_eval();
  void load_template_at(int index);
  void on_card_field_edited();
  void post_card_evaluation();
  void post_save_card_draft();

  ApiClient* api_ = nullptr;
  Ledger ledger_{};
  CardCatalog card_catalog_{};
  CardEvalResult card_eval_{};
  rp::dashboard::common::ScreenStatusStrip* status_strip_ = nullptr;
  QTabWidget* tabs_ = nullptr;
  int in_flight_ = 0;
  bool loaded_ = false;

  // Card Designer widgets (hand-authored by Cross).
  QComboBox* template_box_ = nullptr;
  QComboBox* loadout_box_ = nullptr;
  QComboBox* encounter_box_ = nullptr;
  QPushButton* eval_now_btn_ = nullptr;
  QPushButton* save_draft_btn_ = nullptr;
  QLineEdit* card_id_edit_ = nullptr;
  QLineEdit* card_name_edit_ = nullptr;
  QSpinBox* cost_spin_ = nullptr;
  QSpinBox* damage_spin_ = nullptr;
  QSpinBox* block_spin_ = nullptr;
  QSpinBox* draw_spin_ = nullptr;
  QSpinBox* energy_gain_spin_ = nullptr;
  QSpinBox* allure_spin_ = nullptr;
  QComboBox* target_box_ = nullptr;
  QComboBox* tempo_tag_box_ = nullptr;
  QCheckBox* flip_stance_check_ = nullptr;
  QCheckBox* retain_check_ = nullptr;
  QCheckBox* exhaust_check_ = nullptr;
  QPlainTextEdit* card_text_edit_ = nullptr;
  QLabel* draft_status_label_ = nullptr;

  QLabel* eval_mode_label_ = nullptr;
  QLabel* dmg_per_e_label_ = nullptr;
  QLabel* blk_per_e_label_ = nullptr;
  QLabel* val_per_e_label_ = nullptr;
  QLabel* win_delta_label_ = nullptr;
  QLabel* tempo_delta_label_ = nullptr;
  QLabel* hp_delta_label_ = nullptr;
  QLabel* comparison_label_ = nullptr;
  QListWidget* warnings_list_ = nullptr;
  QPlainTextEdit* json_preview_ = nullptr;
  QTimer* eval_timer_ = nullptr;
  bool loading_template_ = false;
  bool preserve_editor_on_catalog_reload_ = false;

  // Monetization Ledger widgets.
  QLabel* summary_ = nullptr;
  QLabel* error_label_ = nullptr;
  QTableWidget* entries_table_ = nullptr;
  QComboBox* sku_box_ = nullptr;
  QComboBox* kind_box_ = nullptr;
  QLineEdit* date_edit_ = nullptr;
  QLineEdit* units_edit_ = nullptr;
  QLineEdit* dollars_edit_ = nullptr;
  QLineEdit* note_edit_ = nullptr;
  QLabel* form_message_ = nullptr;
};

class EconomyScreen : public rp::dashboard::Screen {
 public:
  explicit EconomyScreen(QWidget* parent = nullptr);

  rp::dashboard::ScreenDescriptor descriptor() const override;
  QWidget* widget() override { return widget_; }
  void attach(const rp::dashboard::ScreenContext& ctx) override;
  void on_activated(const rp::dashboard::NavigationRequest& request) override;

 private:
  EconomyWidget* widget_ = nullptr;
  rp::dashboard::ScreenContext ctx_{};
};

}  // namespace rp::dashboard::economy
