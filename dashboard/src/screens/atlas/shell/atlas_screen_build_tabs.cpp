#include "screens/atlas/common/atlas_style.hpp"
#include "screens/atlas/shell/atlas_screen_detail.hpp"

namespace rp::dashboard::atlas_shell {

void AtlasWidget::build_directory_and_gaps_tabs() {
  // ---- Drawer Tab 1: Full-height Atlas Directory ----
  directory_list_ = new QListWidget(drawer_stack_);
  directory_list_->setWordWrap(true);
  directory_list_->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
  directory_list_->setTextElideMode(Qt::ElideNone);
  atlas::set_style(directory_list_,
      "QListWidget { background: @surface_alt; border: 1px solid @border; border-radius: @radius_md; "
      "padding: @space_xs; }"
      "QListWidget::item { padding: @space_sm @space_md; border-radius: @radius_sm; }"
      "QListWidget::item:hover { background: @surface_hover; }");
  connect(directory_list_, &QListWidget::itemClicked, this, [this](QListWidgetItem* item) {
    if (!item) return;
    const QString kind = item->data(Qt::UserRole).toString();
    const QString id = item->data(Qt::UserRole + 1).toString();
    set_drawer_tab(DrawerTab::Inspector);
    if (kind == "pin" || kind == "retired_pin") {
      select_pin(id, true);
    } else if (kind == "who" || kind == "retired_who") {
      select_character(id, true);
    } else if (kind == "faction" || kind == "retired_faction") {
      select_faction(id);
    }
  });
  drawer_stack_->addWidget(directory_list_);

  // ---- Drawer Tab 2: Open Gaps (existing lint gaps + #302 Open questions sub-list) ----
  gaps_splitter_ = new QSplitter(Qt::Vertical, drawer_stack_);
  gaps_splitter_->setHandleWidth(5);

  auto* lint_gaps_pane = new QWidget(gaps_splitter_);
  auto* lint_gaps_lay = new QVBoxLayout(lint_gaps_pane);
  ui::theme_gaps(lint_gaps_pane, lint_gaps_lay, "space_xs", {"0"});
  auto* lint_gaps_hdr_row = new QHBoxLayout();
  lint_gaps_hdr_row->setContentsMargins(0, 0, 0, 0);
  lint_gaps_hdr_row->setSpacing(6);
  lint_gaps_header_label_ = new QLabel(QStringLiteral("Index & Lint Gaps (0)"), lint_gaps_pane);
  atlas::set_style(lint_gaps_header_label_,
      "QLabel { background: @surface_alt; color: @accent; border: 1px solid @border; "
      "border-radius: @radius_sm; padding: @space_xs @space_md; font-weight: bold; font-size: @fs_caption; }");
  lint_gaps_hdr_row->addWidget(lint_gaps_header_label_, 1);

  gaps_sort_missing_btn_ = new QPushButton(QStringLiteral("Most missing"), lint_gaps_pane);
  gaps_sort_missing_btn_->setObjectName(QStringLiteral("atlasGapsSortMissingBtn"));
  gaps_sort_missing_btn_->setCheckable(true);
  gaps_sort_missing_btn_->setCursor(Qt::PointingHandCursor);
  gaps_sort_missing_btn_->setToolTip(
      QStringLiteral("Sort entities by how many checklist items they miss (#318)"));
  atlas::set_style(gaps_sort_missing_btn_,
      "QPushButton { background: @button_bg; color: @text_secondary; border: 1px solid @button_border; "
      "border-radius: @radius_sm; padding: @space_xs @space_md; font-size: @fs_caption; font-weight: bold; }"
      "QPushButton:hover { border-color: @accent; color: @text; }"
      "QPushButton:checked { background: @selection_bg; color: @selection_text; border-color: @accent; }");
  connect(gaps_sort_missing_btn_, &QPushButton::toggled, this,
          [this](bool checked) { set_gaps_sort_by_missing(checked); });
  lint_gaps_hdr_row->addWidget(gaps_sort_missing_btn_);
  lint_gaps_lay->addLayout(lint_gaps_hdr_row);

  gaps_list_ = new QListWidget(lint_gaps_pane);
  gaps_list_->setWordWrap(true);
  gaps_list_->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
  gaps_list_->setTextElideMode(Qt::ElideNone);
  atlas::set_style(gaps_list_,
      "QListWidget { background: @surface_alt; border: 1px solid @border; border-radius: @radius_md; "
      "padding: @space_xs; }"
      "QListWidget::item { padding: @space_sm @space_md; border-radius: @radius_sm; color: @accent; }"
      "QListWidget::item:hover { background: @surface_hover; }");
  connect(gaps_list_, &QListWidget::itemClicked, this, [this](QListWidgetItem* item) {
    if (!item) return;
    const QString kind = item->data(Qt::UserRole).toString();
    const QString id = item->data(Qt::UserRole + 1).toString();
    set_drawer_tab(DrawerTab::Inspector);
    if (kind == "pin") {
      select_pin(id, true);
    } else if (kind == "who") {
      select_character(id, true);
    } else if (kind == "faction") {
      select_faction(id);
    } else if (kind == "building") {
      const QString rid = item->data(Qt::UserRole + 2).toString();
      select_building(rid, id, true);
    }
  });
  lint_gaps_lay->addWidget(gaps_list_, 1);
  gaps_splitter_->addWidget(lint_gaps_pane);

  open_questions_panel_ = new AtlasOpenQuestionsPanel(gaps_splitter_);
  connect(open_questions_panel_, &AtlasOpenQuestionsPanel::retry_requested, this,
          [this]() { refresh_open_questions(); });
  connect(open_questions_panel_, &AtlasOpenQuestionsPanel::question_row_clicked, this,
          [this](const QString& group_id, const QString& group_label, const QString& anchor) {
            focus_entity_from_open_question(group_id, group_label, anchor);
          });
  connect(open_questions_panel_, &AtlasOpenQuestionsPanel::open_source_requested, this,
          [this](const QString& file_rel, const QString& anchor, const QString& quote, int line) {
            open_question_source(file_rel, anchor, quote, line, true);
          });
  gaps_splitter_->addWidget(open_questions_panel_);

  docs_health_panel_ = new AtlasDocsHealthPanel(gaps_splitter_);
  connect(docs_health_panel_, &AtlasDocsHealthPanel::retry_requested, this,
          [this]() { refresh_docs_health(); });
  connect(docs_health_panel_, &AtlasDocsHealthPanel::open_source_requested, this,
          [this](const QString& file_rel, int line) {
            open_source_location(file_rel, QString(), line, true);
          });
  gaps_splitter_->addWidget(docs_health_panel_);

  retired_names_panel_ = new AtlasRetiredNamesPanel(gaps_splitter_);
  connect(retired_names_panel_, &AtlasRetiredNamesPanel::retry_requested, this,
          [this]() { refresh_concordance(); });
  connect(retired_names_panel_, &AtlasRetiredNamesPanel::open_source_requested, this,
          [this](const QString& file_rel, const QString& anchor, int line) {
            open_source_location(file_rel, anchor, line, true);
          });
  connect(retired_names_panel_, &AtlasRetiredNamesPanel::entity_jump_requested, this,
          [this](const QString& entity_kind, const QString& entity_id) {
            set_drawer_collapsed(false);
            set_drawer_tab(DrawerTab::Inspector);
            if (entity_kind == QStringLiteral("character")) {
              select_character(entity_id, true);
            } else if (entity_kind == QStringLiteral("region")) {
              select_pin(entity_id, true);
            } else if (entity_kind == QStringLiteral("faction")) {
              select_faction(entity_id);
            }
          });
  gaps_splitter_->addWidget(retired_names_panel_);
  gaps_splitter_->setStretchFactor(0, 2);
  gaps_splitter_->setStretchFactor(1, 3);
  gaps_splitter_->setStretchFactor(2, 3);
  gaps_splitter_->setStretchFactor(3, 3);
  gaps_splitter_->setSizes({120, 220, 200, 210});
  drawer_stack_->addWidget(gaps_splitter_);
}

void AtlasWidget::build_feed_tabs() {
  // ---- Drawer Tab 3: Recent Lore Changes (#296) ----
  changes_panel_ = new AtlasChangesPanel(drawer_stack_);
  changes_panel_->set_entity_display_resolver([this](const QString& kind, const QString& id) {
    const std::string sid = id.toStdString();
    if (kind == "character") {
      if (const auto* ch = find_character(index_, sid)) return QString::fromStdString(ch->name);
    } else if (kind == "region") {
      if (const auto* r = find_region(index_, sid)) return QString::fromStdString(r->title);
    } else if (kind == "building") {
      const auto fb = find_building(index_, sid);
      if (fb.building) return QString::fromStdString(fb.building->title);
    } else if (kind == "faction") {
      if (const auto* f = find_faction(index_, sid)) return QString::fromStdString(f->name);
    }
    return id;
  });
  connect(changes_panel_, &AtlasChangesPanel::entity_selected, this,
          [this](const QString& kind, const QString& id) {
            set_drawer_collapsed(false);
            if (kind == "character") {
              select_character(id, true);
            } else if (kind == "region") {
              select_pin(id, true);
            } else if (kind == "building") {
              const auto fb = find_building(index_, id.toStdString());
              if (fb.region && fb.building) {
                select_building(QString::fromStdString(fb.region->id),
                                QString::fromStdString(fb.building->id), true);
              }
            } else if (kind == "faction") {
              select_faction(id);
            }
          });
  connect(changes_panel_, &AtlasChangesPanel::commit_hash_copied, this,
          [this](const QString& full_sha) {
            last_copied_commit_sha_ = full_sha;
            emit commit_hash_copied(full_sha);
            if (status_cb_) status_cb_("Copied commit SHA: " + full_sha.toStdString());
          });
  connect(changes_panel_, &AtlasChangesPanel::feed_changed, this,
          [this]() { sync_map_change_highlights(); });
  connect(changes_panel_, &AtlasChangesPanel::commit_selected, this,
          [this](const QString& full_sha) {
            if (!full_sha.isEmpty() && map_widget_ && !map_widget_->changed_since_enabled()) {
              map_widget_->set_changed_since_enabled(true);
            }
            sync_map_change_highlights();
          });
  connect(changes_panel_, &AtlasChangesPanel::commit_diff_requested, this,
          [this](const QString& full_sha, const QString& date_iso, const QString& author,
                 const QString& subject) {
            open_commit_diff_preview(full_sha, date_iso, author, subject, true);
          });
  drawer_stack_->addWidget(changes_panel_);

  // ---- Drawer Tab 4: Canon Decision Ledger (#319) ----
  decisions_panel_ = new AtlasDecisionsPanel(drawer_stack_);
  decisions_panel_->set_entity_display_resolver([this](const QString& id) {
    const std::string sid = id.toStdString();
    if (const auto* ch = find_character(index_, sid)) return QString::fromStdString(ch->name);
    if (const auto* r = find_region(index_, sid)) return QString::fromStdString(r->title);
    const auto fb = find_building(index_, sid);
    if (fb.building) return QString::fromStdString(fb.building->title);
    if (const auto* f = find_faction(index_, sid)) return QString::fromStdString(f->name);
    return id;
  });
  connect(decisions_panel_, &AtlasDecisionsPanel::entity_selected, this,
          [this](const QString& id) {
            set_drawer_collapsed(false);
            if (select_character(id, true)) return;
            if (select_pin(id, true)) return;
            const auto fb = find_building(index_, id.toStdString());
            if (fb.region && fb.building) {
              select_building(QString::fromStdString(fb.region->id),
                              QString::fromStdString(fb.building->id), true);
              return;
            }
            select_faction(id);
          });
  connect(decisions_panel_, &AtlasDecisionsPanel::open_source_requested, this,
          [this](const QString& file_rel, const QString& anchor, int line) {
            open_source_location(file_rel, anchor, line, true);
          });
  drawer_stack_->addWidget(decisions_panel_);

  // ---- Drawer Tab 5: Backstory timeline ----
  timeline_panel_ = new AtlasTimelinePanel(drawer_stack_);
  connect(timeline_panel_, &AtlasTimelinePanel::entity_selected, decisions_panel_,
          &AtlasDecisionsPanel::entity_selected);  // one handler for "show who it names"
  connect(timeline_panel_, &AtlasTimelinePanel::open_source_requested, this,
          [this](const QString& file_rel, const QString& anchor, int line) {
            open_source_location(file_rel, anchor, line, true);
          });
  drawer_stack_->addWidget(timeline_panel_);
}

}  // namespace rp::dashboard::atlas_shell
