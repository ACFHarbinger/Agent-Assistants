// ca-settings Agents & harnesses tab: the per-harness rows.

#include <QFrame>
#include <QGridLayout>
#include <QSignalBlocker>

#include <algorithm>
#include <set>
#include <tuple>

#include "screens/ca_overview/ca_tone.hpp"
#include "screens/ca_settings/ca_settings_tabs.hpp"
#include "screens/ca_settings/ca_settings_widgets.hpp"
#include "screens/ca_settings/ca_settings_agents_detail.hpp"

namespace rp::dashboard::ca_settings {

using ca_overview_ops::cell;
using ca_overview_ops::fit_columns;
using ca_overview_ops::make_table;
using ca_overview_ops::set_label_tone;

using detail_ca_settings_agents::bold;

void AgentsTab::add_harness() {
  const std::string harness = new_harness_->currentText().trimmed().toStdString();
  if (harness.empty()) {
    set_notice("Name the harness to add.", Tone::kWarn);
    return;
  }
  HarnessRow row;
  row.harness = harness;
  row.executable = new_executable_->text().trimmed().isEmpty() ? harness
                                                                : new_executable_->text().trimmed().toStdString();
  for (const auto& h : harnesses_) {
    if (h.harness == harness) row = h;  // keep its toggles; only the executable changes
  }
  if (!new_executable_->text().trimmed().isEmpty()) row.executable = new_executable_->text().trimmed().toStdString();
  // toggle_harness_field flips the named field; name none to send the row as it is.
  write(toggle_harness_field(row, {}), "Saving harness " + harness, [this, harness](const std::string&) {
    new_executable_->clear();
    refresh();
    set_notice("Harness " + harness + " saved.", Tone::kOk);
  });
}

QComboBox* AgentsTab::harness_box(const std::string& harness, const std::string& key) const {
  const auto h = harness_widgets_.find(harness);
  if (h == harness_widgets_.end()) return nullptr;
  const auto w = h->second.find(key);
  return w == h->second.end() ? nullptr : qobject_cast<QComboBox*>(w->second);
}

QCheckBox* AgentsTab::harness_check(const std::string& harness, const std::string& field) const {
  const auto h = harness_widgets_.find(harness);
  if (h == harness_widgets_.end()) return nullptr;
  const auto w = h->second.find(field);
  return w == h->second.end() ? nullptr : qobject_cast<QCheckBox*>(w->second);
}

void AgentsTab::harness_select(const HarnessRow& row, const std::string& key, const std::string& value) {
  Request request;
  if (key == "profile") {
    if (!scope_.workspace || scope_.root.empty()) return;
    request = select_workspace_profile(scope_.root, row.harness, value);
  } else {
    if (scope_.workspace && scope_.root.empty()) return;
    request = select_harness_value(scope_.target(), row.harness, key, value);
  }
  write(request, "Saving the " + key + " of " + row.harness, [this](const std::string&) { refresh(); });
}

void AgentsTab::show_harnesses() {
  // Old cards go later: this can run inside a signal of one of their widgets.
  for (auto* old : harness_list_->findChildren<QFrame*>(QString(), Qt::FindDirectChildrenOnly)) {
    old->hide();
    old->deleteLater();
  }
  harness_widgets_.clear();
  harness_empty_->setVisible(harnesses_.empty());
  const bool workspace = scope_.workspace && !scope_.root.empty();

  for (const auto& h : harnesses_) {
    auto* card = new QFrame(harness_list_);
    card->setObjectName("statCard");
    card->setFrameShape(QFrame::StyledPanel);
    auto* layout = new QVBoxLayout(card);
    layout->addWidget(bold(card, qs(harness_title(h.harness) + "  (" + h.harness + ", runs " + h.executable + ")")));
    auto* grid = new QGridLayout();
    grid->setColumnStretch(1, 1);
    const auto catalog_it = catalogs_.find(h.harness);
    const HarnessCatalog catalog = catalog_it == catalogs_.end() ? HarnessCatalog{} : catalog_it->second;
    auto& widgets = harness_widgets_[h.harness];
    int row = 0;

    // Model.
    auto* model = new QComboBox(card);
    model->setObjectName(qs("caSettingsModel-" + h.harness));
    if (!h.selected_model.empty() &&
        std::find(catalog.models.begin(), catalog.models.end(), h.selected_model) == catalog.models.end()) {
      model->addItem(qs(h.selected_model + " (custom)"), qs(h.selected_model));
    }
    for (const auto& m : catalog.models) model->addItem(qs(m), qs(m));
    model->setCurrentIndex(std::max(0, model->findData(qs(h.selected_model))));
    if (h.selected_model.empty()) model->setCurrentIndex(-1);
    connect(model, QOverload<int>::of(&QComboBox::activated), this, [this, h, model](int) {
      harness_select(h, "model", model->currentData().toString().toStdString());
    });
    auto* model_pill = make_pill(card);
    if (!h.selected_model_status.empty()) set_status_pill(model_pill, h.selected_model_status, workspace);
    auto* model_reset = new QPushButton(QStringLiteral("Reset model"), card);
    model_reset->setVisible(workspace && h.selected_model_status == "override");
    connect(model_reset, &QPushButton::clicked, this, [this, h] {
      write(reset_workspace_harness_value(scope_.root, h.harness, "model"), "Resetting the model of " + h.harness,
            [this](const std::string&) { refresh(); });
    });
    grid->addWidget(new QLabel(QStringLiteral("Model:"), card), row, 0);
    grid->addWidget(model, row, 1);
    grid->addWidget(model_pill, row, 2);
    grid->addWidget(model_reset, row, 3);
    widgets["model"] = model;
    ++row;

    // Effort, when the harness has levels.
    if (!catalog.effort_options.empty()) {
      auto* effort = new QComboBox(card);
      effort->setObjectName(qs("caSettingsEffort-" + h.harness));
      effort->addItem(QStringLiteral("Default (None)"), QString());
      for (const auto& e : catalog.effort_options) effort->addItem(qs(e).toUpper(), qs(e));
      effort->setCurrentIndex(std::max(0, effort->findData(qs(h.selected_effort))));
      connect(effort, QOverload<int>::of(&QComboBox::activated), this, [this, h, effort](int) {
        harness_select(h, "effort", effort->currentData().toString().toStdString());
      });
      auto* effort_pill = make_pill(card);
      if (!h.selected_effort_status.empty()) set_status_pill(effort_pill, h.selected_effort_status, workspace);
      auto* effort_reset = new QPushButton(QStringLiteral("Reset effort"), card);
      effort_reset->setVisible(workspace && h.selected_effort_status == "override");
      connect(effort_reset, &QPushButton::clicked, this, [this, h] {
        write(reset_workspace_harness_value(scope_.root, h.harness, "effort"), "Resetting the effort of " + h.harness,
              [this](const std::string&) { refresh(); });
      });
      grid->addWidget(new QLabel(QStringLiteral("Reasoning effort:"), card), row, 0);
      grid->addWidget(effort, row, 1);
      grid->addWidget(effort_pill, row, 2);
      grid->addWidget(effort_reset, row, 3);
      widgets["effort"] = effort;
      ++row;
    }

    // Provider profile: a workspace default, so it needs a workspace.
    auto* profile = new QComboBox(card);
    profile->setObjectName(qs("caSettingsProfile-" + h.harness));
    profile->addItem(QStringLiteral("(None / default provider CLI)"), QString());
    for (const auto& name : profile_choices(profiles_, h.harness)) profile->addItem(qs(name), qs(name));
    profile->setCurrentIndex(std::max(0, profile->findData(qs(h.default_profile))));
    // A workspace default: chosen in the workspace scope only.
    profile->setEnabled(workspace);
    profile->setToolTip(workspace ? QStringLiteral("Default profile for this harness in the selected workspace.")
                                  : QStringLiteral("A workspace default: pick a workspace and This workspace at the top."));
    connect(profile, QOverload<int>::of(&QComboBox::activated), this, [this, h, profile](int) {
      harness_select(h, "profile", profile->currentData().toString().toStdString());
    });
    auto* profile_pill = make_pill(card);
    set_status_pill(profile_pill, h.default_profile_status, workspace);
    auto* profile_reset = new QPushButton(QStringLiteral("Reset profile"), card);
    profile_reset->setVisible(workspace && h.default_profile_status == "override");
    connect(profile_reset, &QPushButton::clicked, this, [this, h] { harness_select(h, "profile", {}); });
    grid->addWidget(new QLabel(QStringLiteral("Provider profile:"), card), row, 0);
    grid->addWidget(profile, row, 1);
    grid->addWidget(profile_pill, row, 2);
    grid->addWidget(profile_reset, row, 3);
    widgets["profile"] = profile;
    layout->addLayout(grid);

    // Runtime toggles (global, the full harness record).
    const std::vector<std::tuple<std::string, QString, QString>> toggles = {
        {"capture_polling", QStringLiteral("Capture polling"),
         QStringLiteral("Periodically scan and capture on-disk session transcripts into the Hub transcript.")},
        {"inject_permission", QStringLiteral("Inject permission"),
         QStringLiteral("Allow Hub task and wake deliveries to inject turns directly into this harness.")}};
    for (const auto& [field, label, hint] : toggles) {
      auto* box = new QCheckBox(label, card);
      box->setObjectName(qs("caSettings-" + field + "-" + h.harness));
      box->setChecked(field == "capture_polling" ? h.capture_polling : h.inject_permission);
      box->setToolTip(hint);
      const std::string f = field;
      connect(box, &QCheckBox::clicked, this, [this, h, f](bool) {
        write(toggle_harness_field(h, f), "Saving " + f + " of " + h.harness, [this](const std::string&) { refresh(); });
      });
      layout->addWidget(box);
      layout->addWidget(muted_label(card, hint));
      widgets[field] = box;
    }
    harness_layout_->addWidget(card);
  }
}

}  // namespace rp::dashboard::ca_settings
