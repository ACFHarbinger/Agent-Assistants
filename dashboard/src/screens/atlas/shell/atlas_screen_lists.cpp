#include "screens/atlas/shell/atlas_screen_detail.hpp"
#include "screens/atlas/common/atlas_today.hpp"

namespace rp::dashboard::atlas_shell {

void AtlasWidget::refresh_mentions_section() {
  if (!mentions_section_) return;
  if (selection_kind_ == SelectionKind::None || selected_id_.isEmpty()) {
    mentions_section_->clear_selection();
    mentions_section_->hide();
    sync_docs_health_entity_filter();
    return;
  }
  mentions_section_->show();

  if (concordance_loading_ && !concordance_loaded_) {
    mentions_section_->set_loading();
    sync_docs_health_entity_filter();
    return;
  }
  if (!concordance_error_.isEmpty() && !concordance_loaded_) {
    mentions_section_->set_error(concordance_error_);
    sync_docs_health_entity_filter();
    return;
  }
  if (!concordance_loaded_) {
    ConcordanceEntityMentions empty;
    empty.entity_id = selected_id_.toStdString();
    mentions_section_->set_mentions(empty);
    sync_docs_health_entity_filter();
    return;
  }

  std::string group_hint;
  switch (selection_kind_) {
    case SelectionKind::Region:
      group_hint = "regions";
      break;
    case SelectionKind::Building:
      group_hint = "buildings";
      break;
    case SelectionKind::Character:
      group_hint = "characters";
      break;
    case SelectionKind::Faction:
      group_hint = "factions";
      break;
    case SelectionKind::None:
      break;
  }
  mentions_section_->set_mentions(
      collect_entity_mentions(concordance_, selected_id_.toStdString(), group_hint));
  sync_docs_health_entity_filter();
}

void AtlasWidget::refresh_retired_names_panel() {
  if (!retired_names_panel_) return;
  if (concordance_loading_ && !concordance_loaded_) {
    retired_names_panel_->set_loading();
    return;
  }
  if (!concordance_error_.isEmpty() && !concordance_loaded_) {
    retired_names_panel_->set_error(concordance_error_);
    return;
  }
  const LoreConcordance* conc_ptr = concordance_loaded_ ? &concordance_ : nullptr;
  retired_names_panel_->set_summary(build_retired_names_summary(index_, conc_ptr));
  retired_names_panel_->set_search_query(search_query());
}

void AtlasWidget::sync_docs_health_entity_filter() {
  if (!docs_health_panel_) return;
  if (selection_kind_ == SelectionKind::None || selected_id_.isEmpty() || !concordance_loaded_) {
    docs_health_panel_->clear_entity_filter();
    return;
  }

  std::string group_hint;
  QString display_label = selected_id_;
  switch (selection_kind_) {
    case SelectionKind::Region:
      group_hint = "regions";
      if (const auto* r = find_region(index_, selected_id_.toStdString())) {
        display_label = QString::fromStdString(r->title);
      }
      break;
    case SelectionKind::Building:
      group_hint = "buildings";
      if (const auto fb = find_building(index_, selected_id_.toStdString(),
                                        selected_building_region_id_.toStdString());
          fb.building) {
        display_label = QString::fromStdString(fb.building->title);
      }
      break;
    case SelectionKind::Character:
      group_hint = "characters";
      if (const auto* ch = find_character(index_, selected_id_.toStdString())) {
        display_label = QString::fromStdString(ch->name);
      }
      break;
    case SelectionKind::Faction:
      group_hint = "factions";
      if (const auto* fac = find_faction(index_, selected_id_.toStdString())) {
        display_label = QString::fromStdString(fac->name);
      }
      break;
    case SelectionKind::None:
      break;
  }

  const auto files =
      mentioned_files_for_entity(concordance_, selected_id_.toStdString(), group_hint);
  docs_health_panel_->set_entity_filter(selected_id_, display_label, files);
}

void AtlasWidget::refresh_directory() {
  if (!directory_list_) return;
  directory_list_->clear();
  const QString q = normalize_q(search_query());
  int count = 0;

  for (const auto& r : index_.regions) {
    if (undecided_only_ && !is_region_undecided(r)) continue;
    if (!region_matches_search(r, q)) continue;
    auto* item = new QListWidgetItem(
        QStringLiteral("Pin · %1  (%2 / %3)")
            .arg(QString::fromStdString(r.title),
                 QString::fromStdString(display_confidence(r.placement_confidence)),
                 QString::fromStdString(display_coord_confidence(r.coord_confidence))));
    item->setData(Qt::UserRole, "pin");
    item->setData(Qt::UserRole + 1, QString::fromStdString(r.id));
    directory_list_->addItem(item);
    ++count;
  }

  for (const auto& ch : index_.characters) {
    if (undecided_only_ && !is_character_undecided(ch)) continue;
    if (!character_matches_search(ch, q)) continue;
    auto* item = new QListWidgetItem(
        QStringLiteral("Cast · %1  (%2)")
            .arg(QString::fromStdString(ch.name),
                 QString::fromStdString(ch.kind.empty() ? "?" : ch.kind)));
    item->setData(Qt::UserRole, "who");
    item->setData(Qt::UserRole + 1, QString::fromStdString(ch.id));
    directory_list_->addItem(item);
    ++count;
  }

  for (const auto& fac : index_.factions) {
    if (!q.isEmpty() && !matches_query(q, fac.name) && !matches_query(q, fac.id)) continue;
    auto* item = new QListWidgetItem(
        QStringLiteral("Faction · %1").arg(QString::fromStdString(fac.name)));
    item->setData(Qt::UserRole, "faction");
    item->setData(Qt::UserRole + 1, QString::fromStdString(fac.id));
    directory_list_->addItem(item);
    ++count;
  }

  // Muted retired-name search hits (#320): shown only when searching, jumping to the current
  // live entity without ever resolving as a live alias.
  if (!q.isEmpty()) {
    const auto retired_hits = search_retired_names(index_, search_query().toStdString());
    for (const auto& hit : retired_hits) {
      if (hit.former_of_id.empty() || hit.current_entity_kind.empty()) continue;
      auto* item = new QListWidgetItem(QString::fromStdString(hit.directory_label));
      item->setForeground(QColor(158, 142, 174));
      QFont f = item->font();
      f.setItalic(true);
      item->setFont(f);
      item->setToolTip(QString::fromStdString(hit.subtitle));
      if (hit.current_entity_kind == "character") {
        item->setData(Qt::UserRole, QStringLiteral("retired_who"));
      } else if (hit.current_entity_kind == "region") {
        item->setData(Qt::UserRole, QStringLiteral("retired_pin"));
      } else if (hit.current_entity_kind == "faction") {
        item->setData(Qt::UserRole, QStringLiteral("retired_faction"));
      }
      item->setData(Qt::UserRole + 1, QString::fromStdString(hit.former_of_id));
      directory_list_->addItem(item);
      ++count;
    }
  }

  if (tab_directory_btn_) {
    tab_directory_btn_->setText(QStringLiteral("Directory (%1)").arg(count));
  }
}

CompletenessFeeds AtlasWidget::current_completeness_feeds() const {
  CompletenessFeeds feeds;
  feeds.open_questions = &open_questions_;
  feeds.open_questions_loaded = open_questions_loaded_;
  feeds.concordance = &concordance_;
  feeds.concordance_loaded = concordance_loaded_;
  feeds.docs_health = &docs_health_;
  feeds.docs_health_loaded = docs_health_loaded_;
  feeds.ref_date_iso = atlas::today().toString(Qt::ISODate).toStdString();
  return feeds;
}

void AtlasWidget::refresh_completeness_card() {
  if (!completeness_card_) return;
  if (!index_loaded_ || selection_kind_ == SelectionKind::None || selected_id_.isEmpty()) {
    completeness_card_->clear();
    completeness_card_->hide();
    return;
  }
  CompletenessEntityKind k = CompletenessEntityKind::Character;
  if (selection_kind_ == SelectionKind::Region) {
    k = CompletenessEntityKind::Region;
  } else if (selection_kind_ == SelectionKind::Faction) {
    k = CompletenessEntityKind::Faction;
  } else if (selection_kind_ == SelectionKind::Building) {
    k = CompletenessEntityKind::Building;
  }
  const EntityCompleteness data = evaluate_entity_completeness(
      index_, k, selected_id_.toStdString(), selected_building_region_id_.toStdString(),
      current_completeness_feeds());
  completeness_card_->set_completeness(data);
  completeness_card_->show();
}

void AtlasWidget::set_gaps_sort_by_missing(bool enabled) {
  sort_gaps_by_missing_ = enabled;
  if (gaps_sort_missing_btn_ && gaps_sort_missing_btn_->isChecked() != enabled) {
    gaps_sort_missing_btn_->blockSignals(true);
    gaps_sort_missing_btn_->setChecked(enabled);
    gaps_sort_missing_btn_->blockSignals(false);
  }
  refresh_open_gaps();
}

QStringList AtlasWidget::gaps_list_items() const {
  QStringList out;
  if (!gaps_list_) return out;
  out.reserve(gaps_list_->count());
  for (int i = 0; i < gaps_list_->count(); ++i) {
    if (auto* item = gaps_list_->item(i)) out << item->text();
  }
  return out;
}

QStringList AtlasWidget::directory_item_labels() const {
  QStringList out;
  if (!directory_list_) return out;
  for (int i = 0; i < directory_list_->count(); ++i) {
    if (auto* item = directory_list_->item(i)) {
      out.push_back(item->text());
    }
  }
  return out;
}

bool AtlasWidget::click_directory_item_at(int row) {
  if (!directory_list_ || row < 0 || row >= directory_list_->count()) return false;
  auto* item = directory_list_->item(row);
  if (!item) return false;
  emit directory_list_->itemClicked(item);
  return true;
}

void AtlasWidget::refresh_open_gaps() {
  if (!gaps_list_) return;
  gaps_list_->clear();
  const QString q = normalize_q(search_query());
  int count = 0;

  if (sort_gaps_by_missing_) {
    const auto ranked = build_completeness_ranking(index_, current_completeness_feeds(), true);
    for (const auto& c : ranked) {
      const std::string row_text = format_ranking_row_text(c);
      if (!q.isEmpty() && !matches_query(q, c.display_name) && !matches_query(q, c.id) &&
          !matches_query(q, row_text)) {
        continue;
      }
      auto* item = new QListWidgetItem(QString::fromStdString(row_text));
      QString target_kind = QStringLiteral("who");
      if (c.kind == CompletenessEntityKind::Region) {
        target_kind = QStringLiteral("pin");
      } else if (c.kind == CompletenessEntityKind::Faction) {
        target_kind = QStringLiteral("faction");
      } else if (c.kind == CompletenessEntityKind::Building) {
        target_kind = QStringLiteral("building");
      }
      item->setData(Qt::UserRole, target_kind);
      item->setData(Qt::UserRole + 1, QString::fromStdString(c.id));
      if (c.kind == CompletenessEntityKind::Building) {
        item->setData(Qt::UserRole + 2, QString::fromStdString(c.parent_region_id));
      }
      gaps_list_->addItem(item);
      ++count;
    }
    open_gaps_count_ = count;
    if (lint_gaps_header_label_) {
      lint_gaps_header_label_->setText(QStringLiteral("Entities by Most Missing (%1)").arg(count));
    }
    if (tab_gaps_btn_) {
      tab_gaps_btn_->setText(QStringLiteral("Gaps (%1)").arg(count));
    }
    return;
  }

  const auto gaps = collect_open_gaps(index_);
  for (const auto& g : gaps) {
    if (!q.isEmpty() && !matches_query(q, g.title) && !matches_query(q, g.reason) &&
        !matches_query(q, g.target_id)) {
      continue;
    }
    auto* item = new QListWidgetItem(
        QStringLiteral("%1 — %2").arg(QString::fromStdString(g.title),
                                      QString::fromStdString(g.reason)));
    item->setData(Qt::UserRole, QString::fromStdString(g.target_kind));
    item->setData(Qt::UserRole + 1, QString::fromStdString(g.target_id));
    gaps_list_->addItem(item);
    ++count;
  }
  open_gaps_count_ = count;
  if (lint_gaps_header_label_) {
    lint_gaps_header_label_->setText(QStringLiteral("Index & Lint Gaps (%1)").arg(count));
  }
  if (tab_gaps_btn_) {
    tab_gaps_btn_->setText(QStringLiteral("Gaps (%1)").arg(count));
  }
}

QString AtlasWidget::active_deep_link() const {
  if (selection_kind_ == SelectionKind::Region) {
    return QString::fromStdString(format_atlas_pin_uri(selected_id_.toStdString(), view_mode_));
  }
  if (selection_kind_ == SelectionKind::Building && !selected_building_region_id_.isEmpty()) {
    return QString::fromStdString(
        format_atlas_pin_uri(selected_building_region_id_.toStdString(), view_mode_));
  }
  if (selection_kind_ == SelectionKind::Character) {
    return QString::fromStdString(format_atlas_character_uri(selected_id_.toStdString(), view_mode_));
  }
  return QStringLiteral("#/atlas");
}

bool AtlasWidget::causeway_list_visible() const {
  return causeway_group_ && !causeway_group_->isHidden();
}

QStringList AtlasWidget::causeway_listed_titles() const { return causeway_titles_; }

bool AtlasWidget::mechanics_section_visible() const {
  return mechanics_group_ && !mechanics_group_->isHidden();
}

QString AtlasWidget::inspector_title() const {
  return title_label_ ? title_label_->text() : QString();
}

QString AtlasWidget::inspector_confidence_summary() const {
  QStringList parts;
  if (primary_conf_chip_ && !primary_conf_chip_->isHidden()) parts << primary_conf_chip_->text();
  if (secondary_conf_chip_ && !secondary_conf_chip_->isHidden()) {
    parts << secondary_conf_chip_->text();
  }
  return parts.join(" | ");
}

QString AtlasWidget::inspector_source_summary() const {
  return source_text_label_ ? source_text_label_->text() : QString();
}

QString AtlasWidget::inspector_description() const {
  return description_label_ ? description_label_->text() : QString();
}

QString AtlasWidget::inspector_last_changed_summary() const {
  return last_changed_label_ ? last_changed_label_->text() : QString();
}

QString AtlasWidget::inspector_last_changed_sha() const { return last_changed_full_sha_; }

QString AtlasWidget::inspector_open_questions_summary() const {
  return inspector_open_questions_btn_ ? inspector_open_questions_btn_->text() : QString();
}

PortraitVisualState AtlasWidget::hero_portrait_state() const {
  return hero_avatar_ ? hero_avatar_->visual_state() : PortraitVisualState::Missing;
}

bool AtlasWidget::hero_portrait_has_image() const {
  return hero_avatar_ && hero_avatar_->has_image();
}

// ===========================================================================
// AtlasScreen (rp::dashboard::Screen adapter)
// ===========================================================================

}  // namespace rp::dashboard::atlas_shell
