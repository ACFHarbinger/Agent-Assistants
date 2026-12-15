#include "app/main_window.hpp"
#include "core/status_bar_model.hpp"
#include "core/theme.hpp"

#include <functional>
#include <memory>

#include <QCheckBox>
#include <QComboBox>
#include <QDialog>
#include <QFormLayout>
#include <QGroupBox>
#include <QHeaderView>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QScrollArea>
#include <QSpinBox>
#include <QTabWidget>
#include <QTreeWidget>
#include <QVBoxLayout>

namespace rp::dashboard {
namespace {

QVBoxLayout* add_page(QTabWidget* tabs, const QString& title) {
  auto* scroll = new QScrollArea;
  scroll->setWidgetResizable(true);
  scroll->setFrameShape(QFrame::NoFrame);
  auto* body = new QWidget;
  auto* layout = new QVBoxLayout(body);
  layout->setSpacing(16);
  scroll->setWidget(body);
  tabs->addTab(scroll, title);
  return layout;
}

void add_shortcuts(QTabWidget* tabs, const std::vector<ShortcutGroup>& groups) {
  auto* page = add_page(tabs, QObject::tr("Shortcuts"));
  auto* search = new QLineEdit;
  search->setPlaceholderText(QObject::tr("Search actions or keys"));
  page->addWidget(search);
  auto* tree = new QTreeWidget;
  tree->setHeaderLabels({QObject::tr("Action"), QObject::tr("Shortcut")});
  tree->header()->setStretchLastSection(false);
  tree->header()->setSectionResizeMode(0, QHeaderView::Stretch);
  tree->header()->setSectionResizeMode(1, QHeaderView::ResizeToContents);
  for (const auto& group : groups) {
    auto* section = new QTreeWidgetItem(tree, {QString::fromStdString(group.title)});
    for (const auto& item : group.items) {
      new QTreeWidgetItem(section, {QString::fromStdString(item.description),
                                    QString::fromStdString(item.keys)});
    }
  }
  tree->expandAll();
  page->addWidget(tree, 1);
  QObject::connect(search, &QLineEdit::textChanged, tree, [tree](const QString& query) {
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
}

struct Field {
  std::string key;
  std::function<QString()> read;
  std::function<void(QString)> show;
  QString baseline;
};

}  // namespace

void MainWindow::open_application_settings() {
  if (!settings_) return;
  auto* dialog = new QDialog(this);
  dialog->setObjectName("applicationSettings");
  dialog->setStyleSheet("QGroupBox QLabel, QGroupBox QCheckBox { background: transparent; }");
  dialog->setAttribute(Qt::WA_DeleteOnClose);
  dialog->setWindowTitle(tr("Application Settings"));
  dialog->resize(850, 580);
  auto* layout = new QVBoxLayout(dialog);
  layout->setContentsMargins(20, 20, 20, 20);
  layout->setSpacing(14);
  auto* heading = new QLabel(dialog->windowTitle());
  heading->setObjectName("statValue");
  layout->addWidget(heading);
  auto* tabs = new QTabWidget;
  layout->addWidget(tabs, 1);
  auto* account = add_page(tabs, tr("Account and Layout"));
  auto* profile = new QGroupBox(tr("Active account"));
  auto* info = new QFormLayout(profile);
  const auto id = settings_->account();
  auto* name = new QLabel;
  name->setTextFormat(Qt::PlainText);
  name->setText(QString::fromStdString(has_local_operator_ ? local_operator_.name : id));
  info->addRow(tr("Signed in as"), name);
  auto* hint = new QLabel(tr("Changes apply to this account and are remembered at next launch."));
  hint->setWordWrap(true);
  info->addRow(hint);
  account->addWidget(profile);

  auto fields = std::make_shared<std::vector<Field>>();
  auto* panels = new QGroupBox(tr("Dashboard panels"));
  auto* controls = new QVBoxLayout(panels);
  auto panel = [&](const char* key, const QString& title) {
    if (settings_->scope_of(key) != PreferenceScope::kAccount) return;
    auto* box = new QCheckBox(title);
    box->setObjectName(key);
    controls->addWidget(box);
    fields->push_back({key, [box] { return box->isChecked() ? "true" : "false"; },
                       [box](QString v) { box->setChecked(v == "true"); }, {}});
  };
  panel("ui.sidebar_collapsed", tr("Hide the navigation sidebar"));
  panel("ui.task_tray_collapsed", tr("Collapse the task tray"));
  account->addWidget(panels);
  panels->setVisible(controls->count() > 0);
  account->addStretch();

  auto* appearance = add_page(tabs, tr("Appearance and Themes"));
  auto* style = new QGroupBox(tr("Dashboard appearance"));
  auto* form = new QFormLayout(style);
  auto* theme = new QComboBox;
  theme->setObjectName("ui.theme");
  for (int i = 0; i < theme_box_->count(); ++i)
    theme->addItem(theme_box_->itemText(i), theme_box_->itemData(i));
  form->addRow(tr("Theme"), theme);
  auto* scale = new QSpinBox;
  scale->setObjectName("ui.font_scale");
  scale->setRange(qRound(kMinFontScale * 100), qRound(kMaxFontScale * 100));
  scale->setSuffix("%");
  form->addRow(tr("Text size"), scale);
  fields->push_back({"ui.theme", [theme] { return theme->currentData().toString(); },
                     [theme](QString v) {
                       const auto key = normalize_theme_id(v.toStdString());
                       theme->setCurrentIndex(theme->findData(QString::fromStdString(key)));
                     }, {}});
  fields->push_back({"ui.font_scale", [scale] { return QString::number(scale->value() / 100.0); },
                     [scale](QString v) { scale->setValue(qRound(v.toDouble() * 100)); }, {}});
  appearance->addWidget(style);
  appearance->addStretch();
  add_shortcuts(tabs, collect_shortcut_groups());

  auto* notice = new QLabel;
  notice->setWordWrap(true);
  layout->addWidget(notice);
  auto* footer = new QHBoxLayout;
  layout->addLayout(footer);
  auto action = [footer](const QString& title, const char* key) {
    auto* button = new QPushButton(title);
    button->setObjectName(key);
    button->setAutoDefault(false);
    footer->addWidget(button, 1);
    return button;
  };
  auto* reset = action(tr("Reset to defaults"), "settingsDefaults");
  auto* reload = action(tr("Reload settings"), "settingsReload");
  auto* close = action(tr("Close"), "settingsClose");
  auto* apply = action(tr("Update settings"), "settingsUpdate");
  apply->setProperty("role", "primary");
  auto sync = [this, fields](bool defaults) {
    for (auto& field : *fields) {
      field.show(QString::fromStdString(defaults ? settings_->definition(field.key)->default_value
                                                : settings_->value(field.key)));
      if (!defaults) field.baseline = field.read();
    }
  };
  sync(false);
  auto show_draft = [notice] { notice->setText(tr("Choose Update settings to save your changes.")); };
  connect(theme, &QComboBox::currentIndexChanged, dialog, show_draft);
  connect(scale, &QSpinBox::valueChanged, dialog, show_draft);
  for (auto* box : panels->findChildren<QCheckBox*>())
    connect(box, &QCheckBox::toggled, dialog, show_draft);
  connect(close, &QPushButton::clicked, dialog, &QDialog::reject);
  connect(reset, &QPushButton::clicked, dialog, [sync, notice] {
    sync(true);
    notice->setText(tr("Defaults selected. Choose Update settings to save them."));
  });
  connect(reload, &QPushButton::clicked, dialog, [this, sync, notice] {
    if (!settings_->save() || !settings_->reload()) {
      notice->setText(tr("Could not reload preferences. Your edits are still here."));
      return;
    }
    sync(false);
    notice->setText(tr("Settings reloaded."));
  });
  connect(apply, &QPushButton::clicked, dialog, [this, fields, sync, id, notice] {
    if (settings_->account() != id) return;
    for (const auto& field : *fields) {
      const auto draft = field.read();
      if (draft == field.baseline) continue;
      if (draft.toStdString() == settings_->definition(field.key)->default_value)
        settings_->reset_to_default(field.key);
      else
        settings_->set_value(field.key, draft.toStdString());
    }
    if (!settings_->save()) {
      notice->setText(tr("Changes are active but could not be saved. Try again."));
      return;
    }
    sync(false);
    notice->setText(tr("Settings saved."));
  });
  const int subscription = settings_->subscribe_account([dialog](const std::string&) {
    dialog->reject();
  });
  connect(dialog, &QObject::destroyed, [store = settings_, subscription] {
    store->unsubscribe(subscription);
  });
  dialog->open();
}

}  // namespace rp::dashboard
