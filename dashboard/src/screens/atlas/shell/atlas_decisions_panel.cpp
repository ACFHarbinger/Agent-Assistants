#include "screens/atlas/shell/atlas_decisions_panel_detail.hpp"
#include "screens/atlas/common/atlas_today.hpp"

namespace rp::dashboard::atlas_shell {

using namespace detail_atlas_decisions_panel;

AtlasDecisionsPanel::AtlasDecisionsPanel(QWidget* parent) : QWidget(parent) {
  build_ui();
  restore_persisted_filters();
}

void AtlasDecisionsPanel::set_api_client(rp::dashboard::ApiClient* api) { api_ = api; }

void AtlasDecisionsPanel::set_entity_display_resolver(
    std::function<QString(const QString& id)> resolver) {
  entity_resolver_ = std::move(resolver);
  refresh_entity_chip_row();
}

void AtlasDecisionsPanel::set_current_selection(const QString& kind, const QString& id,
                                                const QString& display_label) {
  const QString k = kind.trimmed();
  const QString i = id.trimmed();
  const QString lbl = display_label.trimmed().isEmpty() ? i : display_label.trimmed();
  if (current_selection_kind_ == k && current_selection_id_ == i &&
      current_selection_label_ == lbl) {
    return;
  }
  current_selection_kind_ = k;
  current_selection_id_ = i;
  current_selection_label_ = lbl;
  refresh_entity_chip_row();
}

void AtlasDecisionsPanel::set_search_query(const QString& query) {
  const std::string cleaned = query.trimmed().toStdString();
  if (filter_opts_.search_query == cleaned) return;
  filter_opts_.search_query = cleaned;
  render_limit_ = kInitialRenderLimit;
  if (has_payload_) apply_filters_and_rebuild();
}

void AtlasDecisionsPanel::build_ui() {
  auto* root = new QVBoxLayout(this);
  root->setContentsMargins(0, 0, 0, 0);
  root->setSpacing(6);

  status_strip_ = new rp::dashboard::common::ScreenStatusStrip(this);
  connect(status_strip_, &rp::dashboard::common::ScreenStatusStrip::retry_clicked, this,
          [this]() { refresh(); });
  root->addWidget(status_strip_);

  auto* filter_card = new QFrame(this);
  filter_card->setStyleSheet(
      "QFrame { background: #1c130f; border: 1px solid #463022; border-radius: 8px; }");
  auto* flay = new QVBoxLayout(filter_card);
  flay->setContentsMargins(8, 7, 8, 7);
  flay->setSpacing(6);

  // Row 1: Date range (From / To YYYY-MM-DD) + Apply + Reload.
  auto* date_row = new QHBoxLayout();
  date_row->setSpacing(4);
  auto* from_lbl = new QLabel(QStringLiteral("From:"), filter_card);
  from_lbl->setStyleSheet(
      "QLabel { background: transparent; border: none; color: #b8a391; font-size: 10px; "
      "font-weight: bold; }");
  date_row->addWidget(from_lbl);

  const QString date_edit_style = QStringLiteral(
      "QLineEdit { background: #120c09; color: #f2e6d6; border: 1px solid #4e3729; "
      "border-radius: 5px; padding: 2px 5px; font-family: monospace; font-size: 10px; }");
  date_from_edit_ = new QLineEdit(filter_card);
  date_from_edit_->setPlaceholderText(QStringLiteral("YYYY-MM-DD"));
  date_from_edit_->setToolTip(QStringLiteral("Inclusive start date (ISO YYYY-MM-DD)"));
  date_from_edit_->setStyleSheet(date_edit_style);
  date_row->addWidget(date_from_edit_, 1);

  auto* to_lbl = new QLabel(QStringLiteral("To:"), filter_card);
  to_lbl->setStyleSheet(
      "QLabel { background: transparent; border: none; color: #b8a391; font-size: 10px; "
      "font-weight: bold; }");
  date_row->addWidget(to_lbl);

  date_to_edit_ = new QLineEdit(filter_card);
  date_to_edit_->setPlaceholderText(QStringLiteral("YYYY-MM-DD"));
  date_to_edit_->setToolTip(QStringLiteral("Inclusive end date (ISO YYYY-MM-DD)"));
  date_to_edit_->setStyleSheet(date_edit_style);
  date_row->addWidget(date_to_edit_, 1);

  auto apply_date_inputs = [this]() {
    if (!date_from_edit_ || !date_to_edit_) return;
    set_date_range(date_from_edit_->text(), date_to_edit_->text());
  };
  connect(date_from_edit_, &QLineEdit::returnPressed, this, apply_date_inputs);
  connect(date_to_edit_, &QLineEdit::returnPressed, this, apply_date_inputs);

  apply_dates_btn_ = new QPushButton(QStringLiteral("Go"), filter_card);
  apply_dates_btn_->setCursor(Qt::PointingHandCursor);
  apply_dates_btn_->setToolTip(QStringLiteral("Apply From / To date range filter"));
  apply_dates_btn_->setStyleSheet(
      "QPushButton { background: #3a2b12; color: #f6d37b; border: 1px solid #e5b254; "
      "border-radius: 5px; padding: 2px 8px; font-size: 10px; font-weight: bold; }"
      "QPushButton:hover { background: #4d3917; }");
  connect(apply_dates_btn_, &QPushButton::clicked, this, apply_date_inputs);
  date_row->addWidget(apply_dates_btn_);

  reload_btn_ = new QPushButton(QStringLiteral("↻"), filter_card);
  reload_btn_->setFixedWidth(26);
  reload_btn_->setCursor(Qt::PointingHandCursor);
  reload_btn_->setToolTip(QStringLiteral("Reload canon decisions from GET /lore/decisions"));
  reload_btn_->setStyleSheet(
      "QPushButton { background: #261a14; color: #d8c6b2; border: 1px solid #4e3729; "
      "border-radius: 5px; padding: 2px; font-size: 11px; font-weight: bold; }"
      "QPushButton:hover { color: #f6d37b; border-color: #e5b254; }");
  connect(reload_btn_, &QPushButton::clicked, this, &AtlasDecisionsPanel::refresh);
  date_row->addWidget(reload_btn_);
  flay->addLayout(date_row);

  // Row 2: Quick presets (All | 7d | 30d | §1 Rules).
  auto* preset_row = new QHBoxLayout();
  preset_row->setSpacing(4);
  auto make_preset = [&](const QString& label, const QString& tip, auto&& slot) {
    auto* btn = new QPushButton(label, filter_card);
    btn->setCheckable(true);
    btn->setCursor(Qt::PointingHandCursor);
    btn->setToolTip(tip);
    btn->setStyleSheet(pill_btn_style());
    connect(btn, &QPushButton::clicked, this, std::forward<decltype(slot)>(slot));
    preset_row->addWidget(btn);
    return btn;
  };
  preset_all_btn_ = make_preset(QStringLiteral("All dates"),
                                QStringLiteral("Show all dated decisions and §1 canon rules"),
                                [this]() {
                                  filter_opts_.canon_rules_only = false;
                                  set_date_range(QString(), QString());
                                });
  preset_7d_btn_ = make_preset(
      QStringLiteral("7d"), QStringLiteral("Decisions from the last 7 days"), [this]() {
        filter_opts_.canon_rules_only = false;
        const QDate today = atlas::today();
        set_date_range(today.addDays(-7).toString(Qt::ISODate), today.toString(Qt::ISODate));
      });
  preset_30d_btn_ = make_preset(
      QStringLiteral("30d"), QStringLiteral("Decisions from the last 30 days"), [this]() {
        filter_opts_.canon_rules_only = false;
        const QDate today = atlas::today();
        set_date_range(today.addDays(-30).toString(Qt::ISODate), today.toString(Qt::ISODate));
      });
  preset_rules_btn_ = make_preset(QStringLiteral("§1 Rules"),
                                  QStringLiteral("Show only undated lore_bible §1 canon rules"),
                                  [this]() { set_canon_rules_only(!filter_opts_.canon_rules_only); });
  preset_row->addStretch(1);
  flay->addLayout(preset_row);

  // Row 3: Entity filter chip from current selection + Clear filters.
  auto* ent_row = new QHBoxLayout();
  ent_row->setSpacing(5);

  active_entity_chip_ = new QPushButton(filter_card);
  active_entity_chip_->setCursor(Qt::PointingHandCursor);
  active_entity_chip_->setVisible(false);
  connect(active_entity_chip_, &QPushButton::clicked, this,
          &AtlasDecisionsPanel::clear_entity_filter);
  ent_row->addWidget(active_entity_chip_);

  selection_entity_chip_ = new QPushButton(filter_card);
  selection_entity_chip_->setCursor(Qt::PointingHandCursor);
  selection_entity_chip_->setVisible(false);
  connect(selection_entity_chip_, &QPushButton::clicked, this, [this]() {
    if (!current_selection_id_.isEmpty()) {
      set_entity_filter(current_selection_id_);
    }
  });
  ent_row->addWidget(selection_entity_chip_);

  entity_hint_label_ = new QLabel(
      QStringLiteral("Select a pin, building, or character to filter decisions by entity."),
      filter_card);
  entity_hint_label_->setWordWrap(true);
  entity_hint_label_->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Minimum);
  entity_hint_label_->setStyleSheet(
      "QLabel { background: transparent; border: none; color: #7e6c5c; font-size: 10px; }");
  ent_row->addWidget(entity_hint_label_, 1);
  ent_row->addStretch(1);

  clear_filters_btn_ = new QPushButton(QStringLiteral("Clear filters"), filter_card);
  clear_filters_btn_->setCursor(Qt::PointingHandCursor);
  clear_filters_btn_->setToolTip(QStringLiteral("Clear entity and date-range filters"));
  clear_filters_btn_->setStyleSheet(
      "QPushButton { background: #2c1b16; color: #f4b4a8; border: 1px solid #6b3b32; "
      "border-radius: 8px; padding: 2px 7px; font-size: 10px; font-weight: bold; }"
      "QPushButton:hover { background: #3f241d; border-color: #e06a5c; }");
  clear_filters_btn_->setVisible(false);
  connect(clear_filters_btn_, &QPushButton::clicked, this,
          &AtlasDecisionsPanel::clear_all_filters);
  ent_row->addWidget(clear_filters_btn_);
  flay->addLayout(ent_row);

  summary_label_ =
      new QLabel(QStringLiteral("Ready · open Decisions to load canon ledger."), filter_card);
  summary_label_->setWordWrap(true);
  summary_label_->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Minimum);
  summary_label_->setStyleSheet(
      "QLabel { background: transparent; border: none; color: #9e8a78; font-size: 11px; }");
  flay->addWidget(summary_label_);
  root->addWidget(filter_card);

  // Scrollable list of decision cards.
  scroll_area_ = new QScrollArea(this);
  scroll_area_->setWidgetResizable(true);
  scroll_area_->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
  scroll_area_->setStyleSheet("QScrollArea { background: transparent; border: none; }");

  cards_host_ = new QWidget(scroll_area_);
  cards_host_->setMinimumWidth(0);
  cards_layout_ = new QVBoxLayout(cards_host_);
  cards_layout_->setContentsMargins(0, 0, 4, 8);
  cards_layout_->setSpacing(8);
  cards_layout_->addStretch(1);
  scroll_area_->setWidget(cards_host_);
  root->addWidget(scroll_area_, 1);
}

void AtlasDecisionsPanel::restore_persisted_filters() {
  restoring_ = true;
  filter_opts_.entity_id = rp::dashboard::common::LayoutStore::load_filter_string(
                               kScreenId, kEntityIdKey, QString())
                               .trimmed()
                               .toStdString();
  filter_opts_.date_from = rp::dashboard::common::LayoutStore::load_filter_string(
                               kScreenId, kDateFromKey, QString())
                               .trimmed()
                               .toStdString();
  filter_opts_.date_to = rp::dashboard::common::LayoutStore::load_filter_string(
                             kScreenId, kDateToKey, QString())
                             .trimmed()
                             .toStdString();
  filter_opts_.canon_rules_only =
      rp::dashboard::common::LayoutStore::load_filter_bool(kScreenId, kCanonRulesOnlyKey, false);
  refresh_filter_controls();
  refresh_entity_chip_row();
  restoring_ = false;
}

void AtlasDecisionsPanel::save_persisted_filters() {
  if (restoring_) return;
  rp::dashboard::common::LayoutStore::save_filter_string(
      kScreenId, kEntityIdKey, QString::fromStdString(filter_opts_.entity_id));
  rp::dashboard::common::LayoutStore::save_filter_string(
      kScreenId, kDateFromKey, QString::fromStdString(filter_opts_.date_from));
  rp::dashboard::common::LayoutStore::save_filter_string(
      kScreenId, kDateToKey, QString::fromStdString(filter_opts_.date_to));
  rp::dashboard::common::LayoutStore::save_filter_bool(
      kScreenId, kCanonRulesOnlyKey, filter_opts_.canon_rules_only);
}

void AtlasDecisionsPanel::ensure_loaded() {
  if (!loaded_once_) refresh();
}

void AtlasDecisionsPanel::refresh() {
  if (!api_) {
    status_strip_->set_error(
        QStringLiteral("Control API client not attached; cannot fetch /lore/decisions."));
    summary_label_->setText(QStringLiteral("Offline — control API not attached."));
    emit decisions_load_completed(false);
    return;
  }

  loaded_once_ = true;
  const uint64_t gen = ++fetch_generation_;
  status_strip_->set_loading(QStringLiteral("Loading canon decisions from /lore/decisions…"));

  QPointer<AtlasDecisionsPanel> self(this);
  api_->get_json(QStringLiteral("/lore/decisions"),
                 [self, gen](const rp::dashboard::ApiResponse& resp) {
                   if (!self || gen != self->fetch_generation_) return;

                   if (!resp.ok || resp.status >= 400) {
                     const std::string body(resp.raw_body.constData(),
                                            static_cast<size_t>(resp.raw_body.size()));
                     const std::string msg = format_decisions_fetch_error(
                         resp.status, resp.error.toStdString(), body);
                     self->has_payload_ = false;
                     self->ledger_ = LoreDecisionsLedger{};
                     self->displayed_.clear();
                     self->clear_cards();
                     self->status_strip_->set_error(QString::fromStdString(msg));
                     self->summary_label_->setText(
                         QStringLiteral("Could not load canon decisions."));
                     emit self->decisions_load_completed(false);
                     return;
                   }

                   const std::string body(resp.raw_body.constData(),
                                          static_cast<size_t>(resp.raw_body.size()));
                   std::string parse_err;
                   if (!self->load_decisions_json(body, &parse_err)) {
                     self->status_strip_->set_error(
                         QStringLiteral("Invalid /lore/decisions payload: %1")
                             .arg(QString::fromStdString(parse_err)));
                     self->summary_label_->setText(
                         QStringLiteral("Invalid response from /lore/decisions."));
                     emit self->decisions_load_completed(false);
                     return;
                   }

                   emit self->decisions_load_completed(true);
                 });
}

bool AtlasDecisionsPanel::load_decisions_json(const std::string& json_text,
                                              std::string* error_out) {
  LoreDecisionsLedger parsed;
  if (!parse_lore_decisions_json(json_text, parsed, error_out)) {
    return false;
  }
  loaded_once_ = true;
  has_payload_ = true;
  ledger_ = std::move(parsed);
  render_limit_ = kInitialRenderLimit;
  apply_filters_and_rebuild();
  return true;
}

void AtlasDecisionsPanel::set_entity_filter(const QString& id) {
  const std::string cleaned = id.trimmed().toStdString();
  if (filter_opts_.entity_id == cleaned) {
    refresh_entity_chip_row();
    return;
  }
  filter_opts_.entity_id = cleaned;
  render_limit_ = kInitialRenderLimit;
  save_persisted_filters();
  if (has_payload_) {
    apply_filters_and_rebuild();
  } else {
    refresh_filter_controls();
    refresh_entity_chip_row();
  }
}

void AtlasDecisionsPanel::clear_entity_filter() { set_entity_filter(QString()); }

void AtlasDecisionsPanel::set_date_range(const QString& from_iso, const QString& to_iso) {
  const std::string f = from_iso.trimmed().toStdString();
  const std::string t = to_iso.trimmed().toStdString();
  filter_opts_.date_from = is_valid_decision_iso_date(f) ? f : std::string();
  filter_opts_.date_to = is_valid_decision_iso_date(t) ? t : std::string();
  if (!filter_opts_.date_from.empty() || !filter_opts_.date_to.empty()) {
    filter_opts_.canon_rules_only = false;
  }
  render_limit_ = kInitialRenderLimit;
  save_persisted_filters();
  if (has_payload_) {
    apply_filters_and_rebuild();
  } else {
    refresh_filter_controls();
    refresh_entity_chip_row();
  }
}

void AtlasDecisionsPanel::set_canon_rules_only(bool enabled) {
  filter_opts_.canon_rules_only = enabled;
  if (enabled) {
    filter_opts_.date_from.clear();
    filter_opts_.date_to.clear();
  }
  render_limit_ = kInitialRenderLimit;
  save_persisted_filters();
  if (has_payload_) {
    apply_filters_and_rebuild();
  } else {
    refresh_filter_controls();
    refresh_entity_chip_row();
  }
}

void AtlasDecisionsPanel::clear_all_filters() {
  const std::string keep_search = filter_opts_.search_query;
  filter_opts_ = DecisionsFilterOptions{};
  filter_opts_.search_query = keep_search;
  render_limit_ = kInitialRenderLimit;
  save_persisted_filters();
  if (has_payload_) {
    apply_filters_and_rebuild();
  } else {
    refresh_filter_controls();
    refresh_entity_chip_row();
  }
}

void AtlasDecisionsPanel::reset_layout() {
  restoring_ = true;
  filter_opts_ = DecisionsFilterOptions{};
  restoring_ = false;
  save_persisted_filters();
  render_limit_ = kInitialRenderLimit;
  if (has_payload_) {
    apply_filters_and_rebuild();
  } else {
    refresh_filter_controls();
    refresh_entity_chip_row();
  }
}

QString AtlasDecisionsPanel::summary_text() const {
  return summary_label_ ? summary_label_->text() : QString();
}

}  // namespace rp::dashboard::atlas_shell
