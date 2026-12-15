#include <QMessageBox>
#include <QSignalBlocker>

#include <cmath>

#include "core/local_account.hpp"
#include "core/settings_store.hpp"
#include "core/status_bar_model.hpp"
#include "core/theme.hpp"
#include "screens/ca_settings/ca_settings_tabs.hpp"
#include "screens/ca_settings/ca_settings_widgets.hpp"

namespace rp::dashboard::ca_settings {

namespace {

QString title_case(std::string_view id) {
  QString text = QString::fromUtf8(id.data(), static_cast<qsizetype>(id.size()));
  if (!text.isEmpty()) text[0] = text[0].toUpper();
  return text;
}

int percent(double scale) { return static_cast<int>(std::lround(scale * 100.0)); }

}  // namespace

DashboardTab::DashboardTab(CaTransport* transport, QWidget* parent)
    : SettingsTabBase(transport, parent) {
  QVBoxLayout* card = nullptr;
  form_ = make_card(page_widget(), QStringLiteral("Dashboard preferences"), &card);
  page()->addWidget(form_);
  card->addWidget(muted_label(page_widget(), QStringLiteral(
      "This program's own preferences. The Workspace and Scope above do not apply to them.")));
  account_ = muted_label(page_widget(), QString());
  account_->setObjectName("caSettingsPrefAccount");
  card->addWidget(account_);

  auto* theme_row = add_field(card, page_widget(), QStringLiteral("Theme"),
                              QStringLiteral("Saved per account."));
  theme_ = new QComboBox(page_widget());
  theme_->setObjectName("caSettingsPrefTheme");
  for (const auto id : known_theme_ids()) {
    theme_->addItem(title_case(id), QString::fromUtf8(id.data(), static_cast<qsizetype>(id.size())));
  }
  theme_row->addWidget(theme_);
  theme_row->addStretch(1);

  auto* scale_row = add_field(card, page_widget(), QStringLiteral("Text size"),
                              QStringLiteral("Saved per account."));
  font_scale_ = new QSpinBox(page_widget());
  font_scale_->setObjectName("caSettingsPrefFontScale");
  font_scale_->setRange(percent(kMinFontScale), percent(kMaxFontScale));
  font_scale_->setSingleStep(percent(kFontScaleStep));
  font_scale_->setSuffix(QStringLiteral(" %"));
  font_scale_->setMinimumWidth(96);
  scale_row->addWidget(font_scale_);
  scale_row->addStretch(1);

  auto* panel_row = add_field(card, page_widget(), QStringLiteral("Panels"),
                              QStringLiteral("Restore the sidebar and task tray at startup."));
  sidebar_ = new QCheckBox(QStringLiteral("Hide the sidebar"), page_widget());
  sidebar_->setObjectName("caSettingsPrefSidebar");
  task_tray_ = new QCheckBox(QStringLiteral("Keep the task tray collapsed"), page_widget());
  task_tray_->setObjectName("caSettingsPrefTaskTray");
  panel_row->addWidget(sidebar_);
  panel_row->addWidget(task_tray_);
  panel_row->addStretch(1);

  auto* buttons = new QHBoxLayout();
  const auto button = [this, buttons](const char* text, const char* name) {
    auto* out = new QPushButton(QString::fromLatin1(text), page_widget());
    out->setObjectName(QString::fromLatin1(name));
    buttons->addWidget(out);
    return out;
  };
  save_ = button("Save", "caSettingsPrefSave");
  discard_ = button("Discard changes", "caSettingsPrefDiscard");
  defaults_ = button("Reset to default", "caSettingsPrefDefaults");
  reload_ = button("Reload settings", "caSettingsPrefReload");
  buttons->addStretch(1);
  card->addLayout(buttons);
  page()->addWidget(muted_label(page_widget(), QStringLiteral(
      "Window position and splitters are reset with Reset Layout in the command palette (Ctrl+K). "
      "The server launch form is on the Server screen.")));
  page()->addStretch(1);

  rows_ = {
      {"ui.theme", [this] { return theme_->currentData().toString().toStdString(); },
       [this](const std::string& value) {
         const int index = theme_->findData(qs(normalize_theme_id(value)));
         if (index >= 0) theme_->setCurrentIndex(index);
       },
       {}},
      {"ui.font_scale",
       [this] {
         return *coerce_preference(PreferenceType::kDouble,
                                   QString::number(font_scale_->value() / 100.0).toStdString());
       },
       [this](const std::string& value) {
         font_scale_->setValue(percent(QString::fromStdString(value).toDouble()));
       },
       {}},
      {"ui.sidebar_collapsed", [this] { return std::string(sidebar_->isChecked() ? "true" : "false"); },
       [this](const std::string& value) { sidebar_->setChecked(value == "true"); },
       {}},
      {"ui.task_tray_collapsed",
       [this] { return std::string(task_tray_->isChecked() ? "true" : "false"); },
       [this](const std::string& value) { task_tray_->setChecked(value == "true"); },
       {}},
  };

  connect(theme_, QOverload<int>::of(&QComboBox::currentIndexChanged), this,
          [this](int) { update_buttons(); });
  connect(font_scale_, QOverload<int>::of(&QSpinBox::valueChanged), this,
          [this](int) { update_buttons(); });
  connect(sidebar_, &QCheckBox::toggled, this, [this](bool) { update_buttons(); });
  connect(task_tray_, &QCheckBox::toggled, this, [this](bool) { update_buttons(); });
  connect(save_, &QPushButton::clicked, this, [this] { save(); });
  connect(discard_, &QPushButton::clicked, this, [this] { discard(); });
  connect(defaults_, &QPushButton::clicked, this, [this] { fill_defaults(); });
  connect(reload_, &QPushButton::clicked, this, [this] { reload(); });

  prompt_ = [this] {
    QMessageBox box(QMessageBox::Question, QStringLiteral("Unsaved preferences"),
                    QStringLiteral("The dashboard preferences have unsaved changes."),
                    QMessageBox::Save | QMessageBox::Discard | QMessageBox::Cancel, this);
    box.setObjectName("caSettingsUnsavedDialog");
    box.setDefaultButton(QMessageBox::Save);
    box.setEscapeButton(QMessageBox::Cancel);
    switch (box.exec()) {
      case QMessageBox::Save: return UnsavedChoice::kSave;
      case QMessageBox::Discard: return UnsavedChoice::kDiscard;
      default: return UnsavedChoice::kCancel;
    }
  };
  set_store(nullptr);
}

DashboardTab::~DashboardTab() {
  if (!store_) return;
  store_->unsubscribe(subscription_);
  store_->unsubscribe(account_subscription_);
}

void DashboardTab::set_catalog_accounts(LocalAccountStore* accounts, const std::string& operator_id,
                                        std::function<void(bool)> on_self_changed) {
  delete access_card_;
  access_card_ = nullptr;
  if (!accounts || accounts->broken() || accounts->accounts().empty() ||
      accounts->accounts().front().id != operator_id) return;

  QVBoxLayout* card = nullptr;
  access_card_ = make_card(page_widget(), tr("Reference access"), &card);
  page()->insertWidget(page()->count() - 1, access_card_);
  card->addWidget(muted_label(access_card_, tr(
      "Choose who can open References on this machine. Changes are saved immediately.")));
  for (const auto& account : accounts->accounts()) {
    const bool self = account.id == operator_id;
    auto* box = new QCheckBox(qs(account.name) + (self ? tr(" (you)") : QString()), access_card_);
    box->setObjectName("catalogAccess_" + qs(account.id));
    box->setChecked(account.catalog_access);
    card->addWidget(box);
    connect(box, &QCheckBox::toggled, this,
            [this, accounts, id = account.id, self, on_self_changed, box](bool enabled) {
      if (!accounts->set_catalog_access(id, enabled)) {
        const QSignalBlocker block(box);
        box->setChecked(!enabled);
        set_notice("Could not save reference access. Check the account file and try again.");
        return;
      }
      if (self && on_self_changed) on_self_changed(enabled);
      set_notice("Reference access saved.");
    });
  }
}

void DashboardTab::set_store(rp::dashboard::SettingsStore* store) {
  if (store_) {
    store_->unsubscribe(subscription_);
    store_->unsubscribe(account_subscription_);
  }
  store_ = store;
  form_->setEnabled(store_ != nullptr);
  if (!store_) {
    set_notice("No preference store in this window.");
    update_buttons();
    return;
  }
  // Another part of the dashboard changed a value (a shortcut, a reload, an account switch).
  subscription_ = store_->subscribe(
      [this](const std::string&, const std::string&) { sync(true); });
  account_subscription_ = store_->subscribe_account([this](const std::string&) { sync(true); });
  set_notice({});
  sync(false);
}

void DashboardTab::refresh() {
  ++generation_;
  sync(true);
}

void DashboardTab::sync(bool keep_edits) {
  if (!store_) return;
  const bool switched = store_->account() != shown_account_;
  shown_account_ = store_->account();
  account_->setText(qs("Account: " + shown_account_));
  account_->setToolTip(qs(store_->path().parent_path().string()));
  for (auto& row : rows_) {
    const std::string draft = row.draft();
    // An edit of a per-account value never carries over to another account.
    const bool edited =
        keep_edits && draft != row.baseline &&
        !(switched && store_->scope_of(row.key) == PreferenceScope::kAccount);
    row.show(store_->value(row.key));
    row.baseline = row.draft();
    if (edited) row.show(draft);
  }
  update_buttons();
}

bool DashboardTab::dirty() const {
  if (!store_) return false;
  for (const auto& row : rows_) {
    if (row.draft() != row.baseline) return true;
  }
  return false;
}

void DashboardTab::update_buttons() {
  const bool edited = dirty();
  save_->setEnabled(edited);
  discard_->setEnabled(edited);
}

bool DashboardTab::save() {
  if (!store_) return false;
  // Taken first: storing one value refreshes the others from the store.
  std::vector<std::pair<std::string, std::string>> edits;
  for (const auto& row : rows_) {
    if (row.draft() != row.baseline) edits.emplace_back(row.key, row.draft());
  }
  for (const auto& [key, draft] : edits) {
    const auto* definition = store_->definition(key);
    if (definition && definition->default_value == draft) {
      store_->reset_to_default(key);
    } else {
      store_->set_value(key, draft);
    }
  }
  const bool written = store_->save();
  sync(false);
  if (written) {
    set_notice("Preferences saved.", Tone::kOk);
  } else {
    set_notice("Could not write the preference files.", Tone::kError);
  }
  return written;
}

void DashboardTab::discard() {
  sync(false);
  set_notice({});
}

void DashboardTab::fill_defaults() {
  if (!store_) return;
  for (auto& row : rows_) {
    if (const auto* definition = store_->definition(row.key)) row.show(definition->default_value);
  }
  update_buttons();
  set_notice(dirty() ? "Defaults filled in. Save to apply them." : "Already at the defaults.");
}

void DashboardTab::reload() {
  if (!store_ || !confirm_leave()) return;
  store_->save();  // changes made outside this form (window, panels) are not lost
  const bool loaded = store_->reload();
  sync(false);
  if (loaded) {
    set_notice("Settings reloaded.", Tone::kOk);
  } else {
    set_notice("Could not read the preference files; showing the defaults.", Tone::kError);
  }
}

bool DashboardTab::confirm_leave() {
  if (!dirty()) return true;
  if (asking_) return false;  // the question is already on screen
  asking_ = true;
  const UnsavedChoice choice = prompt_();
  asking_ = false;
  if (choice == UnsavedChoice::kSave) return save();
  if (choice == UnsavedChoice::kCancel) return false;
  discard();
  return true;
}

}  // namespace rp::dashboard::ca_settings
