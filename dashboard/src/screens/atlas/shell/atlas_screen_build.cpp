#include "screens/atlas/shell/atlas_screen_detail.hpp"

namespace rp::dashboard::atlas_shell {

void AtlasWidget::build_ui() {
  auto* root = new QVBoxLayout(this);
  root->setContentsMargins(8, 6, 8, 8);
  root->setSpacing(6);

  // Shared ScreenStatusStrip (#252): Loading / Empty / Error / Recover.
  status_strip_ = new rp::dashboard::common::ScreenStatusStrip(this);
  connect(status_strip_, &rp::dashboard::common::ScreenStatusStrip::retry_clicked, this,
          [this]() { reload(); });
  root->addWidget(status_strip_);

  // Slim 44 px 3-zone header bar (U0 Mockup 01).
  auto* header_bar = new QFrame(this);
  header_bar->setFixedHeight(44);
  header_bar->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
  header_bar->setStyleSheet(
      "QFrame { background: #1c130f; border: 1px solid #463022; border-radius: 8px; }");
  auto* bar = new QHBoxLayout(header_bar);
  bar->setContentsMargins(8, 4, 8, 4);
  bar->setSpacing(4);

  auto configure_header_button = [](QAbstractButton* btn) {
    btn->setCursor(Qt::PointingHandCursor);
    btn->setSizePolicy(QSizePolicy::Fixed, QSizePolicy::Fixed);
  };

  // Zone 1 (Left): View segmented pills + 3D Graph Pop-Out trigger.
  map_view_btn_ = new QPushButton(QStringLiteral("Map"), header_bar);
  map_view_btn_->setCheckable(true);
  map_view_btn_->setChecked(true);
  configure_header_button(map_view_btn_);
  map_view_btn_->setToolTip(QStringLiteral("World Map view (M)"));
  map_view_btn_->setStyleSheet(
      pill_button_style("#261a14", "#f0e2d0", "#4e3729", "#e5b254", "#110b09", "#e5b254"));
  connect(map_view_btn_, &QPushButton::clicked, this,
          [this]() { set_view_mode(AtlasViewMode::Map); });
  bar->addWidget(map_view_btn_);

  graph_view_btn_ = new QPushButton(QStringLiteral("2D Graph"), header_bar);
  graph_view_btn_->setCheckable(true);
  configure_header_button(graph_view_btn_);
  graph_view_btn_->setToolTip(QStringLiteral("§7 Relationship Graph 2D view (M)"));
  graph_view_btn_->setStyleSheet(
      pill_button_style("#261a14", "#f0e2d0", "#4e3729", "#e5b254", "#110b09", "#e5b254"));
  connect(graph_view_btn_, &QPushButton::clicked, this,
          [this]() { set_view_mode(AtlasViewMode::Graph); });
  bar->addWidget(graph_view_btn_);

  graph_3d_btn_ = new QPushButton(QStringLiteral("3D Graph ↗"), header_bar);
  configure_header_button(graph_3d_btn_);
  graph_3d_btn_->setToolTip(QStringLiteral(
      "Open §7 Relationship Graph in an independent Qt Quick 3D pop-out window (Shift+M)"));
  graph_3d_btn_->setStyleSheet(
      pill_button_style("#261a14", "#e5b254", "#76563e", "#16342a", "#5ed4a4", "#5ed4a4"));
  connect(graph_3d_btn_, &QPushButton::clicked, this, [this]() {
    emit open_3d_graph_requested();
    open_3d_graph_window();
  });
#ifndef RP_ATLAS_HAS_GRAPH_3D
  graph_3d_btn_->setEnabled(false);
  graph_3d_btn_->setToolTip(
      QStringLiteral("Qt Quick 3D module not present in this build (2D Graph remains active)"));
#endif
  bar->addWidget(graph_3d_btn_);

  // Zone 2 (Center): Unified search & filter input.
  search_edit_ = new QLineEdit(header_bar);
  search_edit_->setPlaceholderText(QStringLiteral("Search pins, cast, factions, edges… (/)"));
  search_edit_->setToolTip(QStringLiteral(
      "Filter pins, cast, factions, edges, and open gaps (/ to focus, Esc to clear, Ctrl+K for commands)"));
  search_edit_->setClearButtonEnabled(true);
  search_edit_->setMinimumWidth(140);
  search_edit_->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
  search_edit_->installEventFilter(this);
  search_edit_->setStyleSheet(
      "QLineEdit { background: #120c09; color: #f2e6d6; border: 1px solid #4e3729; "
      "border-radius: 12px; padding: 4px 10px; }"
      "QLineEdit:focus { border-color: #e5b254; }");
  connect(search_edit_, &QLineEdit::textChanged, this, [this](const QString& q) {
    if (!restoring_filters_) {
      rp::dashboard::common::LayoutStore::save_filter_string(kScreenId, "search", q);
    }
    if (map_widget_) map_widget_->set_search_query(q);
    sync_graph_filters();
    refresh_directory();
    refresh_open_gaps();
    if (open_questions_panel_) open_questions_panel_->set_search_query(q);
    if (docs_health_panel_) docs_health_panel_->set_search_query(q);
    if (decisions_panel_) decisions_panel_->set_search_query(q);
    if (timeline_panel_) timeline_panel_->set_search_query(q);
    if (retired_names_panel_) retired_names_panel_->set_search_query(q);
  });
  bar->addWidget(search_edit_, 1);

  // Zone 3 (Right): Semantic toggle pills + compact Tools dropdown.
  undecided_btn_ = new QPushButton(QStringLiteral("Undecided"), header_bar);
  undecided_btn_->setCheckable(true);
  configure_header_button(undecided_btn_);
  undecided_btn_->setToolTip(QStringLiteral(
      "Show only pins & characters with inferred/open placement, drafted coords, or untyped links (U)"));
  undecided_btn_->setStyleSheet(
      pill_button_style("#261a14", "#b6a18d", "#4e3729", "#3c2312", "#ee9442", "#ee9442"));
  connect(undecided_btn_, &QPushButton::toggled, this, [this](bool on) { set_undecided_only(on); });
  bar->addWidget(undecided_btn_);

  mechanics_btn_ = new QPushButton(QStringLiteral("GDD: OFF"), header_bar);
  mechanics_btn_->setCheckable(true);
  mechanics_btn_->setChecked(false);  // Roadmap Rule 4: ALWAYS default OFF.
  configure_header_button(mechanics_btn_);
  mechanics_btn_->setToolTip(QStringLiteral(
      "Reveal GDD mechanics notes ([H], stage numbers, raw UVs, plate SHA-256) (G). Off by default."));
  mechanics_btn_->setStyleSheet(
      pill_button_style("#261a14", "#847060", "#4e3729", "#3c2312", "#ee9442", "#ee9442"));
  connect(mechanics_btn_, &QPushButton::toggled, this,
          [this](bool on) { set_show_mechanics(on); });
  bar->addWidget(mechanics_btn_);

  safe_share_btn_ = new QPushButton(QStringLiteral("Safe Share: Off"), header_bar);
  safe_share_btn_->setCheckable(true);
  safe_share_btn_->setChecked(false);
  configure_header_button(safe_share_btn_);
  safe_share_btn_->setToolTip(QStringLiteral(
      "Server-enforced Safe-for-Sharing mask: masks any portrait not provably T0 (Rule 7)"));
  safe_share_btn_->setStyleSheet(
      pill_button_style("#261a14", "#b6a18d", "#4e3729", "#3c2312", "#ee9442", "#ee9442"));
  connect(safe_share_btn_, &QPushButton::toggled, this, [this](bool on) { set_safe_share(on); });
  bar->addWidget(safe_share_btn_);

  motion_btn_ = new QPushButton(QStringLiteral("Motion: ON"), header_bar);
  motion_btn_->setCheckable(true);
  motion_btn_->setChecked(true);
  configure_header_button(motion_btn_);
  motion_btn_->setToolTip(QStringLiteral(
      "Toggle smooth Atlas UI transitions (120–320 ms OutCubic). Turn OFF for instant 0 ms snaps."));
  motion_btn_->setStyleSheet(
      pill_button_style("#261a14", "#847060", "#4e3729", "#16342a", "#5ed4a4", "#5ed4a4"));
  connect(motion_btn_, &QPushButton::toggled, this,
          [this](bool on) { set_animations_enabled(on); });
  bar->addWidget(motion_btn_);

  // Visible badge while Pin Nudge Workbench is active or has unsaved moves.
  nudge_status_btn_ = new QPushButton(QStringLiteral("Nudge (N)"), header_bar);
  nudge_status_btn_->setCheckable(true);
  configure_header_button(nudge_status_btn_);
  nudge_status_btn_->setToolTip(QStringLiteral("Toggle Pin Nudge Workbench (N)"));
  nudge_status_btn_->setStyleSheet(
      pill_button_style("#3a2b12", "#f6d37b", "#e5b254", "#e5b254", "#110b09", "#e5b254"));
  connect(nudge_status_btn_, &QPushButton::toggled, this, [this](bool on) { set_nudge_mode(on); });
  nudge_status_btn_->hide();
  bar->addWidget(nudge_status_btn_);

  // Saved Views dropdown (#295): quick list + Save Current + Manage Saved Views.
  views_btn_ = new QToolButton(header_bar);
  views_btn_->setText(QStringLiteral("Views ▾"));
  views_btn_->setPopupMode(QToolButton::InstantPopup);
  configure_header_button(views_btn_);
  views_btn_->setToolTip(QStringLiteral(
      "Saved Atlas views (zoom, pan, layers, selection, Safe Share) & #/atlas?view=<name> links"));
  views_btn_->setStyleSheet(
      "QToolButton { background: #32231b; color: #f2e6d6; border: 1px solid #76563e; "
      "border-radius: 12px; padding: 4px 9px; font-weight: bold; font-size: 12px; }"
      "QToolButton:hover { border-color: #e5b254; color: #f6d37b; }"
      "QToolButton::menu-indicator { image: none; }");
  views_menu_ = new QMenu(views_btn_);
  connect(views_menu_, &QMenu::aboutToShow, this, [this]() {
    load_saved_views_from_store();
    rebuild_saved_views_menu();
  });
  views_btn_->setMenu(views_menu_);
  bar->addWidget(views_btn_);

  // Compact Tools menu (Street View, Causeway (3), Pin Nudge (N), Drawer toggle (\), Reload (F5)).
  tools_btn_ = new QToolButton(header_bar);
  tools_btn_->setText(QStringLiteral("Tools ▾"));
  tools_btn_->setPopupMode(QToolButton::InstantPopup);
  configure_header_button(tools_btn_);
  tools_btn_->setToolTip(QStringLiteral(
      "Atlas tools: Street View, Causeway sites, Pin Nudge (N), Inspector drawer (\\), Export, Reload (F5)"));
  tools_btn_->setStyleSheet(
      "QToolButton { background: #32231b; color: #f2e6d6; border: 1px solid #76563e; "
      "border-radius: 12px; padding: 4px 10px; font-weight: bold; font-size: 12px; }"
      "QToolButton:hover { border-color: #e5b254; }"
      "QToolButton::menu-indicator { image: none; }");
  tools_menu_ = new QMenu(tools_btn_);
  tools_street_view_act_ =
      tools_menu_->addAction(QStringLiteral("Enter Street View (Selected Region)"));
  tools_street_view_act_->setEnabled(false);
  connect(tools_street_view_act_, &QAction::triggered, this,
          [this]() { enter_street_view_for_selection(); });
  tools_causeway_act_ = tools_menu_->addAction(QStringLiteral("Causeway Island (3) Site List"));
  connect(tools_causeway_act_, &QAction::triggered, this, [this]() {
    set_drawer_collapsed(false);
    set_drawer_tab(DrawerTab::Inspector);
    open_causeway_cluster_list();
  });
  tools_nudge_act_ = tools_menu_->addAction(QStringLiteral("Pin Nudge Workbench (N)"));
  tools_nudge_act_->setCheckable(true);
  connect(tools_nudge_act_, &QAction::toggled, this, [this](bool on) { set_nudge_mode(on); });
  tools_drawer_act_ = tools_menu_->addAction(QStringLiteral("Toggle Inspector Drawer (\\)"));
  connect(tools_drawer_act_, &QAction::triggered, this,
          [this]() { set_drawer_collapsed(!drawer_collapsed_); });
  tools_export_act_ = tools_menu_->addAction(QStringLiteral("Export view…"));
  connect(tools_export_act_, &QAction::triggered, this,
          [this]() { open_poster_export_dialog(); });
  tools_export_cast_act_ = tools_menu_->addAction(QStringLiteral("Export cast sheets…"));
  connect(tools_export_cast_act_, &QAction::triggered, this,
          [this]() { open_cast_export_dialog(); });
  tools_menu_->addSeparator();
  tools_reload_act_ = tools_menu_->addAction(QStringLiteral("Reload Lore Index (F5)"));
  connect(tools_reload_act_, &QAction::triggered, this, [this]() { reload(); });
  tools_btn_->setMenu(tools_menu_);
  bar->addWidget(tools_btn_);

  reopen_drawer_btn_ = new QPushButton(QStringLiteral("⇤ Inspector"), header_bar);
  configure_header_button(reopen_drawer_btn_);
  reopen_drawer_btn_->setToolTip(QStringLiteral("Expand Inspector drawer (\\)"));
  reopen_drawer_btn_->setStyleSheet(
      pill_button_style("#3a2b12", "#f6d37b", "#e5b254", "#e5b254", "#110b09", "#e5b254"));
  connect(reopen_drawer_btn_, &QPushButton::clicked, this, [this]() { set_drawer_collapsed(false); });
  reopen_drawer_btn_->hide();
  bar->addWidget(reopen_drawer_btn_);

  root->addWidget(header_bar);

  // Dismissible non-blocking notice bar for Saved Views (#295) when a view's pin/building
  // no longer exists in the live lore index or a deep-linked view name is missing.
  saved_view_notice_bar_ = new QFrame(this);
  saved_view_notice_bar_->setObjectName(QStringLiteral("atlasSavedViewNotice"));
  saved_view_notice_bar_->setStyleSheet(
      "#atlasSavedViewNotice { background: #332215; border: 1px solid #e5b254; "
      "border-radius: 6px; }"
      "QLabel { background: transparent; color: #f6d37b; font-size: 12px; }"
      "QPushButton { background: transparent; color: #f6d37b; border: 1px solid #76563e; "
      "border-radius: 4px; padding: 1px 7px; font-weight: bold; }"
      "QPushButton:hover { border-color: #e5b254; }");
  auto* notice_row = new QHBoxLayout(saved_view_notice_bar_);
  notice_row->setContentsMargins(10, 4, 8, 4);
  notice_row->setSpacing(8);
  saved_view_notice_label_ = new QLabel(saved_view_notice_bar_);
  saved_view_notice_label_->setWordWrap(true);
  auto* dismiss_notice_btn = new QPushButton(QStringLiteral("×"), saved_view_notice_bar_);
  dismiss_notice_btn->setToolTip(QStringLiteral("Dismiss notice"));
  dismiss_notice_btn->setCursor(Qt::PointingHandCursor);
  connect(dismiss_notice_btn, &QPushButton::clicked, this,
          [this]() { dismiss_saved_view_notice(); });
  notice_row->addWidget(saved_view_notice_label_, 1);
  notice_row->addWidget(dismiss_notice_btn);
  saved_view_notice_bar_->hide();
  root->addWidget(saved_view_notice_bar_);

  // Main splitter: left edge-to-edge Map/Graph canvas + right collapsible tabbed drawer.
  main_splitter_ = new QSplitter(Qt::Horizontal, this);
  main_splitter_->setHandleWidth(4);

  view_stack_ = new QStackedWidget(main_splitter_);
  map_widget_ = new rp::dashboard::atlas::AtlasMapWidget(view_stack_);
  connect(map_widget_, &rp::dashboard::atlas::AtlasMapWidget::pin_clicked, this,
          [this](const QString& pin_id) { select_pin(pin_id, false); });
  // U8 (#280) + #296: a building on the deep-zoom layer selects it in the inspector
  // (showing its "Last changed" provenance) and opens the 3D viewer framed on it.
  connect(map_widget_, &rp::dashboard::atlas::AtlasMapWidget::building_clicked, this,
          [this](const QString& region_id, const QString& building_id) {
            select_building(region_id, building_id, false);
            emit open_building_viewer_requested(region_id);
            open_building_viewer(region_id, building_id);
          });
  connect(map_widget_, &rp::dashboard::atlas::AtlasMapWidget::cluster_clicked, this,
          [this](const QString&, const QStringList& members) {
            set_drawer_collapsed(false);
            set_drawer_tab(DrawerTab::Inspector);
            open_causeway_cluster_list(members);
          });
  connect(map_widget_, &rp::dashboard::atlas::AtlasMapWidget::plate_validation_changed, this,
          [this](bool ok, const QString& msg) {
            if (!ok && status_cb_) status_cb_(msg.toStdString());
          });
  connect(map_widget_, &rp::dashboard::atlas::AtlasMapWidget::changed_since_toggled, this,
          [this](bool enabled) {
            if (!restoring_filters_) {
              rp::dashboard::common::LayoutStore::save_filter_bool(
                  kScreenId, "changed_since_highlight", enabled);
            }
            if (enabled && changes_panel_ && changes_panel_->raw_feed_json().empty()) {
              changes_panel_->ensure_loaded();
            }
            sync_map_change_highlights();
          });
  view_stack_->addWidget(map_widget_);

  // Lane B (#263): smooth multi-scale plate pyramid off the UI thread after hash guard.
  pyramid_ = new rp::dashboard::atlas_tiles::AtlasPlatePyramid(this);
  pyramid_->attach(map_widget_);

  graph_widget_ = new rp::dashboard::atlas_graph::AtlasGraphWidget(view_stack_);
  connect(graph_widget_, &rp::dashboard::atlas_graph::AtlasGraphWidget::entity_clicked, this,
          [this](const QString& id) { on_graph_entity_clicked(id); });
  view_stack_->addWidget(graph_widget_);

#ifdef RP_ATLAS_HAS_SCENE_VIEW
  scene_viewport_ = new rp::dashboard::atlas_scene::AtlasSceneViewport(view_stack_);
  view_stack_->addWidget(scene_viewport_);
  connect(map_widget_, &rp::dashboard::atlas::AtlasMapWidget::enter_scene_requested, this,
          [this](const QString& region_id, double u, double v, double zoom) {
            enter_placeholder_scene(region_id, u, v, zoom);
          });
  connect(scene_viewport_, &rp::dashboard::atlas_scene::AtlasSceneViewport::exit_to_map_requested,
          this, [this](double target_zoom) { exit_placeholder_scene(target_zoom); });
  connect(scene_viewport_, &rp::dashboard::atlas_scene::AtlasSceneViewport::deep_link_copied, this,
          [this](const QString& uri) {
            if (status_cb_) status_cb_(("Copied scene deep-link: " + uri).toStdString());
          });
#endif

  // Right Collapsible Tabbed Drawer (Inspector | Directory | Open Gaps).
  drawer_container_ = new QWidget(main_splitter_);
  drawer_container_->setMinimumWidth(0);
  auto* drawer_root = new QVBoxLayout(drawer_container_);
  drawer_root->setContentsMargins(6, 0, 0, 0);
  drawer_root->setSpacing(6);

  // Drawer tab bar + collapse toggle (Inspector | Directory | Gaps | Changes).
  auto* tab_bar = new QFrame(drawer_container_);
  tab_bar->setStyleSheet(
      "QFrame { background: #1c130f; border: 1px solid #463022; border-radius: 8px; }");
  auto* tab_lay = new QHBoxLayout(tab_bar);
  tab_lay->setContentsMargins(6, 5, 6, 5);
  tab_lay->setSpacing(3);

  auto compact_tab_style = [](const QString& bg, const QString& fg, const QString& border,
                              const QString& checked_bg, const QString& checked_fg,
                              const QString& checked_border) {
    return QStringLiteral(
               "QPushButton { background: %1; color: %2; border: 1px solid %3; "
               "border-radius: 10px; padding: 3px 6px; font-weight: bold; font-size: 11px; }"
               "QPushButton:hover { border-color: #e5b254; }"
               "QPushButton:checked { background: %4; color: %5; border: 1px solid %6; }")
        .arg(bg, fg, border, checked_bg, checked_fg, checked_border);
  };

  const QString tab_style =
      compact_tab_style("#261a14", "#b6a18d", "#4e3729", "#3a2b12", "#f6d37b", "#e5b254");
  tab_inspector_btn_ = new QPushButton(QStringLiteral("Inspector"), tab_bar);
  tab_inspector_btn_->setCheckable(true);
  tab_inspector_btn_->setCursor(Qt::PointingHandCursor);
  tab_inspector_btn_->setStyleSheet(tab_style);
  connect(tab_inspector_btn_, &QPushButton::clicked, this,
          [this]() { set_drawer_tab(DrawerTab::Inspector); });
  tab_lay->addWidget(tab_inspector_btn_);

  tab_directory_btn_ = new QPushButton(QStringLiteral("Directory (0)"), tab_bar);
  tab_directory_btn_->setCheckable(true);
  tab_directory_btn_->setCursor(Qt::PointingHandCursor);
  tab_directory_btn_->setStyleSheet(tab_style);
  connect(tab_directory_btn_, &QPushButton::clicked, this,
          [this]() { set_drawer_tab(DrawerTab::Directory); });
  tab_lay->addWidget(tab_directory_btn_);

  tab_gaps_btn_ = new QPushButton(QStringLiteral("Gaps (0)"), tab_bar);
  tab_gaps_btn_->setCheckable(true);
  tab_gaps_btn_->setCursor(Qt::PointingHandCursor);
  tab_gaps_btn_->setToolTip(
      QStringLiteral("Open Gaps — undecided pins, untyped links, and missing portraits"));
  tab_gaps_btn_->setStyleSheet(
      compact_tab_style("#261a14", "#ee9442", "#4e3729", "#3c2312", "#ee9442", "#ee9442"));
  connect(tab_gaps_btn_, &QPushButton::clicked, this,
          [this]() { set_drawer_tab(DrawerTab::OpenGaps); });
  tab_lay->addWidget(tab_gaps_btn_);

  tab_changes_btn_ = new QPushButton(QStringLiteral("Changes"), tab_bar);
  tab_changes_btn_->setCheckable(true);
  tab_changes_btn_->setCursor(Qt::PointingHandCursor);
  tab_changes_btn_->setToolTip(
      QStringLiteral("Recent lore changes since a chosen git revision or date (#296)"));
  tab_changes_btn_->setStyleSheet(
      compact_tab_style("#261a14", "#8ee2f7", "#4e3729", "#152d36", "#8ee2f7", "#5ac6e4"));
  connect(tab_changes_btn_, &QPushButton::clicked, this,
          [this]() { set_drawer_tab(DrawerTab::Changes); });
  tab_lay->addWidget(tab_changes_btn_);

  tab_decisions_btn_ = new QPushButton(QStringLiteral("Decisions"), tab_bar);
  tab_decisions_btn_->setCheckable(true);
  tab_decisions_btn_->setCursor(Qt::PointingHandCursor);
  tab_decisions_btn_->setToolTip(
      QStringLiteral("Canon decision ledger — dated overseer decisions & §1 rules (#319)"));
  tab_decisions_btn_->setStyleSheet(
      compact_tab_style("#261a14", "#d6c5ff", "#4e3729", "#281e3d", "#e4d8ff", "#9b82e0"));
  connect(tab_decisions_btn_, &QPushButton::clicked, this,
          [this]() { set_drawer_tab(DrawerTab::Decisions); });
  tab_lay->addWidget(tab_decisions_btn_);

  tab_timeline_btn_ = new QPushButton(QStringLiteral("Timeline"), tab_bar);
  tab_timeline_btn_->setObjectName("atlasTimelineTab");
  tab_timeline_btn_->setCheckable(true);
  tab_timeline_btn_->setCursor(Qt::PointingHandCursor);
  tab_timeline_btn_->setToolTip(QStringLiteral("Backstory events in the order the lore bible states"));
  tab_timeline_btn_->setStyleSheet(
      compact_tab_style("#261a14", "#f0d79a", "#4e3729", "#332a14", "#ffe9ad", "#c9a85a"));
  connect(tab_timeline_btn_, &QPushButton::clicked, this,
          [this]() { set_drawer_tab(DrawerTab::Timeline); });
  tab_lay->addWidget(tab_timeline_btn_);

  tab_lay->addStretch(1);

  collapse_drawer_btn_ = new QPushButton(QStringLiteral("⇥"), tab_bar);
  collapse_drawer_btn_->setFixedWidth(30);
  collapse_drawer_btn_->setCursor(Qt::PointingHandCursor);
  collapse_drawer_btn_->setToolTip(
      QStringLiteral("Collapse inspector drawer for full map focus (\\)"));
  collapse_drawer_btn_->setStyleSheet(
      "QPushButton { background: transparent; color: #b6a18d; border: 1px solid #4e3729; "
      "border-radius: 6px; padding: 2px; font-weight: bold; }"
      "QPushButton:hover { color: #f6d37b; border-color: #e5b254; }");
  connect(collapse_drawer_btn_, &QPushButton::clicked, this,
          [this]() { set_drawer_collapsed(true); });
  tab_lay->addWidget(collapse_drawer_btn_);
  drawer_root->addWidget(tab_bar);

  // Pin-nudge workbench (#263), docked above the drawer stack while Nudge mode is ON.
  workbench_ = new rp::dashboard::atlas_tiles::PinNudgeWorkbench(drawer_container_);
  workbench_->setStyleSheet(
      "QPushButton { background: #2b1e17; color: #f2e6d6; border: 1px solid #6b4e38; "
      "border-radius: 6px; padding: 5px 10px; font-weight: bold; }"
      "QPushButton:hover { background: #3b2a20; border-color: #e5b254; }"
      "QPushButton:disabled { background: #1d1511; color: #6e5f53; border-color: #36261d; }");
  workbench_->attach(map_widget_);
  connect(workbench_, &rp::dashboard::atlas_tiles::PinNudgeWorkbench::save_failed, this,
          [this](const QString& err) { QMessageBox::warning(this, "Save pin positions", err); });
  connect(workbench_, &rp::dashboard::atlas_tiles::PinNudgeWorkbench::pending_changed, this,
          [this](int unsaved) {
            const QString txt = unsaved > 0
                                    ? QStringLiteral("Nudge (N) · %1 unsaved").arg(unsaved)
                                    : QStringLiteral("Nudge (N)");
            if (nudge_status_btn_) {
              nudge_status_btn_->setText(txt);
              nudge_status_btn_->setVisible(nudge_mode() || unsaved > 0);
            }
            if (tools_nudge_act_) {
              tools_nudge_act_->setText(unsaved > 0
                                            ? QStringLiteral("Pin Nudge Workbench (N) · %1 unsaved")
                                                  .arg(unsaved)
                                            : QStringLiteral("Pin Nudge Workbench (N)"));
            }
          });
  connect(workbench_, &rp::dashboard::atlas_tiles::PinNudgeWorkbench::saved, this, [this](int n) {
    if (status_cb_) status_cb_("Saved " + std::to_string(n) + " pin position(s) to world_map.json");
    reload();
  });
  drawer_root->addWidget(workbench_);

  drawer_stack_ = new QStackedWidget(drawer_container_);

  // ---- Drawer Tab 0: Inspector ----
  inspector_scroll_ = new QScrollArea(drawer_stack_);
  inspector_scroll_->setWidgetResizable(true);
  inspector_scroll_->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
  inspector_body_ = new QWidget(inspector_scroll_);
  inspector_body_->setMinimumWidth(0);
  auto* right_lay = new QVBoxLayout(inspector_body_);
  right_lay->setContentsMargins(6, 4, 8, 10);
  right_lay->setSpacing(10);

  // Causeway Island (3) quick-switch card (shown on Causeway cluster click).
  causeway_group_ = new QGroupBox(QStringLiteral("Causeway Island (3) — Select a Site"),
                                  inspector_body_);
  auto* cw_outer = new QVBoxLayout(causeway_group_);
  cw_outer->setSpacing(6);
  auto* cw_hdr = new QHBoxLayout();
  auto* cw_note = new QLabel(QStringLiteral("Click a site to inspect its canon & focus on map:"),
                             causeway_group_);
  cw_note->setWordWrap(true);
  auto* cw_close = new QPushButton(QStringLiteral("Hide"), causeway_group_);
  cw_close->setFixedWidth(54);
  connect(cw_close, &QPushButton::clicked, this, [this]() { close_causeway_cluster_list(); });
  cw_hdr->addWidget(cw_note, 1);
  cw_hdr->addWidget(cw_close);
  cw_outer->addLayout(cw_hdr);
  causeway_list_layout_ = new QVBoxLayout();
  causeway_list_layout_->setSpacing(5);
  cw_outer->addLayout(causeway_list_layout_);
  causeway_group_->hide();
  right_lay->addWidget(causeway_group_);

  // §7 Graph "How are they connected?" shortest-path finder card (#313).
  // Shown in 2D Graph view (or whenever a path query is active).
  connection_panel_ = new AtlasConnectionPanel(inspector_body_);
  connection_panel_->hide();
  connect(connection_panel_, &AtlasConnectionPanel::path_changed, this,
          [this](const rp::dashboard::atlas_graph::PathFindResult& res) {
            if (graph_widget_) {
              if (res.active()) {
                graph_widget_->set_highlighted_paths(res);
              } else {
                graph_widget_->clear_highlighted_paths();
              }
            }
            sync_connection_panel_visibility();
            if (res.active() && status_cb_) status_cb_(res.summary);
          });
  connect(connection_panel_, &AtlasConnectionPanel::entity_selected, this,
          [this](const QString& id) {
            if (!id.isEmpty()) on_graph_entity_clicked(id);
          });
  connect(connection_panel_, &AtlasConnectionPanel::source_requested, this,
          [this](const QString& file_rel, const QString& anchor, int line) {
            open_source_location(file_rel, anchor, line, true);
          });
  right_lay->addWidget(connection_panel_);

  // Hero Inspector Card (Portrait / Medallion + Title + Split Confidence + Deep Link + Prose).
  inspector_card_ = new QFrame(inspector_body_);
  inspector_card_->setFrameShape(QFrame::StyledPanel);
  inspector_card_->setStyleSheet(
      "QFrame { background: #221712; border: 1px solid #593e2e; border-radius: 10px; }");
  auto* card_lay = new QVBoxLayout(inspector_card_);
  card_lay->setContentsMargins(12, 12, 12, 12);
  card_lay->setSpacing(8);

  auto* hero_row = new QHBoxLayout();
  hero_row->setSpacing(12);
  hero_avatar_ = new AtlasAvatarWidget(96, inspector_card_);
  hero_avatar_->hide();
  hero_row->addWidget(hero_avatar_, 0, Qt::AlignTop);

  auto* meta_col = new QVBoxLayout();
  meta_col->setSpacing(5);

  title_label_ = new QLabel(QStringLiteral("Select a pin or character"), inspector_card_);
  QFont tf = title_label_->font();
  tf.setPointSize(tf.pointSize() + 3);
  tf.setBold(true);
  title_label_->setFont(tf);
  title_label_->setWordWrap(true);
  title_label_->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Minimum);
  title_label_->setStyleSheet("QLabel { background: transparent; border: none; color: #f2e6d6; }");
  meta_col->addWidget(title_label_);

  auto* conf_col = new QVBoxLayout();
  conf_col->setSpacing(4);
  auto* conf_row1 = new QHBoxLayout();
  conf_row1->setSpacing(6);
  primary_conf_chip_ = new QLabel("", inspector_card_);
  primary_conf_chip_->hide();
  conf_row1->addWidget(primary_conf_chip_);
  conf_row1->addStretch(1);
  conf_col->addLayout(conf_row1);

  auto* conf_row2 = new QHBoxLayout();
  conf_row2->setSpacing(6);
  secondary_conf_chip_ = new QLabel("", inspector_card_);
  secondary_conf_chip_->hide();
  kind_chip_ = new QLabel("", inspector_card_);
  kind_chip_->hide();
  conf_row2->addWidget(secondary_conf_chip_);
  conf_row2->addWidget(kind_chip_);
  conf_row2->addStretch(1);
  conf_col->addLayout(conf_row2);
  meta_col->addLayout(conf_col);

  deeplink_btn_ = new QPushButton("", inspector_card_);
  deeplink_btn_->setFlat(true);
  deeplink_btn_->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);
  deeplink_btn_->setCursor(Qt::PointingHandCursor);
  deeplink_btn_->setStyleSheet(
      "QPushButton { text-align: left; color: #5ac6e4; background: transparent; border: none; "
      "padding: 0; font-family: monospace; font-size: 11px; }"
      "QPushButton:hover { text-decoration: underline; }");
  deeplink_btn_->setToolTip(QStringLiteral("Click to copy deep link URI to clipboard"));
  deeplink_btn_->hide();
  connect(deeplink_btn_, &QPushButton::clicked, this, [this]() {
    const QString uri = active_deep_link();
    if (!uri.isEmpty()) {
      if (auto* cb = QApplication::clipboard()) cb->setText(uri);
      if (status_cb_) status_cb_("Copied deep link: " + uri.toStdString());
    }
  });
  meta_col->addWidget(deeplink_btn_);

  inspector_open_questions_btn_ = new QPushButton(QStringLiteral("Open questions: 0"), inspector_card_);
  inspector_open_questions_btn_->setFlat(true);
  inspector_open_questions_btn_->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);
  inspector_open_questions_btn_->setCursor(Qt::PointingHandCursor);
  inspector_open_questions_btn_->setStyleSheet(
      "QPushButton { text-align: left; color: #f7ba74; background: transparent; border: none; "
      "padding: 2px 0 0 0; font-size: 11px; font-weight: bold; }"
      "QPushButton:hover { color: #ffe2b3; text-decoration: underline; }"
      "QPushButton:disabled { color: #8c7868; font-weight: normal; }");
  inspector_open_questions_btn_->setToolTip(
      QStringLiteral("Jump to this entity's open questions in the Gaps tab (#302)"));
  inspector_open_questions_btn_->hide();
  connect(inspector_open_questions_btn_, &QPushButton::clicked, this, [this]() {
    open_entity_open_questions(active_open_questions_group_id_);
  });
  meta_col->addWidget(inspector_open_questions_btn_);
  meta_col->addStretch(1);
  hero_row->addLayout(meta_col, 1);
  card_lay->addLayout(hero_row);

  description_label_ = new QLabel(
      QStringLiteral("Click any pin on the map, open Directory / Open Gaps, or press Ctrl+K to jump to a pin or character."),
      inspector_card_);
  description_label_->setWordWrap(true);
  description_label_->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Minimum);
  description_label_->setStyleSheet(
      "QLabel { background: transparent; border: none; color: #d8c6b2; padding-top: 4px; }");
  card_lay->addWidget(description_label_);
  right_lay->addWidget(inspector_card_);

  // Inspector "What's missing" completeness checklist card (#318).
  completeness_card_ = new AtlasCompletenessCard(inspector_body_);
  connect(completeness_card_, &AtlasCompletenessCard::open_source_requested, this,
          [this](const QString& file_rel, const QString& anchor, int line) {
            open_source_location(file_rel, anchor, line, true);
          });
  completeness_card_->hide();
  right_lay->addWidget(completeness_card_);

  // 3D Buildings & Sites card (Region view hook for lane U6 #278).
  buildings_group_ = new QGroupBox(QStringLiteral("3D Buildings && Sites (U6 · Qt Quick 3D)"),
                                   inspector_body_);
  auto* bld_lay = new QVBoxLayout(buildings_group_);
  bld_lay->setSpacing(6);
  buildings_note_ = new QLabel(
      QStringLiteral("Local glTF models open on demand; Atlas never starts Blender or ComfyUI."),
      buildings_group_);
  buildings_note_->setWordWrap(true);
  buildings_note_->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Minimum);
  buildings_note_->setStyleSheet("QLabel { color: #b6a18d; font-size: 11px; }");
  enter_street_view_btn_ = new QPushButton(QStringLiteral("Enter Street View"), buildings_group_);
  enter_street_view_btn_->setObjectName(QStringLiteral("atlasEnterStreetViewBtn"));
  enter_street_view_btn_->setCursor(Qt::PointingHandCursor);
  enter_street_view_btn_->setToolTip(QStringLiteral(
      "Explore this region's 3D street scene directly (same as zooming past 7.2x on the map)"));
  enter_street_view_btn_->setStyleSheet(
      "QPushButton { background: #1c3a32; color: #8ae6c1; border: 1px solid #3e9b78; "
      "border-radius: 8px; padding: 6px 12px; font-weight: bold; }"
      "QPushButton:hover { background: #254d42; border-color: #5ed4a4; }"
      "QPushButton:disabled { background: #1d1511; color: #6e5f53; border-color: #36261d; }");
  connect(enter_street_view_btn_, &QPushButton::clicked, this,
          [this]() { enter_street_view_for_selection(); });
#ifndef RP_ATLAS_HAS_SCENE_VIEW
  enter_street_view_btn_->setEnabled(false);
  enter_street_view_btn_->setToolTip(QStringLiteral("Street View scene module not enabled in this build"));
#endif
  enter_street_view_btn_->hide();

  inspect_3d_btn_ = new QPushButton(QStringLiteral("Inspect 3D ↗"), buildings_group_);
  inspect_3d_btn_->setCursor(Qt::PointingHandCursor);
  inspect_3d_btn_->setStyleSheet(
      "QPushButton { background: #e5b254; color: #110b09; border: none; border-radius: 8px; "
      "padding: 6px 14px; font-weight: bold; }"
      "QPushButton:hover { background: #f0c571; }");
  connect(inspect_3d_btn_, &QPushButton::clicked, this, [this]() {
    if (selection_kind_ == SelectionKind::Region && !selected_id_.isEmpty()) {
      emit open_building_viewer_requested(selected_id_);
      open_building_viewer(selected_id_);
    } else if (selection_kind_ == SelectionKind::Building && !selected_building_region_id_.isEmpty()) {
      emit open_building_viewer_requested(selected_building_region_id_);
      open_building_viewer(selected_building_region_id_, selected_id_);
    }
  });
#ifndef RP_ATLAS_HAS_BUILDING_VIEWER
  inspect_3d_btn_->setEnabled(false);
  inspect_3d_btn_->setToolTip(QStringLiteral("Qt Quick 3D module not present in this build"));
#endif
  bld_lay->addWidget(buildings_note_);
  buildings_list_layout_ = new QVBoxLayout();
  buildings_list_layout_->setSpacing(4);
  bld_lay->addLayout(buildings_list_layout_);
  auto* bld_btn_row = new QHBoxLayout();
  bld_btn_row->setSpacing(6);
  bld_btn_row->addStretch(1);
  bld_btn_row->addWidget(enter_street_view_btn_);
  bld_btn_row->addWidget(inspect_3d_btn_);
  bld_lay->addLayout(bld_btn_row);
  buildings_group_->hide();
  right_lay->addWidget(buildings_group_);

  // Typed Character / Region Links section (with 36 px circular portraits!).
  links_group_ = new QGroupBox(QStringLiteral("Typed Links"), inspector_body_);
  links_layout_ = new QVBoxLayout(links_group_);
  links_layout_->setSpacing(6);
  links_group_->hide();
  right_lay->addWidget(links_group_);

  // Connected §7 Relationships section.
  edges_group_ = new QGroupBox(QStringLiteral("§7 Relationships"), inspector_body_);
  edges_layout_ = new QVBoxLayout(edges_group_);
  edges_layout_->setSpacing(6);
  edges_group_->hide();
  right_lay->addWidget(edges_group_);

  // GDD / Mechanics box (hidden while show_mechanics_ == false, Roadmap Rule 4).
  mechanics_group_ = new QGroupBox(QStringLiteral("GDD / Mechanics (Toggle G)"), inspector_body_);
  auto* mech_lay = new QVBoxLayout(mechanics_group_);
  mechanics_body_ = new QLabel("", mechanics_group_);
  mechanics_body_->setWordWrap(true);
  mechanics_body_->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Minimum);
  mech_lay->addWidget(mechanics_body_);
  mechanics_group_->hide();
  right_lay->addWidget(mechanics_group_);

  // Source Citation + Last Changed provenance (#296) + Open Source / Open in Review action row.
  source_group_ = new QGroupBox(QStringLiteral("Source Citation (Read-Only)"), inspector_body_);
  auto* src_lay = new QVBoxLayout(source_group_);
  src_lay->setSpacing(6);
  source_text_label_ = new QLabel(QStringLiteral("?"), source_group_);
  source_text_label_->setWordWrap(true);
  source_text_label_->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Minimum);
  src_lay->addWidget(source_text_label_);

  // Compact "Last changed" provenance block (#296, from GET /lore/changes).
  last_changed_frame_ = new QFrame(source_group_);
  last_changed_frame_->setStyleSheet(
      "QFrame { background: #1a120e; border: 1px solid #3f2b1f; border-radius: 6px; }");
  auto* lc_lay = new QVBoxLayout(last_changed_frame_);
  lc_lay->setContentsMargins(8, 6, 8, 6);
  lc_lay->setSpacing(3);
  auto* lc_hdr = new QHBoxLayout();
  lc_hdr->setSpacing(6);
  auto* lc_title = new QLabel(QStringLiteral("Last changed"), last_changed_frame_);
  lc_title->setStyleSheet(
      "QLabel { background: transparent; border: none; color: #b8a391; font-weight: bold; "
      "font-size: 11px; }");
  lc_hdr->addWidget(lc_title);

  last_changed_sha_btn_ = new QPushButton(QStringLiteral("?"), last_changed_frame_);
  last_changed_sha_btn_->setCursor(Qt::PointingHandCursor);
  last_changed_sha_btn_->setStyleSheet(
      "QPushButton { background: #120c09; color: #5ac6e4; border: 1px solid #3c5864; "
      "border-radius: 5px; padding: 1px 6px; font-family: monospace; font-size: 11px; "
      "font-weight: bold; }"
      "QPushButton:hover { background: #1f2b31; border-color: #5ac6e4; }");
  connect(last_changed_sha_btn_, &QPushButton::clicked, this, [this]() {
    if (!last_changed_full_sha_.isEmpty()) copy_commit_sha(last_changed_full_sha_);
  });
  last_changed_sha_btn_->hide();
  lc_hdr->addWidget(last_changed_sha_btn_);

  last_changed_retry_btn_ = new QPushButton(QStringLiteral("Retry"), last_changed_frame_);
  last_changed_retry_btn_->setCursor(Qt::PointingHandCursor);
  last_changed_retry_btn_->setStyleSheet(
      "QPushButton { background: #3c2312; color: #f7ba74; border: 1px solid #e38b3b; "
      "border-radius: 5px; padding: 1px 7px; font-size: 10px; font-weight: bold; }"
      "QPushButton:hover { background: #523018; }");
  connect(last_changed_retry_btn_, &QPushButton::clicked, this,
          [this]() { refresh_entity_changes(); });
  last_changed_retry_btn_->hide();
  lc_hdr->addWidget(last_changed_retry_btn_);
  lc_hdr->addStretch(1);
  lc_lay->addLayout(lc_hdr);

  last_changed_label_ = new QLabel(QStringLiteral("?"), last_changed_frame_);
  last_changed_label_->setWordWrap(true);
  last_changed_label_->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Minimum);
  last_changed_label_->setStyleSheet(
      "QLabel { background: transparent; border: none; color: #d8c6b2; font-size: 11px; }");
  lc_lay->addWidget(last_changed_label_);
  src_lay->addWidget(last_changed_frame_);
  auto* src_btns = new QHBoxLayout();
  src_btns->setSpacing(8);
  open_source_btn_ = new QPushButton(QStringLiteral("Open Source (O)"), source_group_);
  open_source_btn_->setCursor(Qt::PointingHandCursor);
  open_source_btn_->setToolTip(
      QStringLiteral("Open the cited markdown file at its source line (read-only)"));
  connect(open_source_btn_, &QPushButton::clicked, this, [this]() { open_selected_source(true); });
  src_btns->addWidget(open_source_btn_, 1);

  open_review_btn_ = new QPushButton(QStringLiteral("Open in Review ↗"), source_group_);
  open_review_btn_->setCursor(Qt::PointingHandCursor);
  open_review_btn_->setToolTip(
      QStringLiteral("Jump to this portrait's folder in Review (Roadmap Rule 8)"));
  open_review_btn_->setStyleSheet(
      "QPushButton { background: #32231b; color: #f2e6d6; border: 1px solid #76563e; "
      "border-radius: 5px; padding: 5px 10px; font-weight: bold; }"
      "QPushButton:hover { border-color: #e5b254; }");
  connect(open_review_btn_, &QPushButton::clicked, this, [this]() {
    if (!navigate_cb_ || selection_kind_ != SelectionKind::Character) return;
    const auto* ch = find_character(index_, selected_id_.toStdString());
    if (!ch || ch->portrait.path.empty()) return;
    std::string rel = ch->portrait.path;
    const std::string prefix = "game/art/concepts/";
    if (rel.rfind(prefix, 0) == 0) rel = rel.substr(prefix.size());
    rp::dashboard::NavigationRequest req;
    req.screen_id = "review";
    req.params["library"] = "concepts";
    req.params["path"] = rel;
    navigate_cb_(req);
  });
  open_review_btn_->hide();
  src_btns->addWidget(open_review_btn_);
  src_lay->addLayout(src_btns);

  export_char_sheet_btn_ = new QPushButton(QStringLiteral("Export character sheet…"), source_group_);
  export_char_sheet_btn_->setCursor(Qt::PointingHandCursor);
  export_char_sheet_btn_->setToolTip(QStringLiteral(
      "Render a PNG character sheet card to ~/RoguePlay-Data/atlas/exports/ (honours Safe Share, #309)"));
  export_char_sheet_btn_->setStyleSheet(
      "QPushButton { background: #2c2013; color: #f6d37b; border: 1px solid #c99a42; "
      "border-radius: 5px; padding: 5px 10px; font-weight: bold; }"
      "QPushButton:hover { background: #3d2c19; border-color: #f6d37b; }");
  connect(export_char_sheet_btn_, &QPushButton::clicked, this,
          [this]() { open_character_sheet_export_dialog(); });
  export_char_sheet_btn_->hide();
  src_lay->addWidget(export_char_sheet_btn_);

  show_in_cast_btn_ = new QPushButton(QStringLiteral("Show in Cast ↗"), source_group_);
  show_in_cast_btn_->setCursor(Qt::PointingHandCursor);
  show_in_cast_btn_->setToolTip(QStringLiteral(
      "Open this character's profile on the Cast screen, if a card has the same id"));
  show_in_cast_btn_->setStyleSheet(open_review_btn_->styleSheet());
  connect(show_in_cast_btn_, &QPushButton::clicked, this, [this]() { show_selected_in_cast(); });
  show_in_cast_btn_->hide();
  src_lay->addWidget(show_in_cast_btn_);

  source_group_->hide();
  right_lay->addWidget(source_group_);

  // Collapsible "Mentions (N)" section (#301, from GET /lore/concordance #300).
  mentions_section_ = new AtlasMentionsSection(inspector_body_);
  connect(mentions_section_, &AtlasMentionsSection::open_source_requested, this,
          [this](const QString& file_rel, const QString& anchor, int line) {
            open_source_location(file_rel, anchor, line, true);
          });
  connect(mentions_section_, &AtlasMentionsSection::retry_requested, this,
          [this]() { refresh_concordance(); });
  mentions_section_->hide();
  right_lay->addWidget(mentions_section_);

  right_lay->addStretch(1);
  inspector_scroll_->setWidget(inspector_body_);
  drawer_stack_->addWidget(inspector_scroll_);

  // ---- Drawer Tab 1: Full-height Atlas Directory ----
  directory_list_ = new QListWidget(drawer_stack_);
  directory_list_->setWordWrap(true);
  directory_list_->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
  directory_list_->setTextElideMode(Qt::ElideNone);
  directory_list_->setStyleSheet(
      "QListWidget { background: #1c130f; border: 1px solid #463022; border-radius: 8px; "
      "padding: 4px; }"
      "QListWidget::item { padding: 6px 8px; border-radius: 5px; }"
      "QListWidget::item:hover { background: #2d1e17; }");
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
  lint_gaps_lay->setContentsMargins(0, 0, 0, 0);
  lint_gaps_lay->setSpacing(4);
  auto* lint_gaps_hdr_row = new QHBoxLayout();
  lint_gaps_hdr_row->setContentsMargins(0, 0, 0, 0);
  lint_gaps_hdr_row->setSpacing(6);
  lint_gaps_header_label_ = new QLabel(QStringLiteral("Index & Lint Gaps (0)"), lint_gaps_pane);
  lint_gaps_header_label_->setStyleSheet(
      "QLabel { background: #1c130f; color: #f7ba74; border: 1px solid #463022; "
      "border-radius: 7px; padding: 4px 8px; font-weight: bold; font-size: 11px; }");
  lint_gaps_hdr_row->addWidget(lint_gaps_header_label_, 1);

  gaps_sort_missing_btn_ = new QPushButton(QStringLiteral("Most missing"), lint_gaps_pane);
  gaps_sort_missing_btn_->setObjectName(QStringLiteral("atlasGapsSortMissingBtn"));
  gaps_sort_missing_btn_->setCheckable(true);
  gaps_sort_missing_btn_->setCursor(Qt::PointingHandCursor);
  gaps_sort_missing_btn_->setToolTip(
      QStringLiteral("Sort entities by how many checklist items they miss (#318)"));
  gaps_sort_missing_btn_->setStyleSheet(
      "QPushButton { background: #261b15; color: #d9c6b2; border: 1px solid #593e2e; "
      "border-radius: 7px; padding: 4px 9px; font-size: 11px; font-weight: bold; }"
      "QPushButton:hover { border-color: #c99a42; color: #f6e7cf; }"
      "QPushButton:checked { background: #4a3519; color: #f6d37b; border-color: #e5b254; }");
  connect(gaps_sort_missing_btn_, &QPushButton::toggled, this,
          [this](bool checked) { set_gaps_sort_by_missing(checked); });
  lint_gaps_hdr_row->addWidget(gaps_sort_missing_btn_);
  lint_gaps_lay->addLayout(lint_gaps_hdr_row);

  gaps_list_ = new QListWidget(lint_gaps_pane);
  gaps_list_->setWordWrap(true);
  gaps_list_->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
  gaps_list_->setTextElideMode(Qt::ElideNone);
  gaps_list_->setStyleSheet(
      "QListWidget { background: #1c130f; border: 1px solid #463022; border-radius: 8px; "
      "padding: 4px; }"
      "QListWidget::item { padding: 7px 8px; border-radius: 5px; color: #f7ba74; }"
      "QListWidget::item:hover { background: #2d1e17; }");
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

  drawer_root->addWidget(drawer_stack_, 1);

  main_splitter_->addWidget(view_stack_);
  main_splitter_->addWidget(drawer_container_);
  main_splitter_->setStretchFactor(0, 7);
  main_splitter_->setStretchFactor(1, 3);
  rp::dashboard::common::LayoutStore::bind_splitter(kScreenId, "main_splitter", main_splitter_,
                                                    {920, 430});
  connect(main_splitter_, &QSplitter::splitterMoved, this, [this](int, int) {
    const auto sz = main_splitter_->sizes();
    if (sz.size() == 2 && sz[1] >= 260) {
      expanded_drawer_width_ = sz[1];
    }
  });
  root->addWidget(main_splitter_, 1);

  // Animations: drawer width OutCubic (180 ms) + inspector crossfade OutQuad (140 ms).
  drawer_anim_ = new QVariantAnimation(this);
  drawer_anim_->setEasingCurve(QEasingCurve::OutCubic);
  connect(drawer_anim_, &QVariantAnimation::valueChanged, this, [this](const QVariant& val) {
    if (!main_splitter_) return;
    const int dw = std::max(0, val.toInt());
    const int total = std::max(dw + 240, main_splitter_->width());
    main_splitter_->setSizes({std::max(0, total - dw), dw});
  });
  connect(drawer_anim_, &QVariantAnimation::finished, this, [this]() {
    if (drawer_collapsed_ && drawer_container_) drawer_container_->hide();
  });

  inspector_opacity_ = new QGraphicsOpacityEffect(inspector_body_);
  inspector_opacity_->setOpacity(1.0);
  inspector_body_->setGraphicsEffect(inspector_opacity_);
  crossfade_anim_ = new QPropertyAnimation(inspector_opacity_, "opacity", this);
  crossfade_anim_->setEasingCurve(QEasingCurve::OutQuad);

  // Local keyboard shortcuts matching AtlasScreen::shortcuts() (skip when typing in QLineEdit).
  auto bind_key = [this](const QKeySequence& seq, auto&& fn) {
    auto* sc = new QShortcut(seq, this);
    sc->setContext(Qt::WidgetWithChildrenShortcut);
    connect(sc, &QShortcut::activated, this, [this, fn = std::forward<decltype(fn)>(fn)]() {
      if (qobject_cast<QLineEdit*>(QApplication::focusWidget()) != nullptr) return;
      fn();
    });
  };
  bind_key(QKeySequence(Qt::Key_M), [this]() {
    set_view_mode(view_mode_ == AtlasViewMode::Map ? AtlasViewMode::Graph : AtlasViewMode::Map);
  });
  bind_key(QKeySequence(Qt::Key_U), [this]() { set_undecided_only(!undecided_only_); });
  bind_key(QKeySequence(Qt::Key_G), [this]() { set_show_mechanics(!show_mechanics_); });
  bind_key(QKeySequence(Qt::Key_O), [this]() { open_selected_source(true); });
  bind_key(QKeySequence(Qt::Key_Plus), [this]() { zoom_in(); });
  bind_key(QKeySequence(Qt::Key_Equal), [this]() { zoom_in(); });
  bind_key(QKeySequence(Qt::Key_Minus), [this]() { zoom_out(); });
  bind_key(QKeySequence(Qt::Key_0), [this]() { fit_map(); });
  bind_key(QKeySequence(Qt::Key_N), [this]() { set_nudge_mode(!nudge_mode()); });
  bind_key(QKeySequence(Qt::Key_Slash), [this]() { focus_search(); });
  bind_key(QKeySequence(Qt::Key_Backslash),
           [this]() { set_drawer_collapsed(!drawer_collapsed_); });
  bind_key(QKeySequence(Qt::SHIFT | Qt::Key_M), [this]() { open_3d_graph_window(); });
  bind_key(QKeySequence(Qt::SHIFT | Qt::Key_B), [this]() {
    if (selection_kind_ == SelectionKind::Region && !selected_id_.isEmpty()) {
      open_building_viewer(selected_id_);
    }
  });
}

}  // namespace rp::dashboard::atlas_shell
