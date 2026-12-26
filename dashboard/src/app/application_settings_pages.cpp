// Application Settings: Startup and Profiles, Screen defaults, Display and Media, Reset.

#include <QCheckBox>
#include <QComboBox>
#include <QFileDialog>
#include <QFormLayout>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QImageReader>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QSpinBox>
#include <QTabWidget>
#include <QVBoxLayout>

#include <filesystem>
#include <system_error>

#include "app/application_settings_dialog.hpp"
#include "app/dashboard_logging.hpp"
#include "app/main_window.hpp"
#include "core/nav_desks.hpp"
#include "core/nav_registry.hpp"
#include "core/settings_transfer.hpp"
#include "core/theme_settings.hpp"
#include "ui/frame/layout_store.hpp"

namespace rp::dashboard {

namespace {

QLabel* hint_label(const QString& text) {
  auto* label = new QLabel(text);
  label->setObjectName("mutedLabel");
  label->setWordWrap(true);
  return label;
}

QString relaunch_suffix() { return QObject::tr(" (applies after relaunch)"); }

}  // namespace

void ApplicationSettingsDialog::build_startup_page() {
  auto* page = add_page(kStartupPage, tr("Startup and Profiles"));

  auto* account = new QGroupBox(tr("Active account"));
  auto* info = new QFormLayout(account);
  auto* name = new QLabel;
  name->setObjectName("settingsAccountName");
  name->setTextFormat(Qt::PlainText);
  // Signed in: a local account is in use, or the preferences belong to a named account (with
  // no account at all they are the machine's shared "local" file).
  const bool signed_in = window_->has_local_operator_ || account_ != SettingsStore::kLocalAccount;
  name->setText(window_->has_local_operator_ ? QString::fromStdString(window_->local_operator_.name)
                : signed_in                  ? QString::fromStdString(account_)
                                             : tr("Not signed in"));
  info->addRow(tr("Signed in as"), name);
  auto* scope_hint =
      hint_label(signed_in ? tr("Changes apply to this account and are remembered at next launch.")
                           : tr("No account is signed in. Changes are kept for this machine's "
                                "local profile and are remembered at next launch."));
  scope_hint->setObjectName("settingsScopeHint");
  info->addRow(scope_hint);
  page->addWidget(account);

  // Always shown: these rows are account rows once someone has signed in.
  auto* panels = new QGroupBox(tr("Dashboard panels"));
  auto* panel_box = new QVBoxLayout(panels);
  panel_box->addWidget(bound_check("ui.sidebar_collapsed", tr("Hide the navigation sidebar")));
  panel_box->addWidget(bound_check("ui.task_tray_collapsed", tr("Collapse the task tray")));
  std::vector<std::pair<QString, QString>> desks;
  for (const std::string& desk : desk_choices()) {
    desks.push_back({QString::fromStdString(desk_label(desk)), QString::fromStdString(desk)});
  }
  auto* desk_row = new QFormLayout;
  desk_row->addRow(tr("Sidebar desk"), bound_combo("ui.nav_desk", desks));
  panel_box->addLayout(desk_row);
  page->addWidget(panels);

  auto* startup = new QGroupBox(tr("Startup"));
  auto* form = new QFormLayout(startup);
  std::vector<std::pair<QString, QString>> screens = {{tr("Overview (default)"), QString()}};
  for (const auto& screen : default_screen_descriptors()) {
    screens.emplace_back(QString::fromStdString(screen.label), QString::fromStdString(screen.id));
  }
  form->addRow(tr("Start screen") + relaunch_suffix(), bound_combo("ui.startup_screen", screens));
  form->addRow(bound_check("ui.restore_last_screen",
                           tr("Reopen the screen I was on last") + relaunch_suffix()));
  form->addRow(hint_label(tr("When reopening is on, the start screen is used only when no last "
                             "screen was saved.")));
  auto* session_enabled = bound_check(
      "ui.session_restore.enabled",
      tr("Save application state on shutdown and restore on startup"));
  form->addRow(session_enabled);
  auto* session_scope = bound_combo(
      "ui.session_restore.scope",
      {{tr("Current tab only"), QStringLiteral("current_tab")},
       {tr("Current tab category"), QStringLiteral("current_category")},
       {tr("Whole application"), QStringLiteral("whole_app")}});
  form->addRow(tr("State restore scope"), session_scope);
  on_changed([this, session_scope] {
    session_scope->setEnabled(draft("ui.session_restore.enabled") == "true");
  });
  form->addRow(hint_label(
      tr("When enabled, closing the dashboard saves state and restores it on next launch "
         "for the active tab, every tab in the active sidebar category, or the whole "
         "application. Changes take effect on shutdown and next launch.")));
  page->addWidget(startup);

  // Profiles: named snapshots of the transferable settings, kept per account.
  auto* profiles = new QGroupBox(tr("Settings profiles"));
  auto* profile_box = new QVBoxLayout(profiles);
  auto* row = new QHBoxLayout;
  auto* list = new QComboBox;
  list->setObjectName("settingsProfiles");
  list->setMinimumWidth(200);
  auto* profile_name = new QLineEdit;
  profile_name->setObjectName("settingsProfileName");
  profile_name->setPlaceholderText(tr("New profile name"));
  row->addWidget(list, 1);
  row->addWidget(profile_name, 1);
  profile_box->addLayout(row);
  auto* buttons = new QHBoxLayout;
  auto button = [buttons](const QString& title, const char* object) {
    auto* b = new QPushButton(title);
    b->setObjectName(object);
    b->setAutoDefault(false);
    buttons->addWidget(b);
    return b;
  };
  auto* load = button(tr("Load"), "profileLoad");
  load->setToolTip(tr("Stage the profile as a draft to preview; Update settings keeps it"));
  auto* use = button(tr("Use"), "profileUse");
  use->setToolTip(tr("Load the profile and save it now"));
  auto* save_as = button(tr("Save as"), "profileSaveAs");
  auto* overwrite = button(tr("Update"), "profileUpdate");
  auto* remove = button(tr("Delete"), "profileDelete");
  buttons->addStretch();
  profile_box->addLayout(buttons);
  profile_box->addWidget(hint_label(
      tr("A profile holds the appearance and screen-default settings. Load stages it as a draft; "
         "choose Update settings to keep it. Use loads and saves it at once. Rows a profile does "
         "not hold go back to their defaults.")));
  page->addWidget(profiles);
  auto refill = [this, list] {
    const QString current = list->currentText();
    const QSignalBlocker block(list);
    list->clear();
    list->addItems(profile_names());
    list->setCurrentIndex(std::max(0, list->findText(current)));
  };
  refill();
  profiles_changed_ = refill;
  connect(load, &QPushButton::clicked, this, [this, list] {
    if (!list->currentText().isEmpty()) load_profile(list->currentText());
  });
  connect(use, &QPushButton::clicked, this, [this, list] {
    if (!list->currentText().isEmpty()) use_profile(list->currentText());
  });
  connect(save_as, &QPushButton::clicked, this, [this, profile_name, list, refill] {
    const QString name = profile_name->text().trimmed();
    if (profile_names().contains(name) && !confirm(tr("Replace the profile %1?").arg(name))) return;
    if (save_profile(name)) {
      profile_name->clear();
      refill();
      list->setCurrentIndex(list->findText(name));
    }
  });
  connect(overwrite, &QPushButton::clicked, this, [this, list] {
    const QString name = list->currentText();
    if (!name.isEmpty() && confirm(tr("Replace the profile %1 with the current settings?").arg(name))) {
      save_profile(name);
    }
  });
  connect(remove, &QPushButton::clicked, this, [this, list, refill] {
    if (!list->currentText().isEmpty() && delete_profile(list->currentText())) refill();
  });
  on_changed([list, load, use, overwrite, remove] {
    const bool any = list->count() > 0;
    load->setEnabled(any);
    use->setEnabled(any);
    overwrite->setEnabled(any);
    remove->setEnabled(any);
  });
  page->addStretch();
}

void ApplicationSettingsDialog::build_screen_defaults_page() {
  auto* page = add_page(kScreenDefaultsPage, tr("Screen defaults"));
  page->addWidget(hint_label(
      tr("What a screen shows the first time it opens. Once you change a filter on the screen "
         "itself, the screen remembers that instead; \"Reset window layout and screen filters\" "
         "on the Reset page forgets those choices so these defaults apply again.")));

  // One section per screen; "Use this screen's current choices" copies what it last saved.
  auto section = [this, page](const QString& title, const char* screen_id,
                              const std::vector<std::pair<const char*, QWidget*>>& rows,
                              const std::vector<const char*>& names) {
    auto* box = new QGroupBox(title);
    auto* form = new QFormLayout(box);
    for (const auto& [label, widget] : rows) {
      if (label) {
        form->addRow(tr(label), widget);
      } else {
        form->addRow(widget);
      }
    }
    auto* copy = new QPushButton(tr("Use this screen's current choices"));
    copy->setObjectName(QStringLiteral("screenDefaultsCopy_%1").arg(screen_id));
    copy->setAutoDefault(false);
    form->addRow(copy);
    connect(copy, &QPushButton::clicked, this, [this, screen_id, names] {
      int copied = 0;
      for (const char* name : names) {
        const std::string key = std::string("screen_defaults.") + screen_id + "." + name;
        const auto* row = store_->definition(key);
        auto saved_value = common::LayoutStore::saved_filter_text(screen_id, name);
        if (!row || !saved_value) continue;
        std::string value = saved_value->toStdString();
        if (row->type == PreferenceType::kBool) value = (value == "true") ? "true" : "false";
        if (!accept_preference(*row, value)) continue;
        set_draft(key, value);
        ++copied;
      }
      notice_->setText(copied > 0 ? tr("Copied %1 choices from the screen.").arg(copied)
                                  : tr("That screen has no saved choices yet."));
    });
    page->addWidget(box);
  };

  section(tr("Tasks"), "tasks",
          {{"Status", bound_combo("screen_defaults.tasks.status",
                                  {{tr("All statuses"), "all"},
                                   {tr("Pending"), "pending"},
                                   {tr("In progress"), "in_progress"},
                                   {tr("Done"), "done"},
                                   {tr("Rejected"), "rejected"}})},
           {nullptr, bound_check("screen_defaults.tasks.unread_only", tr("Unread only"))}},
          {"status", "unread_only"});
  section(tr("Job Queue"), "jobs",
          {{"Status", bound_combo("screen_defaults.jobs.status", {{tr("All"), "0"},
                                                                  {tr("Pending"), "1"},
                                                                  {tr("Kept"), "2"},
                                                                  {tr("Rejected"), "3"}})}},
          {"status"});
  section(tr("Media"), "media",
          {{"Kind", bound_combo("screen_defaults.media.kind", {{tr("All kinds"), ""},
                                                               {tr("Image"), "image"},
                                                               {tr("Video"), "video"},
                                                               {tr("Model"), "model"}})},
           {nullptr, bound_check("screen_defaults.media.unreviewed", tr("Unreviewed only"))}},
          {"kind", "unreviewed"});
  section(tr("Library"), "library",
          {{nullptr, bound_check("screen_defaults.library.issues_only", tr("Only items with issues"))}},
          {"issues_only"});
  page->addStretch();
}

void ApplicationSettingsDialog::build_display_page() {
  auto* page = add_page(kDisplayPage, tr("Display and Media"));

  auto* media = new QGroupBox(tr("Thumbnails"));
  auto* form = new QFormLayout(media);
  form->addRow(tr("Default thumbnail size"), bound_spin("ui.thumbnail_px", 64, 512, tr(" px")));
  form->addRow(hint_label(tr("Used by a Review library that has no size of its own yet.")));
  page->addWidget(media);

  auto* player_box = new QGroupBox(tr("Video player"));
  auto* player_form = new QFormLayout(player_box);
  auto* wheel_row = new QHBoxLayout;
  auto* wheel_spin = bound_spin("ui.extract_wheel_seek_ms", 10, 60000, tr(" ms"));
  wheel_spin->setObjectName("displayExtractWheelSeekSpin");
  wheel_spin->setSingleStep(50);
  auto* wheel_preset = new QComboBox;
  wheel_preset->setObjectName("displayExtractWheelSeekPreset");
  const std::vector<std::pair<QString, int>> presets = {
      {tr("1 frame (~42 ms)"), 42},
      {tr("100 ms (default)"), 100},
      {tr("250 ms"), 250},
      {tr("500 ms (0.5 s)"), 500},
      {tr("1 s"), 1000},
      {tr("2 s"), 2000},
      {tr("5 s"), 5000},
      {tr("10 s"), 10000},
      {tr("30 s"), 30000},
      {tr("60 s"), 60000},
      {tr("Custom"), -1},
  };
  for (const auto& [label, ms] : presets) {
    wheel_preset->addItem(label, ms);
  }
  bind("ui.extract_wheel_seek_ms", [this, wheel_preset] {
    const int ms = QString::fromStdString(draft("ui.extract_wheel_seek_ms")).toInt();
    int idx = wheel_preset->findData(ms);
    if (idx < 0) idx = wheel_preset->findData(-1);
    if (idx >= 0) wheel_preset->setCurrentIndex(idx);
  });
  connect(wheel_preset, qOverload<int>(&QComboBox::currentIndexChanged), this,
          [this, wheel_preset](int idx) {
            if (refreshing_ || idx < 0) return;
            const int ms = wheel_preset->itemData(idx).toInt();
            if (ms > 0) set_draft("ui.extract_wheel_seek_ms", std::to_string(ms));
          });
  wheel_row->addWidget(wheel_spin);
  wheel_row->addWidget(wheel_preset);
  wheel_row->addStretch(1);
  player_form->addRow(tr("Extract player scroll seek"), wheel_row);
  player_form->addRow(hint_label(
      tr("How much one mouse wheel step changes the current playtime in the Extract tab's "
         "video player. Hold Shift while scrolling for 10×.")));
  page->addWidget(player_box);

  // The same background rows as Appearance (global image); the full controls live there.
  auto* background = new QGroupBox(tr("Window background image"));
  auto* bg_form = new QFormLayout(background);
  auto* path_row = new QHBoxLayout;
  auto* path = bound_line("ui.background.path", tr("No image"));
  path->setObjectName("displayBackgroundPath");
  auto* browse = new QPushButton(tr("Browse…"));
  browse->setAutoDefault(false);
  path_row->addWidget(path, 1);
  path_row->addWidget(browse);
  bg_form->addRow(bound_check("ui.background.enabled", tr("Show a background image")));
  bg_form->addRow(tr("Image"), path_row);
  bg_form->addRow(hint_label(tr("Per-theme images, fit, opacity and dimming are on the Appearance "
                                "and Themes page. The file stays where it is; only its path is "
                                "stored.")));
  connect(browse, &QPushButton::clicked, this, [this] {
    const QString file = pick_file(false, tr("Choose a background image"));
    if (!file.isEmpty()) set_draft("ui.background.path", file.toStdString());
  });
  page->addWidget(background);
  page->addStretch();
}

void ApplicationSettingsDialog::build_reset_page() {
  auto* page = add_page(kResetPage, tr("Reset"));
  page->addWidget(hint_label(tr("Each action asks first. Settings resets are staged as a draft "
                                "until you choose Update settings; the layout, profile, cache and "
                                "log actions happen at once.")));
  auto group = [page](const QString& title) {
    auto* box = new QGroupBox(title);
    auto* layout = new QVBoxLayout(box);
    page->addWidget(box);
    return layout;
  };
  auto add = [](QVBoxLayout* layout, const QString& title, const char* object, const QString& detail) {
    auto* row = new QHBoxLayout;
    auto* button = new QPushButton(title);
    button->setObjectName(object);
    button->setAutoDefault(false);
    button->setMinimumWidth(300);
    row->addWidget(button);
    row->addWidget(hint_label(detail), 1);
    layout->addLayout(row);
    return button;
  };
  auto* staged = group(tr("Settings (staged until Update settings)"));
  auto* appearance = add(staged, tr("Reset appearance"), "resetAppearance",
                         tr("Theme, accent, colours, fonts, density, corners and background."));
  auto* screen_defaults = add(staged, tr("Reset screen defaults"), "resetScreenDefaults",
                              tr("What Tasks, Job Queue, Media and Library show when they first "
                                 "open."));
  auto* shortcuts = add(staged, tr("Reset shortcuts"), "resetShortcuts", tr("Every global shortcut."));
  auto* everything = add(staged, tr("Reset all settings"), "resetEverything",
                         tr("Every setting on these pages, for this account."));
  auto* now = group(tr("Layout, profiles, caches and logs (at once)"));
  auto* layout_reset = add(now, tr("Reset window layout and screen filters"), "resetLayout",
                           tr("Window size, splitters, the sidebar and the filters each screen "
                              "remembered. Open screens clear their filters now; from the next "
                              "launch they open with their screen defaults."));
  auto* profiles = add(now, tr("Delete all profiles"), "resetProfiles",
                       tr("Removes every saved settings profile of this account."));
  auto* thumbs = add(now, tr("Clear thumbnail cache"), "resetThumbnails",
                     tr("Drops Review's cached thumbnails, in memory and on disk; they are made "
                        "again as you browse."));
  auto* logs = add(now, tr("Delete log files"), "resetLogs",
                   tr("Removes the dashboard's saved log files from this machine."));
  page->addStretch();

  auto stage_defaults = [this](const std::function<bool(const std::string&)>& match) {
    bool appearance_changed = false;
    for (auto& [key, value] : draft_) {
      const auto* row = store_->definition(key);
      if (!row || !match(key)) continue;
      value = row->default_value;
      appearance_changed |= is_appearance_key(key);
    }
    refresh_controls();
    if (appearance_changed) preview();
    notice_->setText(tr("Defaults selected. Choose Update settings to save them."));
  };
  connect(appearance, &QPushButton::clicked, this, [this, stage_defaults] {
    if (confirm(tr("Reset the appearance settings to their defaults?"))) {
      stage_defaults([](const std::string& key) { return is_appearance_key(key); });
    }
  });
  connect(screen_defaults, &QPushButton::clicked, this, [this, stage_defaults] {
    if (confirm(tr("Reset every screen default?"))) {
      stage_defaults([](const std::string& key) { return key.rfind("screen_defaults.", 0) == 0; });
    }
  });
  connect(shortcuts, &QPushButton::clicked, this, [this, stage_defaults] {
    if (confirm(tr("Reset every global shortcut?"))) {
      stage_defaults([](const std::string& key) { return key.rfind("ui.shortcuts.", 0) == 0; });
    }
  });
  connect(everything, &QPushButton::clicked, this, [this, stage_defaults] {
    if (confirm(tr("Reset all settings on these pages to their defaults?"))) {
      stage_defaults([](const std::string&) { return true; });
    }
  });
  connect(layout_reset, &QPushButton::clicked, this, [this] {
    if (!confirm(tr("Reset the window layout and forget every screen's saved filters?"))) return;
    window_->reset_layout();
    // reset_layout writes the sidebar row itself; keep this dialog in step without touching
    // other drafts.
    const std::string key = "ui.sidebar_collapsed";
    if (saved_.count(key)) {
      const std::string now_saved = store_->value(key);
      if (draft_[key] == saved_[key]) draft_[key] = now_saved;
      saved_[key] = now_saved;
      refresh_controls();
    }
    notice_->setText(tr("Window layout and screen filters reset."));
  });
  connect(profiles, &QPushButton::clicked, this, [this] {
    const QStringList names = profile_names();
    if (names.isEmpty()) {
      notice_->setText(tr("There are no saved profiles."));
      return;
    }
    if (!confirm(tr("Delete all %1 saved profiles?").arg(names.size()))) return;
    int removed = 0;
    for (const QString& name : names) {
      std::error_code ec;
      if (std::filesystem::remove(profiles_dir() / (name.toStdString() + ".json"), ec)) ++removed;
    }
    if (profiles_changed_) profiles_changed_();
    refresh_controls();
    notice_->setText(tr("Deleted %1 profiles.").arg(removed));
  });
  connect(thumbs, &QPushButton::clicked, this, [this] {
    if (!confirm(tr("Clear the thumbnail cache?"))) return;
    const int removed = window_->clear_thumbnail_caches();
    notice_->setText(tr("Thumbnail cache cleared (%1 files on disk).").arg(removed));
  });
  connect(logs, &QPushButton::clicked, this, [this] {
    if (!confirm(tr("Delete the dashboard's log files?"))) return;
    const int removed = dashboard_logging::clear_logs(window_->data_root());
    notice_->setText(tr("Deleted %1 log files.").arg(removed));
  });
}

}  // namespace rp::dashboard
