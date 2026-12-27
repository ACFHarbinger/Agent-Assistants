#include "screens/atlas/common/atlas_style.hpp"
#include "screens/atlas/shell/atlas_changes_panel_detail.hpp"

namespace rp::dashboard::atlas_shell {

using namespace detail_atlas_changes_panel;

QString AtlasChangesPanel::active_since_label() const {
  if (!active_date_cutoff_.trimmed().isEmpty()) return active_date_cutoff_.trimmed();
  const QString typed = since_input();
  if (!typed.isEmpty()) return typed;
  if (!last_feed_.since.empty()) return QString::fromStdString(last_feed_.since);
  return QString::fromLatin1(kDefaultSince);
}

QString AtlasChangesPanel::display_label_for_entity_filter() const {
  if (filter_opts_.entity_id.empty()) return {};
  const QString qid = QString::fromStdString(filter_opts_.entity_id);
  const QString qkind = QString::fromStdString(filter_opts_.entity_kind);
  if (entity_resolver_) {
    const QString resolved = entity_resolver_(qkind, qid);
    if (!resolved.isEmpty()) return resolved;
  }
  if (!current_selection_id_.isEmpty() &&
      current_selection_id_.compare(qid, Qt::CaseInsensitive) == 0 &&
      !current_selection_label_.isEmpty()) {
    return current_selection_label_;
  }
  return qid;
}

QString AtlasChangesPanel::active_highlight_label() const {
  const std::string since_lbl = active_since_label().toStdString();
  const std::string entity_lbl = display_label_for_entity_filter().toStdString();
  return QString::fromStdString(
      format_changes_highlight_label(since_lbl, filter_opts_, entity_lbl));
}

void AtlasChangesPanel::set_selected_commit_sha(const QString& full_sha) {
  const QString cleaned = full_sha.trimmed();
  if (selected_commit_sha_ == cleaned) return;
  selected_commit_sha_ = cleaned;
  update_selected_commit_banner();
  rebuild_cards();
  emit commit_selected(selected_commit_sha_);
}

void AtlasChangesPanel::clear_selected_commit() {
  if (selected_commit_sha_.isEmpty()) return;
  selected_commit_sha_.clear();
  update_selected_commit_banner();
  rebuild_cards();
  emit commit_selected(QString());
}

void AtlasChangesPanel::update_selected_commit_banner() {
  if (!selected_commit_bar_ || !selected_commit_label_) return;
  if (selected_commit_sha_.isEmpty()) {
    selected_commit_bar_->setVisible(false);
    return;
  }
  const QString short_sha =
      QString::fromStdString(format_short_sha(selected_commit_sha_.toStdString()));
  selected_commit_label_->setText(
      QStringLiteral("Map highlight: commit %1 only").arg(short_sha));
  selected_commit_bar_->setVisible(true);
}

void AtlasChangesPanel::ensure_loaded() {
  if (!loaded_once_) refresh();
}

void AtlasChangesPanel::refresh() {
  const QString raw = since_input();
  const QString effective = raw.isEmpty() ? QString::fromLatin1(kDefaultSince) : raw;
  if (since_edit_ && raw.isEmpty()) {
    QSignalBlocker b(since_edit_);
    since_edit_->setText(effective);
  }
  if (!restoring_) {
    rp::dashboard::common::LayoutStore::save_filter_string(kScreenId, kSinceFilterKey, effective);
  }

  active_plan_ = build_since_query_plan(effective.toStdString(), kDateWindowFallbacks[0]);

  if (!api_) {
    status_strip_->set_error(
        QStringLiteral("Control API client not attached; cannot fetch /lore/changes."));
    summary_label_->setText(QStringLiteral("Offline — control API not attached."));
    emit feed_load_completed(false);
    return;
  }

  loaded_once_ = true;
  status_strip_->set_loading(
      QStringLiteral("Loading lore changes since %1…").arg(QString::fromStdString(active_plan_.raw_input)));
  fetch_with_plan(active_plan_, 0);
}

void AtlasChangesPanel::fetch_with_plan(const SinceQueryPlan& plan, int fallback_step) {
  if (!api_) return;
  const uint64_t gen = ++fetch_generation_;
  const QString route = QString::fromStdString(plan.route);

  api_->get_json(route, [this, gen, plan, fallback_step](const rp::dashboard::ApiResponse& resp) {
    if (gen != fetch_generation_) return;

    // On tiny/shallow repos, HEAD~200 may return HTTP 400; step down automatically
    // when filtering by an ISO calendar date.
    if (plan.kind == SinceQueryKind::IsoDate && resp.status == 400 &&
        fallback_step + 1 < static_cast<int>(kDateWindowFallbacks.size())) {
      const int next_step = fallback_step + 1;
      const SinceQueryPlan next_plan =
          build_since_query_plan(plan.raw_input, kDateWindowFallbacks[static_cast<size_t>(next_step)]);
      active_plan_ = next_plan;
      fetch_with_plan(next_plan, next_step);
      return;
    }

    if (!resp.ok || resp.status >= 400) {
      const std::string body(resp.raw_body.constData(), static_cast<size_t>(resp.raw_body.size()));
      const std::string msg =
          format_changes_fetch_error(resp.status, resp.error.toStdString(), body, plan.raw_input);
      last_feed_ = LoreRecentChangesFeed{};
      displayed_changes_.clear();
      raw_feed_json_.clear();
      filtered_feed_json_.clear();
      total_in_window_ = 0;
      entityless_in_window_ = 0;
      hidden_entityless_ = 0;
      selected_commit_sha_.clear();
      update_selected_commit_banner();
      refresh_filter_controls();
      refresh_author_combo();
      refresh_entity_chip_row();
      rebuild_cards();
      status_strip_->set_error(QString::fromStdString(msg));
      summary_label_->setText(
          resp.status == 400
              ? QStringLiteral("Invalid revision — enter a valid git ref or YYYY-MM-DD date, or pick a preset.")
              : QStringLiteral("Control server unavailable — start the server and click Retry."));
      emit feed_changed();
      emit feed_load_completed(false);
      return;
    }

    const std::string body(resp.raw_body.constData(), static_cast<size_t>(resp.raw_body.size()));
    std::string parse_err;
    if (!load_recent_changes_json(body, QString::fromStdString(plan.date_cutoff), &parse_err)) {
      status_strip_->set_error(
          QStringLiteral("Invalid /lore/changes payload: %1").arg(QString::fromStdString(parse_err)));
      summary_label_->setText(QStringLiteral("Invalid response from /lore/changes."));
      emit feed_load_completed(false);
      return;
    }

    emit feed_load_completed(true);
  });
}

bool AtlasChangesPanel::load_recent_changes_json(const std::string& json_text,
                                                 const QString& date_cutoff,
                                                 std::string* error_out) {
  LoreRecentChangesFeed parsed;
  if (!parse_lore_recent_changes_json(json_text, parsed, error_out)) {
    return false;
  }
  loaded_once_ = true;
  last_feed_ = std::move(parsed);
  raw_feed_json_ = json_text;
  active_date_cutoff_ = date_cutoff.trimmed();
  apply_filters_and_rebuild();
  return true;
}

void AtlasChangesPanel::apply_filters_and_rebuild() {
  refresh_filter_controls();
  refresh_author_combo();
  refresh_entity_chip_row();

  if (raw_feed_json_.empty()) {
    displayed_changes_.clear();
    filtered_feed_json_.clear();
    total_in_window_ = 0;
    entityless_in_window_ = 0;
    hidden_entityless_ = 0;
    rebuild_cards();
    emit feed_changed();
    return;
  }

  const std::string cutoff = active_date_cutoff_.toStdString();
  const ChangesFilterResult res = filter_lore_changes(last_feed_.changes, filter_opts_, cutoff);
  total_in_window_ = res.total_in_window;
  entityless_in_window_ = res.entityless_in_window;
  hidden_entityless_ = res.hidden_entityless;
  displayed_changes_ = res.entries;
  filtered_feed_json_ =
      serialize_changes_for_map_highlight_json(last_feed_, displayed_changes_, filter_opts_);

  // Refresh toggle label with live entity-less count in the active date window.
  refresh_filter_controls();

  // Clear stale commit selection if the newly filtered set no longer contains it.
  if (!selected_commit_sha_.isEmpty()) {
    const std::string want = selected_commit_sha_.toStdString();
    const bool still_present = std::any_of(
        displayed_changes_.begin(), displayed_changes_.end(),
        [&](const LoreChangeEntry& e) { return e.commit == want; });
    if (!still_present) {
      selected_commit_sha_.clear();
    }
  }
  update_selected_commit_banner();

  const QString head_short = QString::fromStdString(format_short_sha(last_feed_.head));
  const QString filter_desc =
      !cutoff.empty()
          ? QStringLiteral("since %1 (window %2)")
                .arg(QString::fromStdString(cutoff),
                     QString::fromStdString(last_feed_.since.empty() ? active_plan_.request_since
                                                                     : last_feed_.since))
          : QStringLiteral("since %1")
                .arg(QString::fromStdString(last_feed_.since.empty() ? active_plan_.raw_input
                                                                     : last_feed_.since));
  const QString hidden_note =
      hidden_entityless_ > 0
          ? QStringLiteral(" · %1 entity-less hidden").arg(hidden_entityless_)
          : QString();

  if (displayed_changes_.empty()) {
    if (total_in_window_ > 0) {
      status_strip_->set_empty(
          QStringLiteral("No commits match the active Changes filters (%1)").arg(filter_desc),
          QStringLiteral("Clear a filter, toggle 'Entity-less', or widen the Since range."));
    } else {
      status_strip_->set_empty(
          QStringLiteral("No lore changes %1").arg(filter_desc),
          QStringLiteral("Try an earlier revision (e.g. HEAD~50) or date, or click Reload after committing lore edits."));
    }
    summary_label_->setText(
        QStringLiteral("0 lore commits%1 · %2 · HEAD %3").arg(hidden_note, filter_desc, head_short));
  } else {
    status_strip_->clear();
    summary_label_->setText(
        QStringLiteral("%1 lore commit%2%3 · %4 · HEAD %5")
            .arg(displayed_changes_.size())
            .arg(displayed_changes_.size() == 1 ? QString() : QStringLiteral("s"), hidden_note,
                 filter_desc, head_short));
  }

  rebuild_cards();
  emit feed_changed();
}

void AtlasChangesPanel::refresh_filter_controls() {
  auto sync_checked = [](QPushButton* btn, bool checked) {
    if (!btn) return;
    QSignalBlocker b(btn);
    btn->setChecked(checked);
  };
  sync_checked(file_all_btn_, filter_opts_.file_category == ChangeFileCategory::All);
  sync_checked(file_bible_btn_, filter_opts_.file_category == ChangeFileCategory::LoreBible);
  sync_checked(file_briefs_btn_, filter_opts_.file_category == ChangeFileCategory::Briefs);
  sync_checked(file_wmap_btn_, filter_opts_.file_category == ChangeFileCategory::WorldMap);

  if (show_entityless_btn_) {
    QSignalBlocker b(show_entityless_btn_);
    show_entityless_btn_->setChecked(filter_opts_.show_entityless);
    if (entityless_in_window_ > 0) {
      show_entityless_btn_->setText(
          QStringLiteral("Entity-less (%1)").arg(entityless_in_window_));
    } else {
      show_entityless_btn_->setText(QStringLiteral("Entity-less"));
    }
  }

  if (clear_filters_btn_) {
    const bool any_non_default =
        has_active_changes_filters(filter_opts_) || filter_opts_.show_entityless;
    clear_filters_btn_->setVisible(any_non_default);
  }
}

void AtlasChangesPanel::refresh_author_combo() {
  if (!author_combo_) return;
  QSignalBlocker b(author_combo_);

  const std::string cutoff = active_date_cutoff_.toStdString();
  const auto windowed = is_iso_date_string(cutoff)
                            ? filter_changes_since_date(last_feed_.changes, cutoff)
                            : last_feed_.changes;
  std::vector<std::string> authors = collect_distinct_authors(windowed);

  const QString active_author = QString::fromStdString(filter_opts_.author).trimmed();
  bool found_active = active_author.isEmpty();
  for (const auto& a : authors) {
    if (QString::fromStdString(a).compare(active_author, Qt::CaseInsensitive) == 0) {
      found_active = true;
      break;
    }
  }

  author_combo_->clear();
  author_combo_->addItem(QStringLiteral("All authors"), QString());
  int select_idx = 0;
  for (const auto& a : authors) {
    const QString qa = QString::fromStdString(a);
    author_combo_->addItem(qa, qa);
    if (!active_author.isEmpty() && qa.compare(active_author, Qt::CaseInsensitive) == 0) {
      select_idx = author_combo_->count() - 1;
    }
  }
  if (!found_active && !active_author.isEmpty()) {
    author_combo_->addItem(QStringLiteral("%1 (0 in window)").arg(active_author), active_author);
    select_idx = author_combo_->count() - 1;
  }
  author_combo_->setCurrentIndex(select_idx);
}

void AtlasChangesPanel::refresh_entity_chip_row() {
  if (!active_entity_chip_ || !selection_entity_chip_ || !entity_hint_label_) return;

  const bool has_active_entity = !filter_opts_.entity_id.empty();
  const QString active_id = QString::fromStdString(filter_opts_.entity_id);
  const QString active_kind = QString::fromStdString(filter_opts_.entity_kind);
  const QString active_name = display_label_for_entity_filter();

  if (has_active_entity) {
    active_entity_chip_->setText(
        QStringLiteral("Entity: %1 ×").arg(elide_chip_text(active_name, 18)));
    active_entity_chip_->setToolTip(
        QStringLiteral("Filtering commits touching %1 (%2). Click to clear.")
            .arg(active_name, active_kind.isEmpty() ? QStringLiteral("entity") : active_kind));
    atlas::set_style(active_entity_chip_, entity_chip_style(filter_opts_.entity_kind));
    active_entity_chip_->setVisible(true);
  } else {
    active_entity_chip_->setVisible(false);
  }

  const bool has_selection = !current_selection_id_.isEmpty();
  const bool selection_differs =
      has_selection &&
      (!has_active_entity ||
       current_selection_id_.compare(active_id, Qt::CaseInsensitive) != 0);

  if (selection_differs) {
    const QString sel_name =
        current_selection_label_.isEmpty() ? current_selection_id_ : current_selection_label_;
    selection_entity_chip_->setText(
        QStringLiteral("Filter: %1").arg(elide_chip_text(sel_name, has_active_entity ? 14 : 22)));
    selection_entity_chip_->setToolTip(
        QStringLiteral("Filter Changes & map highlights to commits touching %1 (%2)")
            .arg(sel_name, current_selection_kind_));
    atlas::set_style(selection_entity_chip_,
        entity_chip_style(current_selection_kind_.toStdString()));
    selection_entity_chip_->setVisible(true);
  } else {
    selection_entity_chip_->setVisible(false);
  }

  entity_hint_label_->setVisible(!has_active_entity && !selection_differs);
  if (clear_filters_btn_) {
    const bool any_non_default =
        has_active_changes_filters(filter_opts_) || filter_opts_.show_entityless;
    clear_filters_btn_->setVisible(any_non_default);
  }
}

void AtlasChangesPanel::simulate_error(int http_status, const QString& message) {
  ++fetch_generation_;
  const std::string msg =
      format_changes_fetch_error(http_status, message.toStdString(), "", since_input().toStdString());
  status_strip_->set_error(QString::fromStdString(msg));
  summary_label_->setText(QStringLiteral("Could not load lore changes."));
}

QString AtlasChangesPanel::feed_summary() const {
  return summary_label_ ? summary_label_->text() : QString();
}

void AtlasChangesPanel::clear_cards() {
  if (!cards_layout_) return;
  while (cards_layout_->count() > 0) {
    QLayoutItem* item = cards_layout_->takeAt(0);
    if (QWidget* w = item->widget()) {
      w->hide();
      w->setParent(nullptr);
      w->deleteLater();
    }
    delete item;
  }
}

void AtlasChangesPanel::copy_sha_to_clipboard(const QString& full_sha) {
  if (full_sha.isEmpty()) return;
  last_copied_sha_ = full_sha;
  if (auto* cb = QApplication::clipboard()) {
    cb->setText(full_sha);
  }
  emit commit_hash_copied(full_sha);
}

QString AtlasChangesPanel::display_label_for_entity(const LoreChangedEntityRef& ref) const {
  const QString qkind = QString::fromStdString(ref.kind);
  const QString qid = QString::fromStdString(ref.id);
  if (entity_resolver_) {
    const QString resolved = entity_resolver_(qkind, qid);
    if (!resolved.isEmpty()) return resolved;
  }
  return qid;
}

}  // namespace rp::dashboard::atlas_shell
