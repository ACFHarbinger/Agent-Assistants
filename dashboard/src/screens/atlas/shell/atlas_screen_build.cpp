#include "screens/atlas/common/atlas_style.hpp"
#include "screens/extract/player/flow_layout.hpp"
#include "screens/atlas/shell/atlas_screen_detail.hpp"

#include "ui/theme/theme_colors.hpp"
#include "ui/theme/theme_metrics.hpp"

namespace rp::dashboard::atlas_shell {

void AtlasWidget::build_ui() {
  auto* root = new QVBoxLayout(this);
  ui::theme_gaps(this, root, "space_sm", {"space_md", "space_sm", "space_md", "space_md"});

  // Shared ScreenStatusStrip (#252): Loading / Empty / Error / Recover.
  status_strip_ = new rp::dashboard::common::ScreenStatusStrip(this);
  connect(status_strip_, &rp::dashboard::common::ScreenStatusStrip::retry_clicked, this,
          [this]() { reload(); });
  root->addWidget(status_strip_);

  build_header_bar(root);

  // Dismissible non-blocking notice bar for Saved Views (#295) when a view's pin/building
  // no longer exists in the live lore index or a deep-linked view name is missing.
  saved_view_notice_bar_ = new QFrame(this);
  saved_view_notice_bar_->setObjectName(QStringLiteral("atlasSavedViewNotice"));
  atlas::set_style(saved_view_notice_bar_,
      "#atlasSavedViewNotice { background: @surface; border: 1px solid @accent; "
      "border-radius: @radius_sm; }"
      "QLabel { background: transparent; color: @accent; font-size: @fs_small; }"
      "QPushButton { background: transparent; color: @accent; border: 1px solid @button_border; "
      "border-radius: @radius_xs; padding: @space_xxs @space_sm; font-weight: bold; }"
      "QPushButton:hover { border-color: @accent; }");
  auto* notice_row = new QHBoxLayout(saved_view_notice_bar_);
  ui::theme_gaps(saved_view_notice_bar_, notice_row, "space_md",
                 {"space_lg", "space_xs", "space_md", "space_xs"});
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
  ui::theme_gaps(drawer_container_, drawer_root, "space_sm", {"space_sm", "0", "0", "0"});

  // Drawer tab bar + collapse toggle (Inspector | Directory | Gaps | Changes).
  auto* tab_bar = new QFrame(drawer_container_);
  ui::set_style_property(tab_bar, "bar", "compact");  // six tabs in the drawer's width
  tab_bar->setObjectName("atlasDrawerTabs");
  atlas::set_style(tab_bar, QStringLiteral("QPushButton { padding: @space_xxs @space_sm; font-size: @fs_caption; }"));
  auto* tab_lay = new extract::FlowLayout(tab_bar, 3, 3);
  ui::theme_flow_gaps(tab_bar, tab_lay, "3", "3");
  ui::theme_gaps(tab_bar, tab_lay, nullptr, {"space_sm", "space_xs"});

  tab_inspector_btn_ = new QPushButton(QStringLiteral("Inspector"), tab_bar);
  tab_inspector_btn_->setCheckable(true);
  tab_inspector_btn_->setCursor(Qt::PointingHandCursor);
  ui::set_style_property(tab_inspector_btn_, "role", "toggle");
  connect(tab_inspector_btn_, &QPushButton::clicked, this,
          [this]() { set_drawer_tab(DrawerTab::Inspector); });
  tab_lay->addWidget(tab_inspector_btn_);

  tab_directory_btn_ = new QPushButton(QStringLiteral("Directory (0)"), tab_bar);
  tab_directory_btn_->setCheckable(true);
  tab_directory_btn_->setCursor(Qt::PointingHandCursor);
  ui::set_style_property(tab_directory_btn_, "role", "toggle");
  connect(tab_directory_btn_, &QPushButton::clicked, this,
          [this]() { set_drawer_tab(DrawerTab::Directory); });
  tab_lay->addWidget(tab_directory_btn_);

  tab_gaps_btn_ = new QPushButton(QStringLiteral("Gaps (0)"), tab_bar);
  tab_gaps_btn_->setCheckable(true);
  tab_gaps_btn_->setCursor(Qt::PointingHandCursor);
  tab_gaps_btn_->setToolTip(
      QStringLiteral("Open Gaps — undecided pins, untyped links, and missing portraits"));
  ui::set_style_property(tab_gaps_btn_, "role", "toggle");
  connect(tab_gaps_btn_, &QPushButton::clicked, this,
          [this]() { set_drawer_tab(DrawerTab::OpenGaps); });
  tab_lay->addWidget(tab_gaps_btn_);

  tab_changes_btn_ = new QPushButton(QStringLiteral("Changes"), tab_bar);
  tab_changes_btn_->setCheckable(true);
  tab_changes_btn_->setCursor(Qt::PointingHandCursor);
  tab_changes_btn_->setToolTip(
      QStringLiteral("Recent lore changes since a chosen git revision or date (#296)"));
  ui::set_style_property(tab_changes_btn_, "role", "toggle");
  connect(tab_changes_btn_, &QPushButton::clicked, this,
          [this]() { set_drawer_tab(DrawerTab::Changes); });
  tab_lay->addWidget(tab_changes_btn_);

  tab_decisions_btn_ = new QPushButton(QStringLiteral("Decisions"), tab_bar);
  tab_decisions_btn_->setCheckable(true);
  tab_decisions_btn_->setCursor(Qt::PointingHandCursor);
  tab_decisions_btn_->setToolTip(
      QStringLiteral("Canon decision ledger — dated overseer decisions & §1 rules (#319)"));
  ui::set_style_property(tab_decisions_btn_, "role", "toggle");
  connect(tab_decisions_btn_, &QPushButton::clicked, this,
          [this]() { set_drawer_tab(DrawerTab::Decisions); });
  tab_lay->addWidget(tab_decisions_btn_);

  tab_timeline_btn_ = new QPushButton(QStringLiteral("Timeline"), tab_bar);
  tab_timeline_btn_->setObjectName("atlasTimelineTab");
  tab_timeline_btn_->setCheckable(true);
  tab_timeline_btn_->setCursor(Qt::PointingHandCursor);
  tab_timeline_btn_->setToolTip(QStringLiteral("Backstory events in the order the lore bible states"));
  ui::set_style_property(tab_timeline_btn_, "role", "toggle");
  connect(tab_timeline_btn_, &QPushButton::clicked, this,
          [this]() { set_drawer_tab(DrawerTab::Timeline); });
  tab_lay->addWidget(tab_timeline_btn_);

  tab_lay->add_stretch_marker();

  collapse_drawer_btn_ = new QPushButton(QStringLiteral("⇥"), tab_bar);
  collapse_drawer_btn_->setMinimumWidth(30);
  collapse_drawer_btn_->setCursor(Qt::PointingHandCursor);
  collapse_drawer_btn_->setToolTip(
      QStringLiteral("Collapse inspector drawer for full map focus (\\)"));
  atlas::set_style(collapse_drawer_btn_, QStringLiteral("QPushButton { padding: @space_xxs; font-size: @fs_body; }"));
  connect(collapse_drawer_btn_, &QPushButton::clicked, this,
          [this]() { set_drawer_collapsed(true); });
  tab_lay->addWidget(collapse_drawer_btn_);
  drawer_root->addWidget(tab_bar);

  // Pin-nudge workbench (#263), docked above the drawer stack while Nudge mode is ON.
  workbench_ = new rp::dashboard::atlas_tiles::PinNudgeWorkbench(drawer_container_);
  atlas::set_style(workbench_,
      "QPushButton { background: @button_bg; color: @text; border: 1px solid @button_border; "
      "border-radius: @radius_sm; padding: @space_xs @space_lg; font-weight: bold; }"
      "QPushButton:hover { background: @button_hover; border-color: @accent; }"
      "QPushButton:disabled { background: @disabled_bg; color: @disabled_text; border-color: @button_border; }");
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

  build_inspector_tab();
  build_directory_and_gaps_tabs();
  build_feed_tabs();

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
