#include "screens/atlas/shell/atlas_screen_detail.hpp"

namespace rp::dashboard::atlas_shell {

void AtlasWidget::build_header_bar(QVBoxLayout* root) {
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
}

}  // namespace rp::dashboard::atlas_shell
