// Application Settings: System and Logging, and Shortcuts.

#include <QCheckBox>
#include <QComboBox>
#include <QDesktopServices>
#include <QDir>
#include <QFormLayout>
#include <QGridLayout>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QKeySequence>
#include <QKeySequenceEdit>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QSignalBlocker>
#include <QTreeWidget>
#include <QUrl>
#include <QVBoxLayout>

#include "app/application_settings_dialog.hpp"
#include "app/dashboard_logging.hpp"
#include "app/main_window.hpp"
#include "core/global_shortcuts.hpp"

namespace rp::dashboard {

namespace {

QLabel* muted(const QString& text) {
  auto* label = new QLabel(text);
  label->setObjectName("mutedLabel");
  label->setWordWrap(true);
  return label;
}

QString scope_label(PreferenceScope scope) {
  switch (scope) {
    case PreferenceScope::kAccount: return QObject::tr("Account");
    case PreferenceScope::kSession: return QObject::tr("Session");
    case PreferenceScope::kDevice: break;
  }
  return QObject::tr("This machine");
}

}  // namespace

void ApplicationSettingsDialog::build_system_page() {
  auto* page = add_page(kSystemPage, tr("System and Logging"));
  auto* logging = new QGroupBox(tr("Logging"));
  auto* form = new QFormLayout(logging);
  form->addRow(tr("Log detail"), bound_combo("logging.level", {{tr("Default"), "default"},
                                                              {tr("Everything (debug)"), "debug"},
                                                              {tr("Information and above"), "info"},
                                                              {tr("Warnings and errors"), "warning"},
                                                              {tr("Errors only"), "error"}}));
  form->addRow(bound_check("logging.to_file",
                           tr("Also write the log to a file (applies after relaunch)")));
  const QString dir = QString::fromStdString(dashboard_logging::log_dir(window_->data_root()).string());
  auto* where = new QLabel(dir);
  where->setTextFormat(Qt::PlainText);
  where->setTextInteractionFlags(Qt::TextSelectableByMouse);
  form->addRow(tr("Log folder"), where);
  auto* open = new QPushButton(tr("Open log folder"));
  open->setObjectName("openLogFolder");
  open->setAutoDefault(false);
  form->addRow(open);
  form->addRow(muted(tr("Up to five files of 1 MB each are kept. These settings belong to this "
                        "machine, not the account.")));
  connect(open, &QPushButton::clicked, this, [this, dir] {
    QDir().mkpath(dir);
    if (!QDesktopServices::openUrl(QUrl::fromLocalFile(dir))) {
      notice_->setText(tr("Could not open %1.").arg(dir));
    }
  });
  page->addWidget(logging);

  auto* effective = new QGroupBox(tr("Effective settings"));
  auto* effective_box = new QVBoxLayout(effective);
  effective_box->addWidget(muted(tr("What the dashboard is using now, and where each value comes "
                                    "from. Rows left at their default show \"default\".")));
  effective_table_ = new QTreeWidget;
  effective_table_->setObjectName("effectiveSettings");
  effective_table_->setRootIsDecorated(false);
  effective_table_->setHeaderLabels({tr("Setting"), tr("Value"), tr("Kept for"), tr("Source")});
  effective_table_->header()->setSectionResizeMode(0, QHeaderView::ResizeToContents);
  effective_table_->setMinimumHeight(260);
  effective_box->addWidget(effective_table_, 1);
  page->addWidget(effective, 1);
  refresh_effective_table();
}

void ApplicationSettingsDialog::refresh_effective_table() {
  if (!effective_table_) return;
  effective_table_->clear();
  for (const auto& row : store_->definitions()) {
    if (!saved_.count(row.key)) continue;
    const bool set = store_->contains(row.key);
    // Unset colour and per-theme rows are noise here; show them once someone sets them.
    if (!set && (row.key.rfind("ui.colors.", 0) == 0 || row.key.rfind("ui.shortcuts.", 0) == 0)) {
      continue;
    }
    new QTreeWidgetItem(effective_table_,
                        {QString::fromStdString(row.label.empty() ? row.key : row.label),
                         QString::fromStdString(store_->value(row.key)), scope_label(row.scope),
                         set ? tr("set") : tr("default")});
  }
}

void ApplicationSettingsDialog::build_shortcuts_page() {
  auto* page = add_page(kShortcutsPage, tr("Shortcuts"));

  auto* editable = new QGroupBox(tr("Global shortcuts"));
  auto* grid = new QGridLayout(editable);
  grid->setColumnStretch(0, 1);
  int row = 0;
  for (const auto& action : global_shortcut_actions()) {
    const std::string key = shortcut_preference_key(action.id);
    add_page_key(kShortcutsPage, key);
    auto* label = new QLabel(tr(action.description));
    auto* first = new QKeySequenceEdit;
    first->setObjectName(QStringLiteral("shortcut_%1").arg(action.id));
    first->setMaximumSequenceLength(1);
    auto* second = new QKeySequenceEdit;
    second->setObjectName(QStringLiteral("shortcutAlt_%1").arg(action.id));
    second->setMaximumSequenceLength(1);
    auto* reset = new QPushButton(tr("Reset"));
    reset->setObjectName(QStringLiteral("shortcutReset_%1").arg(action.id));
    reset->setAutoDefault(false);
    grid->addWidget(label, row, 0);
    grid->addWidget(first, row, 1);
    grid->addWidget(second, row, 2);
    grid->addWidget(reset, row, 3);
    ++row;
    const std::string defaults = action.default_keys;
    // The two editors stage "first; second"; the stock keys stage as empty (the default).
    auto stage = [this, key, defaults, first, second] {
      std::vector<std::string> parts;
      for (auto* edit : {first, second}) {
        const QString text = edit->keySequence().toString(QKeySequence::PortableText);
        if (!text.isEmpty()) parts.push_back(text.toStdString());
      }
      std::string joined = join_shortcut_keys(parts);
      if (joined == defaults) joined.clear();
      if (joined.empty() && parts.empty()) joined = "none";
      set_draft(key, joined);
    };
    connect(first, &QKeySequenceEdit::editingFinished, this, [this, stage] { if (!refreshing_) stage(); });
    connect(second, &QKeySequenceEdit::editingFinished, this, [this, stage] { if (!refreshing_) stage(); });
    connect(reset, &QPushButton::clicked, this, [this, key] { set_draft(key, ""); });
    bind(key, [this, key, defaults, first, second, reset] {
      std::string text = draft(key);
      reset->setEnabled(!text.empty());
      if (text.empty()) text = defaults;
      const auto parts = text == "none" ? std::vector<std::string>{} : split_shortcut_keys(text);
      const QSignalBlocker block_first(first);
      const QSignalBlocker block_second(second);
      first->setKeySequence(parts.size() > 0 ? QKeySequence::fromString(QString::fromStdString(parts[0]), QKeySequence::PortableText) : QKeySequence());
      second->setKeySequence(parts.size() > 1 ? QKeySequence::fromString(QString::fromStdString(parts[1]), QKeySequence::PortableText) : QKeySequence());
    });
  }
  auto* reset_all = new QPushButton(tr("Reset all shortcuts"));
  reset_all->setObjectName("shortcutResetAll");
  reset_all->setAutoDefault(false);
  grid->addWidget(reset_all, row, 0);
  connect(reset_all, &QPushButton::clicked, this, [this] {
    for (const auto& action : global_shortcut_actions()) draft_[shortcut_preference_key(action.id)] = "";
    for (const auto& action : screen_shortcut_actions()) draft_[shortcut_preference_key(action.id)] = "";
    after_draft_change("ui.shortcuts");
  });
  auto* conflicts = muted({});
  conflicts->setObjectName("shortcutConflicts");
  grid->addWidget(conflicts, row + 1, 0, 1, 4);
  on_changed([this, conflicts] {
    QStringList found;
    conflicts->setText(shortcut_conflicts(&found)
                           ? tr("Two actions share a shortcut: %1. Update settings is refused "
                                "until they differ.").arg(found.join("; "))
                           : QString());
  });
  page->addWidget(editable);

  auto* screen_box = new QGroupBox(tr("Screen shortcuts"));
  auto* screen_grid = new QGridLayout(screen_box);
  screen_grid->setColumnStretch(0, 1);
  int screen_row = 0;
  for (const auto& action : screen_shortcut_actions()) {
    const std::string key = shortcut_preference_key(action.id);
    add_page_key(kShortcutsPage, key);
    auto* label = new QLabel(tr(action.description));
    auto* first = new QKeySequenceEdit;
    first->setObjectName(QStringLiteral("shortcut_%1").arg(action.id));
    first->setMaximumSequenceLength(1);
    auto* second = new QKeySequenceEdit;
    second->setObjectName(QStringLiteral("shortcutAlt_%1").arg(action.id));
    second->setMaximumSequenceLength(1);
    auto* reset = new QPushButton(tr("Reset"));
    reset->setObjectName(QStringLiteral("shortcutReset_%1").arg(action.id));
    reset->setAutoDefault(false);
    screen_grid->addWidget(label, screen_row, 0);
    screen_grid->addWidget(first, screen_row, 1);
    screen_grid->addWidget(second, screen_row, 2);
    screen_grid->addWidget(reset, screen_row, 3);
    ++screen_row;
    const std::string defaults = action.default_keys;
    auto stage = [this, key, defaults, first, second] {
      std::vector<std::string> parts;
      for (auto* edit : {first, second}) {
        const QString text = edit->keySequence().toString(QKeySequence::PortableText);
        if (!text.isEmpty()) parts.push_back(text.toStdString());
      }
      std::string joined = join_shortcut_keys(parts);
      if (joined == defaults) joined.clear();
      if (joined.empty() && parts.empty()) joined = "none";
      set_draft(key, joined);
    };
    connect(first, &QKeySequenceEdit::editingFinished, this, [this, stage] { if (!refreshing_) stage(); });
    connect(second, &QKeySequenceEdit::editingFinished, this, [this, stage] { if (!refreshing_) stage(); });
    connect(reset, &QPushButton::clicked, this, [this, key] { set_draft(key, ""); });
    bind(key, [this, key, defaults, first, second, reset] {
      std::string text = draft(key);
      reset->setEnabled(!text.empty());
      if (text.empty()) text = defaults;
      const auto parts = text == "none" ? std::vector<std::string>{} : split_shortcut_keys(text);
      const QSignalBlocker block_first(first);
      const QSignalBlocker block_second(second);
      first->setKeySequence(parts.size() > 0 ? QKeySequence::fromString(QString::fromStdString(parts[0]), QKeySequence::PortableText) : QKeySequence());
      second->setKeySequence(parts.size() > 1 ? QKeySequence::fromString(QString::fromStdString(parts[1]), QKeySequence::PortableText) : QKeySequence());
    });
  }
  page->addWidget(screen_box);

  auto* listed = new QGroupBox(tr("All shortcuts"));
  auto* listed_box = new QVBoxLayout(listed);
  auto* search = new QLineEdit;
  search->setPlaceholderText(tr("Search actions or keys"));
  listed_box->addWidget(search);
  auto* tree = new QTreeWidget;
  tree->setObjectName("shortcutTree");
  tree->setHeaderLabels({tr("Action"), tr("Shortcut")});
  tree->header()->setStretchLastSection(false);
  tree->header()->setSectionResizeMode(0, QHeaderView::Stretch);
  tree->header()->setSectionResizeMode(1, QHeaderView::ResizeToContents);
  tree->setMinimumHeight(260);
  for (const auto& group : window_->collect_shortcut_groups()) {
    auto* section = new QTreeWidgetItem(tree, {QString::fromStdString(group.title)});
    for (const auto& item : group.items) {
      new QTreeWidgetItem(section, {QString::fromStdString(item.description),
                                    QString::fromStdString(item.keys)});
    }
  }
  tree->expandAll();
  listed_box->addWidget(tree, 1);
  connect(search, &QLineEdit::textChanged, tree, [tree](const QString& query) {
    for (int i = 0; i < tree->topLevelItemCount(); ++i) {
      auto* group = tree->topLevelItem(i);
      bool visible = false;
      for (int j = 0; j < group->childCount(); ++j) {
        auto* item = group->child(j);
        const bool match = (item->text(0) + " " + item->text(1)).contains(query, Qt::CaseInsensitive);
        item->setHidden(!match);
        visible |= match;
      }
      group->setHidden(!visible);
      group->setExpanded(true);
    }
  });
  page->addWidget(listed, 1);
}

}  // namespace rp::dashboard
