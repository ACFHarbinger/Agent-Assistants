#include "app/application_settings_dialog.hpp"

#include <QCheckBox>
#include <QComboBox>
#include <QDateTime>
#include <QFile>
#include <QFileDialog>
#include <QHBoxLayout>
#include <QKeySequence>
#include <QLabel>
#include <QLineEdit>
#include <QMessageBox>
#include <QPushButton>
#include <QScrollArea>
#include <QSignalBlocker>
#include <QSpinBox>
#include <QTabWidget>
#include <QVBoxLayout>

#include <algorithm>
#include <map>

#include "app/main_window.hpp"
#include "core/global_shortcuts.hpp"
#include "core/settings_transfer.hpp"
#include "core/theme_settings.hpp"
#include "ui/theme/theme_metrics.hpp"

namespace rp::dashboard {

namespace {

bool starts_with(const std::string& text, const char* prefix) { return text.rfind(prefix, 0) == 0; }

// The rows this dialog edits: everything under ui., screen_defaults. and logging., except the
// remembered last screen (navigation keeps that one itself).
bool managed_key(const std::string& key) {
  if (key == "ui.last_screen") return false;
  return starts_with(key, "ui.") || starts_with(key, "screen_defaults.") || starts_with(key, "logging.");
}

}  // namespace

bool shortcut_text_binds(const std::string& text) {
  // Empty is the default binding and "none" a deliberate unbinding. Anything else must parse
  // into real keys, so an imported "foo" is refused instead of silently binding nothing.
  if (text.empty() || text == "none") return true;
  const auto parts = split_shortcut_keys(text);
  if (parts.empty()) return false;
  for (const auto& part : parts) {
    const QKeySequence sequence =
        QKeySequence::fromString(QString::fromStdString(part), QKeySequence::PortableText);
    if (sequence.isEmpty()) return false;
    for (int i = 0; i < sequence.count(); ++i) {
      const Qt::Key key = sequence[i].key();
      if (key == Qt::Key_unknown || key == Qt::Key(0)) return false;
    }
  }
  return true;
}

bool relaunch_only_key(const std::string& key) {
  return key == "ui.startup_screen" || key == "ui.restore_last_screen" || key == "logging.to_file";
}

ApplicationSettingsDialog::ApplicationSettingsDialog(MainWindow* window, SettingsStore* store)
    : QDialog(window), window_(window), store_(store), account_(store->account()) {
  setObjectName("applicationSettings");
  setStyleSheet("QGroupBox QLabel, QGroupBox QCheckBox { background: transparent; }");
  setAttribute(Qt::WA_DeleteOnClose);
  setWindowTitle(tr("Application Settings"));
  resize(1000, 720);
  for (const auto& row : store_->definitions()) {
    if (!managed_key(row.key)) continue;
    saved_[row.key] = store_->value(row.key);
  }
  canonicalize_saved();
  draft_ = saved_;

  auto* layout = new QVBoxLayout(this);
  ui::theme_gaps(this, layout, "space_xl", {"20"});
  auto* heading = new QLabel(windowTitle());
  heading->setObjectName("statValue");
  layout->addWidget(heading);
  tabs_ = new QTabWidget;
  tabs_->setObjectName("settingsPages");
  layout->addWidget(tabs_, 1);
  build_startup_page();
  build_screen_defaults_page();
  build_display_page();
  build_appearance_page();
  build_system_page();
  build_shortcuts_page();
  build_reset_page();
  notice_ = new QLabel;
  notice_->setObjectName("settingsNotice");
  notice_->setWordWrap(true);
  notice_->setTextFormat(Qt::PlainText);
  layout->addWidget(notice_);
  build_footer(layout);
  refresh_controls();

  account_subscription_ = store_->subscribe_account([this](const std::string&) {
    close_for_account_switch();
  });
}

ApplicationSettingsDialog::~ApplicationSettingsDialog() {
  if (store_ && account_subscription_ != 0) store_->unsubscribe(account_subscription_);
}

// ---- Drafts -------------------------------------------------------------------------------

void ApplicationSettingsDialog::canonicalize_saved() {
  // The appearance rows as the appearance editors write them, so an untouched page is not a
  // change (a stored "1.0" text size reads back as "1").
  for (const auto& [key, value] : theme_option_values(load_theme_options(*store_))) {
    if (saved_.count(key)) saved_[key] = value;
  }
}

bool ApplicationSettingsDialog::dirty() const { return draft_ != saved_; }

std::string ApplicationSettingsDialog::draft(const std::string& key) const {
  const auto it = draft_.find(key);
  return it == draft_.end() ? std::string() : it->second;
}

std::string ApplicationSettingsDialog::saved(const std::string& key) const {
  const auto it = saved_.find(key);
  return it == saved_.end() ? std::string() : it->second;
}

void ApplicationSettingsDialog::set_draft(const std::string& key, const std::string& value) {
  if (!draft_.count(key) || draft_[key] == value) return;
  draft_[key] = value;
  after_draft_change(key);
}

ThemeOptions ApplicationSettingsDialog::draft_theme_options() const {
  return theme_options_from([this](const std::string& key) { return draft(key); });
}

void ApplicationSettingsDialog::after_draft_change(const std::string& key) {
  if (refreshing_) return;
  refresh_controls();
  if (is_appearance_key(key)) preview();
  notice_->setText(dirty() ? tr("Choose Update settings to save your changes.") : QString());
}

void ApplicationSettingsDialog::preview() { window_->preview_theme_options(draft_theme_options()); }

void ApplicationSettingsDialog::refresh_controls() {
  refreshing_ = true;
  for (const auto& binding : bindings_) binding.refresh();
  for (const auto& hook : change_hooks_) hook();
  refreshing_ = false;
}

// ---- Binding helpers ----------------------------------------------------------------------

QVBoxLayout* ApplicationSettingsDialog::add_page(Page page, const QString& title) {
  building_page_ = page;
  auto* scroll = new QScrollArea;
  scroll->setWidgetResizable(true);
  scroll->setFrameShape(QFrame::NoFrame);
  auto* body = new QWidget;
  auto* layout = new QVBoxLayout(body);
  ui::theme_gaps(body, layout, "14");
  scroll->setWidget(body);
  tabs_->addTab(scroll, title);
  return layout;
}

void ApplicationSettingsDialog::add_page_key(Page page, const std::string& key) {
  page_keys_[page].insert(key);
}

void ApplicationSettingsDialog::bind(const std::string& key, std::function<void()> refresh) {
  if (!key.empty()) add_page_key(building_page_, key);
  bindings_.push_back({key, std::move(refresh)});
}

void ApplicationSettingsDialog::on_changed(const std::function<void()>& refresh) {
  change_hooks_.push_back(refresh);
}

QCheckBox* ApplicationSettingsDialog::bound_check(const std::string& key, const QString& text) {
  auto* box = new QCheckBox(text);
  box->setObjectName(QString::fromStdString(key));
  connect(box, &QCheckBox::toggled, this,
          [this, key](bool on) { if (!refreshing_) set_draft(key, on ? "true" : "false"); });
  bind(key, [this, box, key] {
    const QSignalBlocker block(box);
    box->setChecked(draft(key) == "true");
  });
  return box;
}

QComboBox* ApplicationSettingsDialog::bound_combo(
    const std::string& key, const std::vector<std::pair<QString, QString>>& items) {
  auto* combo = new QComboBox;
  combo->setObjectName(QString::fromStdString(key));
  for (const auto& [label, value] : items) combo->addItem(label, value);
  connect(combo, &QComboBox::currentIndexChanged, this, [this, combo, key](int) {
    if (!refreshing_) set_draft(key, combo->currentData().toString().toStdString());
  });
  bind(key, [this, combo, key] {
    const QSignalBlocker block(combo);
    const QString value = QString::fromStdString(draft(key));
    int index = combo->findData(value);
    if (index < 0 && !value.isEmpty()) {  // a stored value this machine does not list (a font)
      combo->addItem(value, value);
      index = combo->count() - 1;
    }
    combo->setCurrentIndex(std::max(0, index));
  });
  return combo;
}

QSpinBox* ApplicationSettingsDialog::bound_spin(const std::string& key, int low, int high,
                                               const QString& suffix) {
  auto* spin = new QSpinBox;
  spin->setObjectName(QString::fromStdString(key));
  spin->setRange(low, high);
  spin->setSuffix(suffix);
  connect(spin, &QSpinBox::valueChanged, this, [this, key](int value) {
    if (!refreshing_) set_draft(key, std::to_string(value));
  });
  bind(key, [this, spin, key] {
    const QSignalBlocker block(spin);
    spin->setValue(QString::fromStdString(draft(key)).toInt());
  });
  return spin;
}

QLineEdit* ApplicationSettingsDialog::bound_line(const std::string& key, const QString& placeholder) {
  auto* line = new QLineEdit;
  line->setObjectName(QString::fromStdString(key));
  line->setPlaceholderText(placeholder);
  connect(line, &QLineEdit::textEdited, this, [this, key](const QString& text) {
    if (!refreshing_) set_draft(key, text.trimmed().toStdString());
  });
  bind(key, [this, line, key] {
    const QString text = QString::fromStdString(draft(key));
    if (line->text().trimmed() != text) {
      const QSignalBlocker block(line);
      line->setText(text);
    }
  });
  return line;
}

QString ApplicationSettingsDialog::label_for(const std::string& key) const {
  const auto* row = store_->definition(key);
  return QString::fromStdString(row && !row->label.empty() ? row->label : key);
}

// ---- Footer -------------------------------------------------------------------------------

void ApplicationSettingsDialog::build_footer(QVBoxLayout* layout) {
  auto* footer = new QHBoxLayout;
  layout->addLayout(footer);
  auto action = [footer](const QString& title, const char* name) {
    auto* button = new QPushButton(title);
    button->setObjectName(name);
    button->setAutoDefault(false);
    footer->addWidget(button, 1);
    return button;
  };
  auto* reset = action(tr("Reset this page"), "settingsDefaults");
  reset->setToolTip(tr("Stage the defaults for the rows on the open page"));
  auto* reload = action(tr("Reload settings"), "settingsReload");
  auto* export_button = action(tr("Export…"), "settingsExport");
  export_button->setToolTip(tr("Save the appearance and screen-default settings to a JSON file"));
  auto* import_button = action(tr("Import…"), "settingsImport");
  import_button->setToolTip(tr("Load settings from a JSON file as a draft to preview"));
  relaunch_button_ = action(tr("Relaunch"), "settingsRelaunch");
  relaunch_button_->setToolTip(tr("Restart the dashboard so settings marked "
                                  "\"applies after relaunch\" take effect"));
  relaunch_button_->setEnabled(false);
  auto* close = action(tr("Close"), "settingsClose");
  auto* apply = action(tr("Update settings"), "settingsUpdate");
  apply->setProperty("role", "primary");

  connect(reset, &QPushButton::clicked, this, [this] { reset_page(tabs_->currentIndex()); });
  connect(reload, &QPushButton::clicked, this, &ApplicationSettingsDialog::reload_settings);
  connect(close, &QPushButton::clicked, this, &ApplicationSettingsDialog::reject);
  connect(apply, &QPushButton::clicked, this, &ApplicationSettingsDialog::update_settings);
  connect(export_button, &QPushButton::clicked, this, [this] {
    const QString path = pick_file(true, tr("Export settings"));
    if (!path.isEmpty()) export_to(path);
  });
  connect(import_button, &QPushButton::clicked, this, [this] {
    const QString path = pick_file(false, tr("Import settings"));
    if (!path.isEmpty()) import_from(path);
  });
  connect(relaunch_button_, &QPushButton::clicked, this, [this] {
    if (dirty() && !update_settings()) return;
    if (!confirm(tr("Relaunch the dashboard now?"))) return;
    QDialog::reject();
    window_->request_relaunch();
  });
}

bool ApplicationSettingsDialog::update_settings() {
  if (store_->account() != account_) return false;
  std::vector<std::string> changed;
  QStringList rejected;
  for (const auto& [key, value] : draft_) {
    if (value == saved(key)) continue;
    const auto* row = store_->definition(key);
    if (!row || !accept_preference(*row, value) ||
        (starts_with(key, "ui.shortcuts.") && !shortcut_text_binds(value))) {
      rejected << label_for(key);
      continue;
    }
    changed.push_back(key);
  }
  if (!rejected.isEmpty()) {
    notice_->setText(tr("Not saved. These values are not valid: %1.").arg(rejected.join(", ")));
    return false;
  }
  // Text must stay readable: refuse a draft that drops text on the window or cards, or button
  // text on buttons, below 3:1 for any theme it changes.
  QStringList unreadable;
  const ThemeOptions options = draft_theme_options();
  for (const auto theme : known_theme_ids()) {
    ThemeOptions per_theme = options;
    per_theme.theme_id = std::string(theme);
    if (theme != options.theme_id && !options.colors.count(std::string(theme))) continue;
    for (const auto& check : contrast_checks(per_theme)) {
      if (!check.blocking) continue;
      unreadable << tr("%1: %2 on %3 (%4:1)")
                        .arg(QString::fromLatin1(palette_for(theme).label),
                             QString::fromStdString(check.foreground),
                             QString::fromStdString(check.background))
                        .arg(check.ratio, 0, 'f', 1);
    }
  }
  if (!unreadable.isEmpty()) {
    notice_->setText(tr("Not saved. Text would be hard to read (below 3:1): %1. Change those "
                        "colours or reset them.")
                         .arg(unreadable.join("; ")));
    return false;
  }
  QStringList conflicts;
  if (shortcut_conflicts(&conflicts)) {
    notice_->setText(tr("Not saved. Two actions share a shortcut: %1.").arg(conflicts.join("; ")));
    return false;
  }

  window_->begin_settings_batch();
  bool relaunch = false;
  for (const auto& key : changed) {
    const std::string& value = draft_[key];
    if (value == store_->definition(key)->default_value) {
      store_->reset_to_default(key);
    } else {
      store_->set_value(key, value);
    }
    relaunch |= relaunch_only_key(key);
  }
  const bool ok = store_->save();
  window_->end_settings_batch();
  for (const auto& key : changed) saved_[key] = store_->value(key);
  canonicalize_saved();
  draft_ = saved_;
  refresh_controls();
  refresh_effective_table();
  if (!ok) {
    notice_->setText(tr("Changes are active but could not be saved. Try again."));
    return false;
  }
  relaunch_needed_ |= relaunch;
  relaunch_button_->setEnabled(relaunch_needed_);
  notice_->setText(relaunch_needed_ ? tr("Settings saved. Some apply after a relaunch.")
                                    : tr("Settings saved."));
  return true;
}

void ApplicationSettingsDialog::reload_settings() {
  if (!store_->save() || !store_->reload()) {
    notice_->setText(tr("Could not reload preferences. Your edits are still here."));
    return;
  }
  for (auto& [key, value] : saved_) value = store_->value(key);
  canonicalize_saved();
  draft_ = saved_;
  refresh_controls();
  refresh_effective_table();
  window_->revert_theme_preview();
  notice_->setText(tr("Settings reloaded."));
}

void ApplicationSettingsDialog::reset_page(int page) {
  const auto it = page_keys_.find(page);
  if (it == page_keys_.end() || it->second.empty()) {
    notice_->setText(tr("This page has no settings to reset."));
    return;
  }
  bool appearance = false;
  for (const auto& key : it->second) {
    const auto* row = store_->definition(key);
    if (!row || !draft_.count(key)) continue;
    draft_[key] = row->default_value;
    appearance |= is_appearance_key(key);
  }
  refresh_controls();
  if (appearance) preview();
  notice_->setText(tr("Defaults selected for this page. Choose Update settings to save them."));
}

// ---- Closing ------------------------------------------------------------------------------

void ApplicationSettingsDialog::reject() {
  if (dirty()) {
    UnsavedChoice choice = UnsavedChoice::kCancel;
    if (unsaved_prompt_) {
      choice = unsaved_prompt_();
    } else {
      const auto answer = QMessageBox::question(
          this, tr("Unsaved settings"), tr("Save your changes to the settings before closing?"),
          QMessageBox::Save | QMessageBox::Discard | QMessageBox::Cancel, QMessageBox::Save);
      choice = answer == QMessageBox::Save      ? UnsavedChoice::kSave
               : answer == QMessageBox::Discard ? UnsavedChoice::kDiscard
                                                : UnsavedChoice::kCancel;
    }
    if (choice == UnsavedChoice::kCancel) return;
    if (choice == UnsavedChoice::kSave && !update_settings()) return;
  }
  window_->revert_theme_preview();
  QDialog::reject();
}

void ApplicationSettingsDialog::close_for_account_switch() {
  // Drafts are dropped and the window shows what the new account saved.
  draft_ = saved_;
  window_->revert_theme_preview();
  QDialog::reject();
}

bool ApplicationSettingsDialog::confirm(const QString& question) {
  if (confirm_) return confirm_(question);
  return QMessageBox::question(this, windowTitle(), question) == QMessageBox::Yes;
}

QString ApplicationSettingsDialog::pick_file(bool save, const QString& title) {
  if (file_picker_) return file_picker_(save, title);
  const QString filter = tr("Dashboard settings (*.json)");
  return save ? QFileDialog::getSaveFileName(this, title, "dashboard-settings.json", filter)
              : QFileDialog::getOpenFileName(this, title, {}, filter);
}

// ---- Shortcuts ----------------------------------------------------------------------------

bool ApplicationSettingsDialog::shortcut_conflicts(QStringList* out) const {
  std::map<QString, std::vector<QString>> users;
  for (const auto& action : global_shortcut_actions()) {
    std::string text = draft(shortcut_preference_key(action.id));
    if (text.empty()) text = action.default_keys;
    if (text == "none") continue;
    for (const auto& part : split_shortcut_keys(text)) {
      const QString key = QKeySequence::fromString(QString::fromStdString(part), QKeySequence::PortableText)
                              .toString(QKeySequence::PortableText);
      users[key].push_back(QString::fromLatin1(action.description));
      if (key == QLatin1String("Esc")) users[key].push_back(tr("Escape handling"));
    }
  }
  std::map<QString, std::map<std::string, std::vector<QString>>> screen_users;
  for (const auto& action : screen_shortcut_actions()) {
    std::string text = draft(shortcut_preference_key(action.id));
    if (text.empty()) text = action.default_keys;
    if (text == "none") continue;
    for (const auto& part : split_shortcut_keys(text)) {
      const QString key = QKeySequence::fromString(QString::fromStdString(part), QKeySequence::PortableText)
                              .toString(QKeySequence::PortableText);
      users[key].push_back(QString::fromLatin1(action.description));
      screen_users[key][action.screen_id].push_back(QString::fromLatin1(action.description));
    }
  }
  bool any = false;
  for (const auto& [key, names] : users) {
    if (names.size() < 2) continue;
    // Two screens may share a letter; a clash is two actions on one screen, or a screen
    // key that also belongs to a global action.
    bool clash = false;
    int global_hits = 0;
    for (const auto& name : names) {
      bool from_screen = false;
      for (const auto& action : screen_shortcut_actions()) {
        if (name == QString::fromLatin1(action.description)) from_screen = true;
      }
      if (!from_screen) ++global_hits;
    }
    if (global_hits >= 2) clash = true;
    if (global_hits >= 1 && names.size() > static_cast<size_t>(global_hits)) clash = true;
    for (const auto& [screen, screen_names] : screen_users[key]) {
      (void)screen;
      if (screen_names.size() >= 2) clash = true;
    }
    if (!clash) continue;
    any = true;
    if (out) *out << tr("%1 (%2)").arg(key, QStringList(names.begin(), names.end()).join(", "));
  }
  return any;
}

// ---- Files --------------------------------------------------------------------------------

std::map<std::string, std::string> ApplicationSettingsDialog::transferable_draft() const {
  std::map<std::string, std::string> out;
  for (const auto& [key, value] : draft_) {
    const auto* row = store_->definition(key);
    if (!row || !transferable_key(key) || value == row->default_value) continue;
    out[key] = value;
  }
  return out;
}

bool ApplicationSettingsDialog::export_to(const QString& path) {
  QFile file(path);
  const std::string text = settings_file_json(
      transferable_draft(), QDateTime::currentDateTimeUtc().toString(Qt::ISODate).toStdString());
  if (!file.open(QIODevice::WriteOnly | QIODevice::Truncate) ||
      file.write(text.data(), static_cast<qint64>(text.size())) != static_cast<qint64>(text.size())) {
    notice_->setText(tr("Could not write %1.").arg(path));
    return false;
  }
  notice_->setText(tr("Exported %1 settings to %2.").arg(transferable_draft().size()).arg(path));
  return true;
}

void ApplicationSettingsDialog::stage_file_values(const std::map<std::string, std::string>& values) {
  // A settings file is a full snapshot of the rows it can carry: rows it leaves out go back to
  // their defaults, so importing an export reproduces it exactly.
  for (auto& [key, value] : draft_) {
    const auto* row = store_->definition(key);
    if (!row || !transferable_key(key)) continue;
    const auto it = values.find(key);
    value = it == values.end() ? row->default_value : it->second;
  }
  refresh_controls();
  preview();
}

bool ApplicationSettingsDialog::import_from(const QString& path) {
  QFile file(path);
  if (!file.open(QIODevice::ReadOnly)) {
    notice_->setText(tr("Could not read %1.").arg(path));
    return false;
  }
  const QByteArray bytes = file.read(static_cast<qint64>(kSettingsFileMaxBytes) + 1);
  const auto read = read_settings_file(std::string_view(bytes.constData(), static_cast<size_t>(bytes.size())),
                                       store_->definitions());
  if (!read.ok) {
    QStringList names;
    for (const auto& key : read.rejected) names << QString::fromStdString(key);
    notice_->setText(names.isEmpty() ? QString::fromStdString(read.error)
                                     : tr("%1 Rejected: %2.")
                                           .arg(QString::fromStdString(read.error), names.join(", ")));
    return false;
  }
  QStringList unbound;
  for (const auto& [key, value] : read.values) {
    if (key.rfind("ui.shortcuts.", 0) == 0 && !shortcut_text_binds(value)) {
      unbound << QString::fromStdString(key);
    }
  }
  if (!unbound.isEmpty()) {
    notice_->setText(tr("Nothing imported. These shortcuts are not keys: %1.").arg(unbound.join(", ")));
    return false;
  }
  stage_file_values(read.values);
  QString message = tr("Imported %1 settings as a draft; the preview shows them. Settings the "
                       "file does not list go back to their defaults. Choose Update settings to "
                       "keep them or Close to discard them.")
                        .arg(read.values.size());
  if (read.ignored > 0) message += tr(" %1 keys were ignored.").arg(read.ignored);
  const ThemeOptions options = draft_theme_options();
  if (background_requested(options) && window_->background_notice().size() > 0) {
    message += tr(" The background image file was not found.");
  }
  notice_->setText(message);
  return true;
}

std::filesystem::path ApplicationSettingsDialog::profiles_dir() const {
  return std::filesystem::path(window_->data_root()) / "dashboard" / "preferences" / "profiles" /
         account_;
}

QStringList ApplicationSettingsDialog::profile_names() const {
  QStringList names;
  std::error_code ec;
  for (const auto& entry : std::filesystem::directory_iterator(profiles_dir(), ec)) {
    if (entry.path().extension() == ".json") names << QString::fromStdString(entry.path().stem().string());
  }
  names.sort();
  return names;
}

bool ApplicationSettingsDialog::save_profile(const QString& name) {
  if (!valid_account_key(name.toStdString())) {
    notice_->setText(tr("A profile name uses letters, digits, - and _ (up to 64)."));
    return false;
  }
  std::error_code ec;
  std::filesystem::create_directories(profiles_dir(), ec);
  const QString path = QString::fromStdString((profiles_dir() / (name.toStdString() + ".json")).string());
  if (!export_to(path)) return false;
  notice_->setText(tr("Saved the profile %1.").arg(name));
  return true;
}

bool ApplicationSettingsDialog::load_profile(const QString& name) {
  if (!valid_account_key(name.toStdString())) return false;
  const QString path = QString::fromStdString((profiles_dir() / (name.toStdString() + ".json")).string());
  if (!import_from(path)) return false;
  notice_->setText(tr("Loaded the profile %1 as a draft. Choose Update settings to use it.").arg(name));
  return true;
}

bool ApplicationSettingsDialog::use_profile(const QString& name) {
  if (!load_profile(name)) return false;
  if (!update_settings()) return false;  // the notice says what was refused; the draft stays
  notice_->setText(tr("Using the profile %1.").arg(name));
  return true;
}

bool ApplicationSettingsDialog::delete_profile(const QString& name) {
  if (!valid_account_key(name.toStdString())) return false;
  if (!confirm(tr("Delete the profile %1?").arg(name))) return false;
  std::error_code ec;
  const bool removed = std::filesystem::remove(profiles_dir() / (name.toStdString() + ".json"), ec);
  notice_->setText(removed ? tr("Deleted the profile %1.").arg(name)
                           : tr("Could not delete the profile %1.").arg(name));
  return removed;
}

}  // namespace rp::dashboard
