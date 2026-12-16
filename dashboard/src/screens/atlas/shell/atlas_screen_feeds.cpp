#include "screens/atlas/shell/atlas_screen_detail.hpp"

namespace rp::dashboard::atlas_shell {

void AtlasWidget::reload() {
  if (!api_) {
    status_strip_->set_error("Control API client not attached; cannot fetch /lore/index.");
    emit index_load_completed(false);
    return;
  }

  fetch_in_flight_ = true;
  const uint64_t gen = ++fetch_generation_;
  status_strip_->set_loading("Loading lore index from /lore/index...");

  api_->get_json(QStringLiteral("/lore/index"), [this, gen](const rp::dashboard::ApiResponse& resp) {
    if (gen != fetch_generation_) return;
    fetch_in_flight_ = false;
    if (!resp.ok || resp.status >= 400) {
      const std::string msg = format_lore_fetch_error(
          resp.status, resp.error.toStdString(),
          std::string(resp.raw_body.constData(), static_cast<size_t>(resp.raw_body.size())));
      status_strip_->set_error(QString::fromStdString(msg));
      if (status_cb_) status_cb_(msg);
      emit index_load_completed(false);
      if (reload_after_inflight_) {
        reload_after_inflight_ = false;
        QMetaObject::invokeMethod(this, [this]() { reload(); }, Qt::QueuedConnection);
      }
      return;
    }

    std::string parse_err;
    const std::string raw(resp.raw_body.constData(), static_cast<size_t>(resp.raw_body.size()));
    if (!load_index_json(raw, &parse_err)) {
      const QString msg = QStringLiteral("Invalid /lore/index payload: %1")
                              .arg(QString::fromStdString(parse_err));
      status_strip_->set_error(msg);
      emit index_load_completed(false);
      return;
    }
    reload_after_inflight_ = false;
    emit index_load_completed(true);
  });

  // Fetch per-entity last-changed provenance (#296) and open questions (#302) alongside /lore/index.
  refresh_entity_changes();
  refresh_open_questions();
  if (changes_panel_ &&
      (drawer_tab_ == DrawerTab::Changes || changes_panel_->loaded_once() ||
       (map_widget_ && map_widget_->changed_since_enabled()))) {
    changes_panel_->refresh();
  }
  if (decisions_panel_ &&
      (drawer_tab_ == DrawerTab::Decisions || decisions_panel_->loaded_once())) {
    decisions_panel_->refresh();
  }
  if (timeline_panel_ && (drawer_tab_ == DrawerTab::Timeline || timeline_panel_->loaded_once())) {
    timeline_panel_->refresh();
  }
  // Fetch read-only concordance once per index load and cache client-side (#301).
  refresh_concordance();
  // Fetch read-only docs link health once per index load (#307 / #312).
  refresh_docs_health();
}

void AtlasWidget::refresh_open_questions() {
  if (!api_) {
    open_questions_loading_ = false;
    open_questions_error_ = QStringLiteral("Control API client not attached; cannot fetch /lore/open-questions.");
    if (open_questions_panel_) open_questions_panel_->set_error(open_questions_error_);
    refresh_inspector_open_questions_row();
    emit open_questions_load_completed(false);
    return;
  }

  open_questions_loading_ = true;
  open_questions_error_.clear();
  const uint64_t gen = ++open_questions_generation_;
  if (open_questions_panel_) {
    open_questions_panel_->set_loading(QStringLiteral("Loading open questions from /lore/open-questions…"));
  }
  refresh_inspector_open_questions_row();

  api_->get_json(QStringLiteral("/lore/open-questions?format=json"),
                 [this, gen](const rp::dashboard::ApiResponse& resp) {
                   if (gen != open_questions_generation_) return;
                   open_questions_loading_ = false;
                   const std::string raw(resp.raw_body.constData(),
                                         static_cast<size_t>(resp.raw_body.size()));
                   if (!resp.ok || resp.status >= 400) {
                     open_questions_error_ = QString::fromStdString(
                         format_open_questions_fetch_error(resp.status, resp.error.toStdString(), raw));
                     if (open_questions_panel_) open_questions_panel_->set_error(open_questions_error_);
                     refresh_inspector_open_questions_row();
                     emit open_questions_load_completed(false);
                     return;
                   }

                   std::string parse_err;
                   if (!load_open_questions_json(raw, &parse_err)) {
                     open_questions_error_ = QStringLiteral("Invalid /lore/open-questions payload: %1")
                                                 .arg(QString::fromStdString(parse_err));
                     if (open_questions_panel_) open_questions_panel_->set_error(open_questions_error_);
                     refresh_inspector_open_questions_row();
                     emit open_questions_load_completed(false);
                     return;
                   }
                   emit open_questions_load_completed(true);
                 });
}

bool AtlasWidget::load_open_questions_json(const std::string& json_text, std::string* error_out) {
  OpenQuestionsReport parsed;
  if (!parse_lore_open_questions_json(json_text, parsed, error_out)) {
    return false;
  }
  open_questions_ = std::move(parsed);
  open_questions_loaded_ = true;
  open_questions_loading_ = false;
  open_questions_error_.clear();
  if (open_questions_panel_) open_questions_panel_->set_report(open_questions_);
  refresh_inspector_open_questions_row();
  refresh_completeness_card();
  if (sort_gaps_by_missing_) refresh_open_gaps();
  if (tab_gaps_btn_) {
    tab_gaps_btn_->setToolTip(
        QStringLiteral("Open Gaps (%1 lint gaps · %2 open questions across %3 groups)")
            .arg(open_gaps_count_)
            .arg(open_questions_.total_questions)
            .arg(open_questions_.groups.size()));
  }
  return true;
}

void AtlasWidget::refresh_docs_health() {
  if (!api_) {
    docs_health_loading_ = false;
    docs_health_loaded_ = false;
    docs_health_error_ =
        QStringLiteral("Control API client not attached; cannot fetch /lore/docs-links.");
    if (docs_health_panel_) docs_health_panel_->set_error(docs_health_error_);
    emit docs_health_load_completed(false);
    return;
  }

  docs_health_loading_ = true;
  docs_health_error_.clear();
  const uint64_t gen = ++docs_health_generation_;
  if (docs_health_panel_) {
    docs_health_panel_->set_loading(
        QStringLiteral("Loading docs link health from /lore/docs-links…"));
  }

  api_->get_json(QStringLiteral("/lore/docs-links"),
                 [this, gen](const rp::dashboard::ApiResponse& resp) {
                   if (gen != docs_health_generation_) return;
                   docs_health_loading_ = false;
                   const std::string raw(resp.raw_body.constData(),
                                         static_cast<size_t>(resp.raw_body.size()));
                   if (!resp.ok || resp.status >= 400) {
                     docs_health_loaded_ = false;
                     docs_health_error_ = QString::fromStdString(
                         format_docs_health_fetch_error(resp.status, resp.error.toStdString(), raw));
                     if (docs_health_panel_) docs_health_panel_->set_error(docs_health_error_);
                     emit docs_health_load_completed(false);
                     return;
                   }

                   std::string parse_err;
                   if (!load_docs_health_json(raw, &parse_err)) {
                     docs_health_loaded_ = false;
                     docs_health_error_ = QStringLiteral("Invalid /lore/docs-links payload: %1")
                                              .arg(QString::fromStdString(parse_err));
                     if (docs_health_panel_) docs_health_panel_->set_error(docs_health_error_);
                     emit docs_health_load_completed(false);
                     return;
                   }
                   emit docs_health_load_completed(true);
                 });
}

bool AtlasWidget::load_docs_health_json(const std::string& json_text, std::string* error_out) {
  DocsHealthReport parsed;
  if (!parse_lore_docs_links_json(json_text, parsed, error_out)) {
    return false;
  }
  docs_health_ = std::move(parsed);
  docs_health_loaded_ = true;
  docs_health_loading_ = false;
  docs_health_error_.clear();
  if (docs_health_panel_) docs_health_panel_->set_report(docs_health_);
  refresh_completeness_card();
  if (sort_gaps_by_missing_) refresh_open_gaps();
  return true;
}

bool AtlasWidget::open_question_source(const QString& file_rel, const QString& anchor,
                                       const QString& quote, int line, bool show_dialog) {
  SourceRef ref;
  ref.file = file_rel.trimmed().toStdString();
  ref.anchor = anchor.trimmed().toStdString();
  ref.quote = quote.trimmed().toStdString();
  ref.line = line > 0 ? line : 0;

  const auto resolved = resolve_source_path(repo_root_, ref.file);
  if (!resolved.ok || !resolved.exists) {
    if (status_cb_) status_cb_(resolved.reason);
    return false;
  }

  const int resolved_line = locate_source_line(resolved.absolute_path, ref);
  last_opened_source_file_ = QString::fromStdString(ref.file);
  last_opened_source_line_ = resolved_line;
  emit source_open_requested(last_opened_source_file_, QString::fromStdString(ref.anchor),
                             resolved_line);
  if (show_dialog) {
    show_source_preview_dialog(resolved.absolute_path, ref, resolved_line);
  }
  return true;
}

void AtlasWidget::open_entity_open_questions(const QString& group_id) {
  if (drawer_collapsed_) set_drawer_collapsed(false);
  set_drawer_tab(DrawerTab::OpenGaps);
  if (open_questions_panel_) {
    if (!group_id.trimmed().isEmpty()) {
      open_questions_panel_->focus_entity_group(group_id);
    } else {
      open_questions_panel_->clear_entity_focus();
    }
  }
}

void AtlasWidget::focus_entity_from_open_question(const QString& group_id,
                                                  const QString& group_label,
                                                  const QString& anchor) {
  const std::string gid = group_id.trimmed().toStdString();
  const std::string glabel = group_label.trimmed().toStdString();
  const std::string anc = anchor.trimmed().toStdString();

  auto focus_character_keep_gaps = [this](const AtlasCharacter* ch) {
    selection_kind_ = SelectionKind::Character;
    selected_id_ = QString::fromStdString(ch->id);
    selected_building_region_id_.clear();
    const auto linked = regions_for_character(index_, ch->id);
    const QString first_region =
        linked.empty() ? QString() : QString::fromStdString(linked.front().region_id);
    if (map_widget_) {
      map_widget_->set_selected_pin(first_region);
      map_widget_->focus_character(selected_id_);
    }
    sync_graph_selection();
    refresh_inspector(false);
    emit selection_changed(QStringLiteral("who"), selected_id_);
  };

  auto focus_region_keep_gaps = [this](const AtlasRegion* r) {
    selection_kind_ = SelectionKind::Region;
    selected_id_ = QString::fromStdString(r->id);
    selected_building_region_id_.clear();
    if (map_widget_) {
      map_widget_->set_selected_pin(selected_id_);
      map_widget_->focus_pin(selected_id_);
    }
    sync_graph_selection();
    refresh_inspector(false);
    emit selection_changed(QStringLiteral("pin"), selected_id_);
  };

  // 1. Check building anchor inside world_map.json first if present.
  if (!anc.empty() && anc[0] != '#') {
    const auto fb = find_building(index_, anc, gid);
    if (fb.region && fb.building) {
      selection_kind_ = SelectionKind::Building;
      selected_id_ = QString::fromStdString(fb.building->id);
      selected_building_region_id_ = QString::fromStdString(fb.region->id);
      if (map_widget_) {
        map_widget_->set_selected_pin(selected_building_region_id_);
        map_widget_->focus_pin(selected_building_region_id_);
      }
      sync_graph_selection();
      refresh_inspector(false);
      emit selection_changed(QStringLiteral("building"), selected_id_);
      return;
    }
  }

  // 2. Direct region or character match on group_id.
  if (const auto* r = find_region(index_, gid)) {
    focus_region_keep_gaps(r);
    return;
  }
  if (const auto* ch = find_character(index_, gid)) {
    focus_character_keep_gaps(ch);
    return;
  }

  // 3. Shared brief ("nyxara+vaelen"): focus the first resolvable member.
  for (const auto& member : split_group_member_ids(gid)) {
    if (const auto* ch = find_character(index_, member)) {
      focus_character_keep_gaps(ch);
      return;
    }
    if (const auto* r = find_region(index_, member)) {
      focus_region_keep_gaps(r);
      return;
    }
  }

  // 4. Unbriefed lint group ("char:<Display Name>") or label fallback.
  const std::string unbriefed = unbriefed_char_group_name(gid);
  if (!unbriefed.empty()) {
    if (const auto* ch = find_character(index_, unbriefed)) {
      focus_character_keep_gaps(ch);
      return;
    }
  }
  if (!glabel.empty()) {
    if (const auto* ch = find_character(index_, glabel)) {
      focus_character_keep_gaps(ch);
      return;
    }
    if (const auto* r = find_region(index_, glabel)) {
      focus_region_keep_gaps(r);
      return;
    }
  }
}

void AtlasWidget::refresh_inspector_open_questions_row() {
  if (!inspector_open_questions_btn_) return;
  active_open_questions_group_id_.clear();

  if (selection_kind_ == SelectionKind::None || selected_id_.isEmpty()) {
    inspector_open_questions_btn_->hide();
    return;
  }

  if (open_questions_loading_ && !open_questions_loaded_) {
    inspector_open_questions_btn_->setText(QStringLiteral("Open questions: loading…"));
    inspector_open_questions_btn_->setEnabled(false);
    inspector_open_questions_btn_->show();
    return;
  }
  if (!open_questions_error_.isEmpty() && !open_questions_loaded_) {
    inspector_open_questions_btn_->setText(QStringLiteral("Open questions: unavailable"));
    inspector_open_questions_btn_->setEnabled(true);
    inspector_open_questions_btn_->show();
    return;
  }
  if (!open_questions_loaded_) {
    inspector_open_questions_btn_->hide();
    return;
  }

  std::string kind_hint;
  std::string display_name;
  switch (selection_kind_) {
    case SelectionKind::Region:
      kind_hint = "region";
      if (const auto* r = find_region(index_, selected_id_.toStdString())) display_name = r->title;
      break;
    case SelectionKind::Building:
      kind_hint = "building";
      if (const auto fb = find_building(index_, selected_id_.toStdString(),
                                        selected_building_region_id_.toStdString());
          fb.building) {
        display_name = fb.building->title;
      }
      break;
    case SelectionKind::Character:
      kind_hint = "character";
      if (const auto* ch = find_character(index_, selected_id_.toStdString())) display_name = ch->name;
      break;
    case SelectionKind::Faction:
      kind_hint = "faction";
      if (const auto* f = find_faction(index_, selected_id_.toStdString())) display_name = f->name;
      break;
    case SelectionKind::None:
      break;
  }

  const auto summary = summarize_entity_open_questions(
      open_questions_, selected_id_.toStdString(), display_name, kind_hint);
  const std::string ref_iso =
      open_questions_panel_ ? open_questions_panel_->effective_reference_date().toStdString()
                            : std::string();
  const QString text =
      QString::fromStdString(format_inspector_open_questions_summary(summary, ref_iso));
  active_open_questions_group_id_ = QString::fromStdString(summary.group_id);
  inspector_open_questions_btn_->setText(
      summary.count > 0 ? (text + QStringLiteral(" ▸")) : text);
  inspector_open_questions_btn_->setEnabled(summary.count > 0);
  inspector_open_questions_btn_->show();
}

}  // namespace rp::dashboard::atlas_shell
