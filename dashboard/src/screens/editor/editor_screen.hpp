#pragma once

// Qt 6 Widgets Editor screen (#230), plus Second-Mind vault notes: Markdown
// with wiki links, KaTeX math spans, and a backlinks panel over /ca/vault.

#include <QComboBox>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QPlainTextEdit>
#include <QPushButton>
#include "ui/data/art_selection.hpp"
#include <QTabWidget>
#include <QTableWidget>
#include <QTextBrowser>
#include <QVBoxLayout>
#include <QWidget>

#include <functional>
#include <vector>

#include "editor_model.hpp"
#include "ui/frame/screen_status_strip.hpp"

#include "core/screen.h"

namespace rp::dashboard {
class ApiClient;
}

namespace rp::dashboard::editor {

class EditorWidget : public QWidget {
  Q_OBJECT

 public:
  explicit EditorWidget(QWidget* parent = nullptr);

  void set_api(ApiClient* api);
  void set_navigate(std::function<void(const rp::dashboard::NavigationRequest&)> navigate);
  void reload_lists();
  void set_jobs(const std::vector<Job>& jobs);
  void set_sets(const std::vector<ArtSet>& sets);
  void set_set_detail(const ArtSetDetail& detail);
  // The crop form as a payload (offline tests).
  json_lite::Value current_payload() const;
  void set_crop_fields(const Crop& c);
  // Slug of the selected curation set ("" for "None"/out of range). The combo
  // shows display names; every /sets/<key> route keys by slug (#256).
  std::string current_set_id() const;

  void set_vault_notes(const std::vector<VaultNote>& notes);
  void open_note(const VaultNote& note);
  void open_note_id(const std::string& id);
  void show_notes_tab();
  std::string current_note_id() const;
  json_lite::Value current_note_payload() const;
  std::string preview_html() const;

 private:
  friend class EditorScreen;
  std::optional<ArtSelection> origin_;
  QPushButton* back_ = nullptr;
  unsigned lists_epoch_ = 0, detail_epoch_ = 0;
  int edits_ = 0;
  int edited_ = 0;  // number of the last edit since the screen was opened, 0 if none
  void build_ui();
  void apply_edit();
  void undo();
  void load_vault_notes();
  void save_current_note();
  void create_new_note();
  void refresh_preview();
  void refresh_backlinks();
  void follow_wikilink(const std::string& target);
  bool eventFilter(QObject* watched, QEvent* event) override;

  ApiClient* api_ = nullptr;
  std::function<void(const rp::dashboard::NavigationRequest&)> navigate_;
  std::vector<Job> jobs_;
  std::vector<ArtSet> sets_;
  ArtSetDetail detail_;
  std::vector<VaultNote> vault_notes_;
  VaultNote current_note_;

  QComboBox* job_box_ = nullptr;
  QComboBox* set_box_ = nullptr;
  QTableWidget* images_table_ = nullptr;
  QLineEdit* image_name_edit_ = nullptr;
  QLineEdit* x_edit_ = nullptr;
  QLineEdit* y_edit_ = nullptr;
  QLineEdit* w_edit_ = nullptr;
  QLineEdit* h_edit_ = nullptr;
  QLineEdit* rotate_edit_ = nullptr;
  QLabel* preview_label_ = nullptr;
  QLabel* status_label_ = nullptr;
  QLabel* error_label_ = nullptr;
  rp::dashboard::common::ScreenStatusStrip* status_strip_ = nullptr;
  QTabWidget* tabs_ = nullptr;
  QListWidget* notes_list_ = nullptr;
  QLineEdit* note_title_edit_ = nullptr;
  QPlainTextEdit* note_body_edit_ = nullptr;
  QListWidget* backlinks_list_ = nullptr;
  QTextBrowser* math_preview_ = nullptr;
  QLabel* note_path_label_ = nullptr;
  int in_flight_ = 0;
};

class EditorScreen : public rp::dashboard::Screen {
 public:
  explicit EditorScreen(QWidget* parent = nullptr);

  rp::dashboard::ScreenDescriptor descriptor() const override;
  QWidget* widget() override { return widget_; }
  void attach(const rp::dashboard::ScreenContext& ctx) override;
  void on_activated(const rp::dashboard::NavigationRequest& request) override;

 private:
  EditorWidget* widget_ = nullptr;
  rp::dashboard::ScreenContext ctx_{};
};

}  // namespace rp::dashboard::editor
