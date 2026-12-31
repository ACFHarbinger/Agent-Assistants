#include "economy_screen.hpp"

#include <QDate>
#include <QFormLayout>
#include <QFrame>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QJsonDocument>
#include <QJsonObject>
#include <QScrollArea>
#include <QSignalBlocker>
#include <QSizePolicy>
#include <QSplitter>

#include "core/json/json_lite.hpp"
#include "ui/theme/theme_colors.hpp"
#include "ui/theme/theme_metrics.hpp"

#if defined(RP_DASHBOARD_HAS_API_CLIENT) && RP_DASHBOARD_HAS_API_CLIENT
#include "net/api_client.hpp"
#endif

namespace rp::dashboard::economy {

namespace {

QLabel* make_kpi_cell(QGridLayout* grid, int row, int col, const QString& title, QWidget* parent) {
  auto* box = new QFrame(parent);
  box->setFrameShape(QFrame::StyledPanel);
  auto* inner = new QVBoxLayout(box);
  ui::theme_gaps(box, inner, "space_xs", {"space_sm"});
  auto* cap = new QLabel(title, box);
  ui::set_caption(cap, "muted");
  auto* val = new QLabel(QStringLiteral("--"), box);
  ui::set_text_role(val, "section");
  inner->addWidget(cap);
  inner->addWidget(val);
  grid->addWidget(box, row, col);
  return val;
}

QString signed_pct_points(double delta) {
  const double pp = delta * 100.0;
  return QStringLiteral("%1%2 pp").arg(pp >= 0.0 ? "+" : "").arg(pp, 0, 'f', 1);
}

QString signed_turns(double delta) {
  return QStringLiteral("%1%2 turns (%3)")
      .arg(delta >= 0.0 ? "+" : "")
      .arg(delta, 0, 'f', 2)
      .arg(delta > 0.05 ? QStringLiteral("faster")
                        : (delta < -0.05 ? QStringLiteral("slower") : QStringLiteral("even")));
}

}  // namespace

EconomyWidget::EconomyWidget(QWidget* parent) : QWidget(parent) {
  setObjectName("economyWidget");
  eval_timer_ = new QTimer(this);
  eval_timer_->setSingleShot(true);
  eval_timer_->setInterval(180);
  connect(eval_timer_, &QTimer::timeout, this, [this] { post_card_evaluation(); });

  build_ui();

  CardCatalog fallback_catalog;
  fallback_catalog.notice =
      "Hand-authored card designer only. Agents never generate or fill card stats.";
  fallback_catalog.rp_sim_status = "Connect to control server for live rp_sim";
  fallback_catalog.loadouts = {"p_a_start", "p_a_full", "p_b_start", "p_b_full"};
  fallback_catalog.encounters = {"stage_3/michiko_izumi_tsuki.json", "sample_encounter.json"};
  fallback_catalog.templates = {CardDraft{}};
  apply_card_catalog(fallback_catalog);
}

void EconomyWidget::build_ui() {
  auto* layout = new QVBoxLayout(this);
  ui::theme_gaps(this, layout, "space_sm", {"space_md"});

  status_strip_ = new rp::dashboard::common::ScreenStatusStrip(this);
  layout->addWidget(status_strip_);
  connect(status_strip_, &rp::dashboard::common::ScreenStatusStrip::retry_clicked, this, [this] {
    reload();
    reload_cards();
  });

  tabs_ = new QTabWidget(this);
  tabs_->setObjectName("economyTabs");
  tabs_->addTab(build_card_designer_tab(), tr("Card Designer (HITL)"));
  tabs_->addTab(build_ledger_tab(), tr("Monetization Ledger"));
  layout->addWidget(tabs_, 1);
}

QWidget* EconomyWidget::build_card_designer_tab() {
  auto* tab = new QWidget(this);
  tab->setObjectName("cardDesignerTab");
  auto* root = new QVBoxLayout(tab);
  ui::theme_gaps(tab, root, "space_sm", {"space_sm"});

  auto* heading = new QLabel(tr("Hand-Built Card Designer"), tab);
  heading->setObjectName("cardDesignerTitle");
  ui::set_text_role(heading, "title");
  root->addWidget(heading);

  auto* subtitle = new QLabel(
      tr("Edit card stats, energy cost, tags, and card text by hand. Live rp_sim or "
         "clearly labeled analytical balance metrics compute beside the editor."),
      tab);
  subtitle->setWordWrap(true);
  subtitle->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
  ui::set_caption(subtitle, "muted");
  root->addWidget(subtitle);

  auto* toolbar = new QHBoxLayout();
  ui::theme_gaps(tab, toolbar, "space_sm");

  toolbar->addWidget(new QLabel(tr("Template"), tab));
  template_box_ = new QComboBox(tab);
  template_box_->setObjectName("cardTemplateCombo");
  template_box_->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
  template_box_->setMinimumContentsLength(18);
  connect(template_box_, qOverload<int>(&QComboBox::currentIndexChanged), this,
          [this](int idx) { load_template_at(idx); });
  toolbar->addWidget(template_box_, 1);

  toolbar->addWidget(new QLabel(tr("Deck"), tab));
  loadout_box_ = new QComboBox(tab);
  loadout_box_->setObjectName("cardLoadoutCombo");
  connect(loadout_box_, &QComboBox::currentIndexChanged, this,
          [this] { on_card_field_edited(); });
  toolbar->addWidget(loadout_box_);

  toolbar->addWidget(new QLabel(tr("Encounter"), tab));
  encounter_box_ = new QComboBox(tab);
  encounter_box_->setObjectName("cardEncounterCombo");
  encounter_box_->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
  encounter_box_->setMinimumContentsLength(18);
  connect(encounter_box_, &QComboBox::currentIndexChanged, this,
          [this] { on_card_field_edited(); });
  toolbar->addWidget(encounter_box_, 1);

  eval_now_btn_ = new QPushButton(tr("Evaluate Now"), tab);
  eval_now_btn_->setObjectName("cardEvalBtn");
  connect(eval_now_btn_, &QPushButton::clicked, this, [this] { trigger_card_evaluation(); });
  toolbar->addWidget(eval_now_btn_);

  save_draft_btn_ = new QPushButton(tr("Save Draft"), tab);
  save_draft_btn_->setObjectName("cardSaveDraftBtn");
  connect(save_draft_btn_, &QPushButton::clicked, this, [this] { post_save_card_draft(); });
  toolbar->addWidget(save_draft_btn_);
  root->addLayout(toolbar);

  auto* splitter = new QSplitter(Qt::Horizontal, tab);
  splitter->setChildrenCollapsible(false);

  // Left pane: Hand-authored card composer.
  auto* editor_scroll = new QScrollArea(splitter);
  editor_scroll->setWidgetResizable(true);
  editor_scroll->setFrameShape(QFrame::NoFrame);
  auto* editor_host = new QFrame(editor_scroll);
  editor_host->setObjectName("cardEditorPane");
  editor_host->setFrameShape(QFrame::StyledPanel);
  auto* editor_layout = new QVBoxLayout(editor_host);
  ui::theme_gaps(editor_host, editor_layout, "space_sm", {"space_sm"});

  auto* editor_heading = new QLabel(tr("Hand-Authored Card Fields"), editor_host);
  ui::set_text_role(editor_heading, "section");
  editor_layout->addWidget(editor_heading);

  auto* form = new QFormLayout();
  ui::theme_gaps(editor_host, form, "space_xs");
  form->setFieldGrowthPolicy(QFormLayout::AllNonFixedFieldsGrow);

  card_id_edit_ = new QLineEdit(editor_host);
  card_id_edit_->setObjectName("cardIdEdit");
  card_id_edit_->setPlaceholderText(QStringLiteral("custom_card"));
  form->addRow(tr("Card ID"), card_id_edit_);

  card_name_edit_ = new QLineEdit(editor_host);
  card_name_edit_->setObjectName("cardNameEdit");
  card_name_edit_->setPlaceholderText(QStringLiteral("Card display name"));
  form->addRow(tr("Name"), card_name_edit_);

  cost_spin_ = new QSpinBox(editor_host);
  cost_spin_->setObjectName("cardCostSpin");
  cost_spin_->setRange(0, 10);
  form->addRow(tr("Energy Cost"), cost_spin_);

  damage_spin_ = new QSpinBox(editor_host);
  damage_spin_->setObjectName("cardDamageSpin");
  damage_spin_->setRange(0, 200);
  form->addRow(tr("Damage"), damage_spin_);

  block_spin_ = new QSpinBox(editor_host);
  block_spin_->setObjectName("cardBlockSpin");
  block_spin_->setRange(0, 200);
  form->addRow(tr("Block"), block_spin_);

  draw_spin_ = new QSpinBox(editor_host);
  draw_spin_->setObjectName("cardDrawSpin");
  draw_spin_->setRange(0, 10);
  form->addRow(tr("Draw"), draw_spin_);

  energy_gain_spin_ = new QSpinBox(editor_host);
  energy_gain_spin_->setObjectName("cardEnergyGainSpin");
  energy_gain_spin_->setRange(0, 10);
  form->addRow(tr("Energy Gain"), energy_gain_spin_);

  allure_spin_ = new QSpinBox(editor_host);
  allure_spin_->setObjectName("cardAllureSpin");
  allure_spin_->setRange(-10, 10);
  form->addRow(tr("Allure Delta"), allure_spin_);

  target_box_ = new QComboBox(editor_host);
  target_box_->setObjectName("cardTargetCombo");
  target_box_->addItems({"single_enemy", "all_enemies", "self", "random_enemy"});
  form->addRow(tr("Target"), target_box_);

  tempo_tag_box_ = new QComboBox(editor_host);
  tempo_tag_box_->setObjectName("cardTempoTagCombo");
  tempo_tag_box_->addItems({"standard", "burst", "defense", "cycle", "ramp", "stance", "utility"});
  form->addRow(tr("Tempo Tag"), tempo_tag_box_);

  auto* flags_row = new QHBoxLayout();
  flip_stance_check_ = new QCheckBox(tr("Flip Stance"), editor_host);
  flip_stance_check_->setObjectName("cardFlipStanceCheck");
  retain_check_ = new QCheckBox(tr("Retain"), editor_host);
  retain_check_->setObjectName("cardRetainCheck");
  exhaust_check_ = new QCheckBox(tr("Exhaust"), editor_host);
  exhaust_check_->setObjectName("cardExhaustCheck");
  flags_row->addWidget(flip_stance_check_);
  flags_row->addWidget(retain_check_);
  flags_row->addWidget(exhaust_check_);
  flags_row->addStretch(1);
  form->addRow(tr("Keywords"), flags_row);

  card_text_edit_ = new QPlainTextEdit(editor_host);
  card_text_edit_->setObjectName("cardTextEdit");
  card_text_edit_->setMaximumHeight(80);
  card_text_edit_->setPlaceholderText(tr("Write draft card rules / flavor text by hand…"));
  form->addRow(tr("Draft Text"), card_text_edit_);

  editor_layout->addLayout(form);

  draft_status_label_ = new QLabel(editor_host);
  draft_status_label_->setObjectName("cardDraftStatusLabel");
  draft_status_label_->setWordWrap(true);
  ui::set_caption(draft_status_label_, "muted");
  editor_layout->addWidget(draft_status_label_);
  editor_layout->addStretch(1);
  editor_scroll->setWidget(editor_host);

  // Right pane: Live Balance Telemetry.
  auto* telemetry_scroll = new QScrollArea(splitter);
  telemetry_scroll->setWidgetResizable(true);
  telemetry_scroll->setFrameShape(QFrame::NoFrame);
  auto* telemetry_host = new QFrame(telemetry_scroll);
  telemetry_host->setObjectName("cardTelemetryPane");
  telemetry_host->setFrameShape(QFrame::StyledPanel);
  auto* tel_layout = new QVBoxLayout(telemetry_host);
  ui::theme_gaps(telemetry_host, tel_layout, "space_sm", {"space_sm"});

  auto* tel_heading = new QLabel(tr("Live Balance Telemetry"), telemetry_host);
  ui::set_text_role(tel_heading, "section");
  tel_layout->addWidget(tel_heading);

  eval_mode_label_ = new QLabel(telemetry_host);
  eval_mode_label_->setObjectName("cardEvalModeLabel");
  eval_mode_label_->setWordWrap(true);
  ui::set_boxed_tone(eval_mode_label_, "warn");
  tel_layout->addWidget(eval_mode_label_);

  auto* kpi_grid = new QGridLayout();
  ui::theme_grid_gaps(telemetry_host, kpi_grid, "space_xs", "space_xs");
  dmg_per_e_label_ = make_kpi_cell(kpi_grid, 0, 0, tr("Damage / Energy"), telemetry_host);
  dmg_per_e_label_->setObjectName("cardDmgPerEnergyLabel");
  blk_per_e_label_ = make_kpi_cell(kpi_grid, 0, 1, tr("Block / Energy"), telemetry_host);
  blk_per_e_label_->setObjectName("cardBlkPerEnergyLabel");
  val_per_e_label_ = make_kpi_cell(kpi_grid, 0, 2, tr("Power / Energy"), telemetry_host);
  val_per_e_label_->setObjectName("cardValPerEnergyLabel");
  win_delta_label_ = make_kpi_cell(kpi_grid, 1, 0, tr("Win-Rate Delta"), telemetry_host);
  win_delta_label_->setObjectName("cardWinDeltaLabel");
  tempo_delta_label_ = make_kpi_cell(kpi_grid, 1, 1, tr("Tempo Delta"), telemetry_host);
  tempo_delta_label_->setObjectName("cardTempoDeltaLabel");
  hp_delta_label_ = make_kpi_cell(kpi_grid, 1, 2, tr("HP Lost Delta"), telemetry_host);
  hp_delta_label_->setObjectName("cardHpDeltaLabel");
  tel_layout->addLayout(kpi_grid);

  comparison_label_ = new QLabel(telemetry_host);
  comparison_label_->setObjectName("cardComparisonLabel");
  comparison_label_->setWordWrap(true);
  ui::set_caption(comparison_label_, "secondary");
  tel_layout->addWidget(comparison_label_);

  auto* warn_heading = new QLabel(tr("Balance Outlier Warnings"), telemetry_host);
  ui::set_text_role(warn_heading, "section");
  tel_layout->addWidget(warn_heading);

  warnings_list_ = new QListWidget(telemetry_host);
  warnings_list_->setObjectName("cardOutlierWarningsList");
  warnings_list_->setMaximumHeight(120);
  tel_layout->addWidget(warnings_list_);

  auto* json_heading = new QLabel(tr("Card JSON Preview (rp_sim format)"), telemetry_host);
  ui::set_caption(json_heading, "muted");
  tel_layout->addWidget(json_heading);

  json_preview_ = new QPlainTextEdit(telemetry_host);
  json_preview_->setObjectName("cardJsonPreview");
  json_preview_->setReadOnly(true);
  json_preview_->setMaximumHeight(110);
  tel_layout->addWidget(json_preview_);

  tel_layout->addStretch(1);
  telemetry_scroll->setWidget(telemetry_host);

  splitter->addWidget(editor_scroll);
  splitter->addWidget(telemetry_scroll);
  splitter->setStretchFactor(0, 1);
  splitter->setStretchFactor(1, 1);
  root->addWidget(splitter, 1);

  const auto wire_edit = [this] { on_card_field_edited(); };
  connect(card_id_edit_, &QLineEdit::textChanged, this, wire_edit);
  connect(card_name_edit_, &QLineEdit::textChanged, this, wire_edit);
  connect(cost_spin_, qOverload<int>(&QSpinBox::valueChanged), this, wire_edit);
  connect(damage_spin_, qOverload<int>(&QSpinBox::valueChanged), this, wire_edit);
  connect(block_spin_, qOverload<int>(&QSpinBox::valueChanged), this, wire_edit);
  connect(draw_spin_, qOverload<int>(&QSpinBox::valueChanged), this, wire_edit);
  connect(energy_gain_spin_, qOverload<int>(&QSpinBox::valueChanged), this, wire_edit);
  connect(allure_spin_, qOverload<int>(&QSpinBox::valueChanged), this, wire_edit);
  connect(target_box_, &QComboBox::currentIndexChanged, this, wire_edit);
  connect(tempo_tag_box_, &QComboBox::currentIndexChanged, this, wire_edit);
  connect(flip_stance_check_, &QCheckBox::toggled, this, wire_edit);
  connect(retain_check_, &QCheckBox::toggled, this, wire_edit);
  connect(exhaust_check_, &QCheckBox::toggled, this, wire_edit);
  connect(card_text_edit_, &QPlainTextEdit::textChanged, this, wire_edit);

  return tab;
}

QWidget* EconomyWidget::build_ledger_tab() {
  auto* tab = new QWidget(this);
  tab->setObjectName("ledgerTab");
  auto* layout = new QVBoxLayout(tab);
  ui::theme_gaps(tab, layout, "space_sm", {"space_sm"});

  auto* top = new QHBoxLayout();
  auto* reload_btn = new QPushButton("Reload /economy", tab);
  connect(reload_btn, &QPushButton::clicked, this, [this] { reload(); });
  top->addWidget(reload_btn);
  top->addStretch();
  layout->addLayout(top);

  error_label_ = new QLabel(tab);
  layout->addWidget(error_label_);
  summary_ = new QLabel(tab);
  summary_->setWordWrap(true);
  layout->addWidget(summary_);

  entries_table_ = new QTableWidget(0, 6, tab);
  entries_table_->setHorizontalHeaderLabels({"Date", "SKU", "Kind", "Units", "Price", "Note"});
  entries_table_->horizontalHeader()->setStretchLastSection(true);
  layout->addWidget(entries_table_);

  layout->addWidget(new QLabel("Record an entry (POST /economy/entries)", tab));
  sku_box_ = new QComboBox(tab);
  sku_box_->addItems({"base", "ao_dlc", "steam_direct", "other"});
  kind_box_ = new QComboBox(tab);
  kind_box_->addItems({"sale", "cost"});
  date_edit_ = new QLineEdit(QDate::currentDate().toString(Qt::ISODate), tab);
  units_edit_ = new QLineEdit("1", tab);
  dollars_edit_ = new QLineEdit("0.00", tab);
  note_edit_ = new QLineEdit(tab);
  auto* record_btn = new QPushButton("Record", tab);
  form_message_ = new QLabel(tab);
  layout->addWidget(sku_box_);
  layout->addWidget(kind_box_);
  layout->addWidget(date_edit_);
  layout->addWidget(units_edit_);
  layout->addWidget(dollars_edit_);
  layout->addWidget(note_edit_);
  layout->addWidget(record_btn);
  layout->addWidget(form_message_);

  connect(record_btn, &QPushButton::clicked, this, [this] {
#if defined(RP_DASHBOARD_HAS_API_CLIENT) && RP_DASHBOARD_HAS_API_CLIENT
    if (!api_) return;
    bool ok = false;
    const int64_t units = units_edit_->text().toLongLong(&ok);
    const auto payload = build_entry_payload(sku_box_->currentText().toStdString(),
                                             kind_box_->currentText().toStdString(),
                                             date_edit_->text().toStdString(), ok ? units : 1,
                                             dollars_edit_->text().toStdString(),
                                             note_edit_->text().toStdString());
    const QJsonObject obj = QJsonDocument::fromJson(
                                QString::fromStdString(json_lite::dump(payload)).toUtf8())
                                .object();
    api_->post_json("/economy/entries", obj, [this](const ApiResponse& resp) {
      if (!resp.ok) {
        form_message_->setText("entry failed: " + resp.error);
        return;
      }
      form_message_->setText("Entry recorded.");
      reload();
    });
#endif
  });
  return tab;
}

void EconomyWidget::set_api(ApiClient* api) { api_ = api; }

void EconomyWidget::set_active_tab(int index) {
  if (tabs_ && index >= 0 && index < tabs_->count()) {
    tabs_->setCurrentIndex(index);
  }
}

void EconomyWidget::reload() {
#if defined(RP_DASHBOARD_HAS_API_CLIENT) && RP_DASHBOARD_HAS_API_CLIENT
  if (!api_) return;
  status_strip_->set_loading(QStringLiteral("Loading the economy workspace…"));
  ++in_flight_;
  api_->get_json("/economy", [this](const ApiResponse& resp) {
    if (!resp.ok) {
      in_flight_ = 0;
      status_strip_->set_error(resp.error.isEmpty() ?
          QStringLiteral("Cannot reach the control server") : resp.error);
      error_label_->setText("ledger failed: " + resp.error);
      return;
    }
    rp::dashboard::json_lite::Value root;
    if (!rp::dashboard::json_lite::parse(resp.json.toJson(QJsonDocument::Compact).toStdString(), root)) {
      in_flight_ = 0;
      status_strip_->set_error(QStringLiteral("economy: invalid JSON"));
      error_label_->setText("economy: invalid JSON");
      return;
    }
    Ledger ledger;
    if (!parse_ledger(root, ledger)) {
      in_flight_ = 0;
      status_strip_->set_error(QStringLiteral("economy: unexpected shape"));
      error_label_->setText("economy: unexpected shape");
      return;
    }
    if (in_flight_ > 0 && --in_flight_ == 0) status_strip_->settle();
    error_label_->clear();
    set_ledger(ledger);
  });
#endif
}

void EconomyWidget::reload_cards() {
#if defined(RP_DASHBOARD_HAS_API_CLIENT) && RP_DASHBOARD_HAS_API_CLIENT
  if (!api_) return;
  api_->get_json("/economy/cards", [this](const ApiResponse& resp) {
    if (!resp.ok) {
      preserve_editor_on_catalog_reload_ = false;
      draft_status_label_->setText(QStringLiteral("Could not load templates: ") + resp.error);
      return;
    }
    rp::dashboard::json_lite::Value root;
    if (!rp::dashboard::json_lite::parse(resp.json.toJson(QJsonDocument::Compact).toStdString(), root)) {
      preserve_editor_on_catalog_reload_ = false;
      return;
    }
    CardCatalog catalog;
    if (parse_card_catalog(root, catalog)) {
      const bool reset_editor = !preserve_editor_on_catalog_reload_;
      preserve_editor_on_catalog_reload_ = false;
      apply_card_catalog(catalog, reset_editor);
      post_card_evaluation();
    }
  });
#endif
}

void EconomyWidget::apply_card_catalog(const CardCatalog& catalog, bool reset_editor) {
  card_catalog_ = catalog;
  const QString keep_id = card_id_edit_ ? card_id_edit_->text().trimmed() : QString();
  const QString keep_loadout = loadout_box_ ? loadout_box_->currentText() : QString();
  const QString keep_encounter = encounter_box_ ? encounter_box_->currentText() : QString();
  loading_template_ = true;
  {
    const QSignalBlocker b1(template_box_);
    const QSignalBlocker b2(loadout_box_);
    const QSignalBlocker b3(encounter_box_);

    template_box_->clear();
    for (const auto& t : card_catalog_.templates) {
      const QString label = QString::fromStdString(
          t.name + " (" + t.id + " · " + std::to_string(t.cost) + "E · " + t.source + ")");
      template_box_->addItem(label, QString::fromStdString(t.id));
    }
    loadout_box_->clear();
    for (const auto& l : card_catalog_.loadouts) {
      loadout_box_->addItem(QString::fromStdString(l));
    }
    if (loadout_box_->count() == 0) loadout_box_->addItem(QStringLiteral("p_a_start"));

    encounter_box_->clear();
    for (const auto& e : card_catalog_.encounters) {
      encounter_box_->addItem(QString::fromStdString(e));
    }
    if (encounter_box_->count() == 0) {
      encounter_box_->addItem(QStringLiteral("stage_3/michiko_izumi_tsuki.json"));
    }

    if (!reset_editor) {
      const int loadout_idx = loadout_box_->findText(keep_loadout);
      if (loadout_idx >= 0) loadout_box_->setCurrentIndex(loadout_idx);
      const int encounter_idx = encounter_box_->findText(keep_encounter);
      if (encounter_idx >= 0) encounter_box_->setCurrentIndex(encounter_idx);
      const int template_idx = template_box_->findData(keep_id);
      if (template_idx >= 0) template_box_->setCurrentIndex(template_idx);
    }
  }
  loading_template_ = false;
  if (reset_editor && !card_catalog_.templates.empty()) {
    load_template_at(0);
  }
  if (reset_editor && !card_catalog_.rp_sim_status.empty()) {
    draft_status_label_->setText(QString::fromStdString(card_catalog_.rp_sim_status));
  }
}

void EconomyWidget::load_template_at(int index) {
  if (index < 0 || index >= static_cast<int>(card_catalog_.templates.size())) return;
  const CardDraft& t = card_catalog_.templates[static_cast<std::size_t>(index)];
  loading_template_ = true;
  {
    const QSignalBlocker b_id(card_id_edit_);
    const QSignalBlocker b_name(card_name_edit_);
    const QSignalBlocker b_cost(cost_spin_);
    const QSignalBlocker b_dmg(damage_spin_);
    const QSignalBlocker b_blk(block_spin_);
    const QSignalBlocker b_drw(draw_spin_);
    const QSignalBlocker b_eng(energy_gain_spin_);
    const QSignalBlocker b_all(allure_spin_);
    const QSignalBlocker b_tgt(target_box_);
    const QSignalBlocker b_tag(tempo_tag_box_);
    const QSignalBlocker b_flp(flip_stance_check_);
    const QSignalBlocker b_ret(retain_check_);
    const QSignalBlocker b_exh(exhaust_check_);
    const QSignalBlocker b_txt(card_text_edit_);

    card_id_edit_->setText(QString::fromStdString(t.id));
    card_name_edit_->setText(QString::fromStdString(t.name));
    cost_spin_->setValue(t.cost);
    damage_spin_->setValue(t.damage);
    block_spin_->setValue(t.block);
    draw_spin_->setValue(t.draw);
    energy_gain_spin_->setValue(t.energy_gain);
    allure_spin_->setValue(t.allure);
    const int tgt_idx = target_box_->findText(QString::fromStdString(t.target));
    target_box_->setCurrentIndex(tgt_idx >= 0 ? tgt_idx : 0);
    const int tag_idx = tempo_tag_box_->findText(QString::fromStdString(t.tempo_tag));
    tempo_tag_box_->setCurrentIndex(tag_idx >= 0 ? tag_idx : 0);
    flip_stance_check_->setChecked(t.flip_stance);
    retain_check_->setChecked(t.retain);
    exhaust_check_->setChecked(t.exhaust);
    card_text_edit_->setPlainText(QString::fromStdString(t.text));
  }
  loading_template_ = false;
  on_card_field_edited();
}

CardDraft EconomyWidget::current_card_draft() const {
  CardDraft d;
  d.id = card_id_edit_->text().trimmed().toStdString();
  if (d.id.empty()) d.id = "custom_card";
  d.name = card_name_edit_->text().trimmed().toStdString();
  if (d.name.empty()) d.name = d.id;
  d.cost = cost_spin_->value();
  d.damage = damage_spin_->value();
  d.block = block_spin_->value();
  d.draw = draw_spin_->value();
  d.energy_gain = energy_gain_spin_->value();
  d.allure = allure_spin_->value();
  d.target = target_box_->currentText().toStdString();
  d.tempo_tag = tempo_tag_box_->currentText().toStdString();
  d.flip_stance = flip_stance_check_->isChecked();
  d.retain = retain_check_->isChecked();
  d.exhaust = exhaust_check_->isChecked();
  d.text = card_text_edit_->toPlainText().trimmed().toStdString();
  return d;
}

void EconomyWidget::on_card_field_edited() {
  if (loading_template_) return;
  const CardDraft draft = current_card_draft();
  emit card_edited(draft);

  const std::string loadout = loadout_box_->currentText().toStdString();
  const std::string encounter = encounter_box_->currentText().toStdString();
  apply_card_eval_result(evaluate_card_locally(draft, loadout, encounter));

  if (api_ && eval_timer_) {
    eval_timer_->start();
  }
}

void EconomyWidget::trigger_card_evaluation() {
  const CardDraft draft = current_card_draft();
  apply_card_eval_result(evaluate_card_locally(
      draft, loadout_box_->currentText().toStdString(), encounter_box_->currentText().toStdString()));
  post_card_evaluation();
}

void EconomyWidget::post_card_evaluation() {
#if defined(RP_DASHBOARD_HAS_API_CLIENT) && RP_DASHBOARD_HAS_API_CLIENT
  if (!api_) return;
  const auto payload = build_card_eval_payload(
      current_card_draft(), loadout_box_->currentText().toStdString(),
      encounter_box_->currentText().toStdString());
  const QJsonObject obj = QJsonDocument::fromJson(
                              QString::fromStdString(json_lite::dump(payload)).toUtf8())
                              .object();
  api_->post_json("/economy/cards/evaluate", obj, [this](const ApiResponse& resp) {
    if (!resp.ok) {
      eval_mode_label_->setText(QStringLiteral("Analytical fallback (server error: ") + resp.error +
                                QStringLiteral(")"));
      ui::set_boxed_tone(eval_mode_label_, "warn");
      return;
    }
    rp::dashboard::json_lite::Value root;
    if (!rp::dashboard::json_lite::parse(resp.json.toJson(QJsonDocument::Compact).toStdString(), root)) {
      return;
    }
    CardEvalResult res;
    if (parse_card_eval_result(root, res)) {
      apply_card_eval_result(res);
    }
  });
#endif
}

void EconomyWidget::post_save_card_draft() {
#if defined(RP_DASHBOARD_HAS_API_CLIENT) && RP_DASHBOARD_HAS_API_CLIENT
  if (!api_) return;
  const auto payload = build_card_draft_payload(current_card_draft());
  const QJsonObject obj = QJsonDocument::fromJson(
                              QString::fromStdString(json_lite::dump(payload)).toUtf8())
                              .object();
  api_->post_json("/economy/cards/drafts", obj, [this](const ApiResponse& resp) {
    if (!resp.ok) {
      draft_status_label_->setText(QStringLiteral("Draft save failed: ") + resp.error);
      ui::set_label_tone(draft_status_label_, "error");
      return;
    }
    draft_status_label_->setText(QStringLiteral("Hand-built draft saved locally."));
    ui::set_label_tone(draft_status_label_, "ok");
    preserve_editor_on_catalog_reload_ = true;
    reload_cards();
  });
#else
  draft_status_label_->setText(QStringLiteral("Draft persistence requires control server."));
#endif
}

void EconomyWidget::apply_card_eval_result(const CardEvalResult& result) {
  card_eval_ = result;
  render_card_eval();
  emit evaluation_updated(card_eval_);
}

void EconomyWidget::render_card_eval() {
  const auto& m = card_eval_.metrics;
  const bool is_sim = (card_eval_.evaluator_mode == "rp_sim" && card_eval_.rp_sim_available);
  eval_mode_label_->setText(QString::fromStdString(
      card_eval_.evaluator_label.empty()
          ? (is_sim ? "Live rp_sim evaluation" : "Analytical fallback (rp_sim binary absent)")
          : card_eval_.evaluator_label));
  ui::set_boxed_tone(eval_mode_label_, is_sim ? "ok" : "warn");

  dmg_per_e_label_->setText(QStringLiteral("%1 dmg/E").arg(m.damage_per_energy, 0, 'f', 2));
  blk_per_e_label_->setText(QStringLiteral("%1 blk/E").arg(m.block_per_energy, 0, 'f', 2));
  val_per_e_label_->setText(QStringLiteral("%1 /E").arg(m.value_per_energy, 0, 'f', 2));

  win_delta_label_->setText(signed_pct_points(m.win_rate_delta));
  ui::set_label_tone(win_delta_label_, m.win_rate_delta >= 0.0 ? "ok" : "warn");

  tempo_delta_label_->setText(signed_turns(m.tempo_delta));
  ui::set_label_tone(tempo_delta_label_, m.tempo_delta >= 0.0 ? "ok" : "warn");

  const double hp_delta = m.avg_hp_lost_with_card - m.avg_hp_lost_baseline;
  hp_delta_label_->setText(
      QStringLiteral("%1%2 HP").arg(hp_delta >= 0.0 ? "+" : "").arg(hp_delta, 0, 'f', 1));
  ui::set_label_tone(hp_delta_label_, hp_delta <= 0.0 ? "ok" : "warn");

  comparison_label_->setText(
      QStringLiteral("Deck %1 vs %2 · Win rate %3% (baseline %4%) · Avg turns %5 (baseline %6)")
          .arg(QString::fromStdString(card_eval_.loadout),
               QString::fromStdString(card_eval_.encounter))
          .arg(m.win_rate_with_card * 100.0, 0, 'f', 1)
          .arg(m.win_rate_baseline * 100.0, 0, 'f', 1)
          .arg(m.avg_turns_with_card, 0, 'f', 2)
          .arg(m.avg_turns_baseline, 0, 'f', 2));

  warnings_list_->clear();
  if (card_eval_.outlier_warnings.empty()) {
    auto* item = new QListWidgetItem(tr("No balance outliers detected."), warnings_list_);
    ui::set_item_tone(warnings_list_, item, "ok");
  } else {
    for (const auto& w : card_eval_.outlier_warnings) {
      auto* item = new QListWidgetItem(QString::fromStdString(w), warnings_list_);
      ui::set_item_tone(warnings_list_, item, "warn");
    }
  }

  json_preview_->setPlainText(QString::fromStdString(card_eval_.card_json_pretty));
}

void EconomyWidget::set_ledger(const Ledger& ledger) {
  ledger_ = ledger;
  loaded_ = true;
  render();
}

void EconomyWidget::render() {
  if (!loaded_) return;
  summary_->setText(QString::fromStdString(
      "Gross " + money(ledger_.gross_cents) + " · cost " + money(ledger_.cost_cents) +
      " · net " + money(ledger_.net_cents) + " · " + std::to_string(ledger_.entries.size()) +
      " entries · " + std::to_string(ledger_.by_sku.size()) + " active SKUs"));
  entries_table_->setRowCount(static_cast<int>(ledger_.entries.size()));
  for (int i = 0; i < static_cast<int>(ledger_.entries.size()); ++i) {
    const auto& e = ledger_.entries[i];
    entries_table_->setItem(i, 0, new QTableWidgetItem(QString::fromStdString(e.date)));
    entries_table_->setItem(i, 1, new QTableWidgetItem(QString::fromStdString(e.sku)));
    entries_table_->setItem(i, 2, new QTableWidgetItem(QString::fromStdString(e.kind)));
    entries_table_->setItem(i, 3, new QTableWidgetItem(QString::number(e.units)));
    entries_table_->setItem(i, 4, new QTableWidgetItem(QString::fromStdString(money(e.price_cents))));
    entries_table_->setItem(i, 5, new QTableWidgetItem(QString::fromStdString(e.note)));
  }
}

EconomyScreen::EconomyScreen(QWidget* parent) { widget_ = new EconomyWidget(parent); }

rp::dashboard::ScreenDescriptor EconomyScreen::descriptor() const {
  return {"economy", "Economy", "Command & Telemetry",
          "Hand-built Card Designer with live rp_sim balance telemetry + monetization ledger"};
}

void EconomyScreen::attach(const rp::dashboard::ScreenContext& ctx) {
  ctx_ = ctx;
  widget_->set_api(ctx.api);
}

void EconomyScreen::on_activated(const rp::dashboard::NavigationRequest&) {
  widget_->reload();
  widget_->reload_cards();
}

}  // namespace rp::dashboard::economy
