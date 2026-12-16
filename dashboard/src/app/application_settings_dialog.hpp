#pragma once

// Application Settings: the canonical editor of the dashboard's own preferences, in seven
// pages that mirror Image-Toolkit's settings window (Startup and Profiles, Screen defaults,
// Display and Media, Appearance and Themes, System and Logging, Shortcuts, Reset).
//
// Every control edits a draft. Appearance drafts preview live on the main window; Update
// settings saves them, Close or Escape asks (Cancel / Discard / Save) when drafts are left and
// a discard reverts the preview; an account switch reverts and closes without asking.

#include <QDialog>
#include <QString>
#include <QStringList>

#include <filesystem>
#include <functional>
#include <map>
#include <set>
#include <string>
#include <vector>

#include "core/settings_store.hpp"
#include "core/theme.hpp"

class QCheckBox;
class QComboBox;
class QLabel;
class QLineEdit;
class QPushButton;
class QSpinBox;
class QTabWidget;
class QTreeWidget;
class QVBoxLayout;

namespace rp::dashboard {

class MainWindow;

class ApplicationSettingsDialog : public QDialog {
  Q_OBJECT

 public:
  enum class UnsavedChoice { kCancel, kDiscard, kSave };
  using UnsavedPrompt = std::function<UnsavedChoice()>;
  using Confirm = std::function<bool(const QString& question)>;
  // Returns a path, or empty when cancelled. `save` picks a file to write.
  using FilePicker = std::function<QString(bool save, const QString& title)>;

  enum Page {
    kStartupPage = 0,
    kScreenDefaultsPage,
    kDisplayPage,
    kAppearancePage,
    kSystemPage,
    kShortcutsPage,
    kResetPage,
  };

  ApplicationSettingsDialog(MainWindow* window, SettingsStore* store);
  ~ApplicationSettingsDialog() override;

  QTabWidget* tabs() const { return tabs_; }
  QLabel* notice() const { return notice_; }

  // ---- Drafts ---------------------------------------------------------------------------
  bool dirty() const;
  std::string draft(const std::string& key) const;
  std::string saved(const std::string& key) const;
  // Stages a value (canonical text), refreshes the controls and previews appearance.
  void set_draft(const std::string& key, const std::string& value);
  ThemeOptions draft_theme_options() const;

  // ---- Footer actions -------------------------------------------------------------------
  bool update_settings();  // false, with a notice, when a value or a contrast is refused
  void reload_settings();
  void reset_page(int page);
  bool relaunch_needed() const { return relaunch_needed_; }

  // ---- Files ----------------------------------------------------------------------------
  bool export_to(const QString& path);
  bool import_from(const QString& path);  // stages the file as a draft
  std::filesystem::path profiles_dir() const;
  QStringList profile_names() const;
  bool save_profile(const QString& name);
  bool load_profile(const QString& name);  // stages the profile as a draft
  bool use_profile(const QString& name);   // loads the profile and saves it at once
  bool delete_profile(const QString& name);

  // ---- Test seams (the defaults open modal Qt dialogs) -----------------------------------
  void set_unsaved_prompt(UnsavedPrompt prompt) { unsaved_prompt_ = std::move(prompt); }
  void set_confirm(Confirm confirm) { confirm_ = std::move(confirm); }
  void set_file_picker(FilePicker picker) { file_picker_ = std::move(picker); }

 public slots:
  // Close and Escape: asks first when drafts are left.
  void reject() override;

 private:
  struct Binding {
    std::string key;
    std::function<void()> refresh;
  };

  // Page builders (application_settings_pages.cpp, _appearance.cpp, _system.cpp).
  void build_startup_page();
  void build_screen_defaults_page();
  void build_display_page();
  void build_appearance_page();
  void build_system_page();
  void build_shortcuts_page();
  void build_reset_page();
  void build_footer(QVBoxLayout* layout);

  QVBoxLayout* add_page(Page page, const QString& title);
  // Registers a control's refresher and the key's page (for Reset this page).
  void bind(const std::string& key, std::function<void()> refresh);
  void add_page_key(Page page, const std::string& key);
  void on_changed(const std::function<void()>& refresh);  // after every draft change
  QCheckBox* bound_check(const std::string& key, const QString& text);
  QComboBox* bound_combo(const std::string& key,
                         const std::vector<std::pair<QString, QString>>& items);
  QSpinBox* bound_spin(const std::string& key, int low, int high, const QString& suffix = {});
  QLineEdit* bound_line(const std::string& key, const QString& placeholder = {});

  void refresh_controls();
  void canonicalize_saved();
  void after_draft_change(const std::string& key);
  void preview();
  void stage_file_values(const std::map<std::string, std::string>& values);
  bool confirm(const QString& question);
  QString pick_file(bool save, const QString& title);
  void close_for_account_switch();
  QString label_for(const std::string& key) const;
  std::map<std::string, std::string> transferable_draft() const;
  bool shortcut_conflicts(QStringList* out) const;
  void refresh_effective_table();

  MainWindow* window_ = nullptr;
  SettingsStore* store_ = nullptr;
  std::string account_;
  int account_subscription_ = 0;

  QTabWidget* tabs_ = nullptr;
  QLabel* notice_ = nullptr;
  QPushButton* relaunch_button_ = nullptr;
  QTreeWidget* effective_table_ = nullptr;
  std::function<void()> profiles_changed_;  // refills the profile list

  std::map<std::string, std::string> draft_;
  std::map<std::string, std::string> saved_;
  std::vector<Binding> bindings_;
  std::vector<std::function<void()>> change_hooks_;
  std::map<int, std::set<std::string>> page_keys_;
  Page building_page_ = kStartupPage;
  bool refreshing_ = false;
  bool relaunch_needed_ = false;

  UnsavedPrompt unsaved_prompt_;
  Confirm confirm_;
  FilePicker file_picker_;
};

// Keys whose change only takes effect after a relaunch.
bool relaunch_only_key(const std::string& key);
// A ui.shortcuts.* value that binds real keys ("" = default, "none" = unbound).
bool shortcut_text_binds(const std::string& text);

}  // namespace rp::dashboard
