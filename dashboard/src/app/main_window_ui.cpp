#include "app/main_window_detail.hpp"

#include <QFont>
#include <QJsonObject>
#include <QMenu>
#include <QOpenGLWidget>
#include <QShortcut>
#include <QScrollArea>
#include <QSizePolicy>
#include <QVBoxLayout>

#include "app/account_badge.hpp"
#include "app/background_canvas.hpp"
#include "core/theme_settings.hpp"
#include "screens/extract/extract_screen.hpp"
#include "screens/extract/player/flow_layout.hpp"
#include "ui/frame/layout_store.hpp"
#include "ui/theme/theme_metrics.hpp"

namespace rp::dashboard {

using detail_main_window::EscapeEventFilter;
using detail_main_window::kRoleScreenId;
using detail_main_window::StatusLine;

void MainWindow::build_ui() {
  // Qt chooses the native window's surface type from its widget tree at first show.
  // Adding Extract's first OpenGL widget later would destroy and recreate that window.
  // A hidden child selects GL composition up front while the media screens stay lazy.
  // Offscreen / minimal QPA cannot host QOpenGLWidget (it SIGSEGVs).
  if (rp::dashboard::extract::MpvWidget::desktop_opengl_available()) {
    auto* gl_surface = new QOpenGLWidget(this);
    gl_surface->hide();
  }

  // The central widget paints the window colour, or the background image when one is set.
  background_canvas_ = new BackgroundCanvas(this);
  auto* central = background_canvas_;
  auto* root_layout = new QVBoxLayout(central);
  root_layout->setContentsMargins(0, 0, 0, 0);
  root_layout->setSpacing(0);

  main_splitter_ = new QSplitter(Qt::Horizontal, central);
  auto* splitter = main_splitter_;

  // Left navigation sidebar
  sidebar_ = new QWidget(splitter);
  sidebar_->setObjectName(QStringLiteral("navSidebar"));
  sidebar_->setMinimumWidth(160);
  sidebar_->setMaximumWidth(320);
  auto* side_layout = new QVBoxLayout(sidebar_);
  ui::theme_gaps(sidebar_, side_layout, "space_md", {"space_lg", "space_xl"});

  auto* brand = new QLabel("Dashboard", sidebar_);
  QFont bf = brand->font();
  bf.setPointSize(bf.pointSize() + 2);
  bf.setBold(true);
  brand->setFont(bf);
  side_layout->addWidget(brand);

  side_layout->addWidget(build_desk_box(sidebar_));

  nav_filter_ = new QLineEdit(sidebar_);
  nav_filter_->setPlaceholderText("Filter screens...");
  nav_filter_->setClearButtonEnabled(true);
  QObject::connect(nav_filter_, &QLineEdit::textChanged, this,
                   [this](const QString& q) { rebuild_nav_tree(q); });
  QObject::connect(nav_filter_, &QLineEdit::returnPressed, this, [this]() {
    const std::vector<QTreeWidgetItem*> items = nav_screen_items();
    if (items.empty()) return;
    navigate_to(NavigationRequest{items.front()->data(0, kRoleScreenId).toString().toStdString(), {}});
    if (nav_filter_ && !nav_filter_->text().isEmpty()) nav_filter_->clear();
  });
  side_layout->addWidget(nav_filter_);

  nav_tree_ = new QTreeWidget(sidebar_);
  nav_tree_->setHeaderHidden(true);
  nav_tree_->setIndentation(14);
  QObject::connect(nav_tree_, &QTreeWidget::itemClicked, this,
                   [this](QTreeWidgetItem* item, int) {
                     if (!item) return;
                     const QString sid = item->data(0, kRoleScreenId).toString();
                     if (!sid.isEmpty()) {
                       navigate_to(NavigationRequest{sid.toStdString(), {}});
                     }
                   });
  side_layout->addWidget(nav_tree_, 1);

  auto* theme_row = new QHBoxLayout();
  theme_row->addWidget(new QLabel("Theme:", sidebar_));
  theme_box_ = new QComboBox(sidebar_);
  theme_box_->addItem("Obsidian", "obsidian");
  theme_box_->addItem("Velvet", "velvet");
  theme_box_->addItem("Parchment", "parchment");
  QObject::connect(theme_box_, QOverload<int>::of(&QComboBox::currentIndexChanged), this,
                   [this](int idx) {
                     if (idx < 0) return;
                     apply_theme(theme_box_->itemData(idx).toString().toStdString());
                   });
  theme_row->addWidget(theme_box_, 1);
  side_layout->addLayout(theme_row);
  auto* preferences = new QPushButton(tr("Application Settings"), sidebar_);
  preferences->setObjectName("openApplicationSettings");
  preferences->setToolTip(tr("Application Settings (Ctrl+,)"));
  preferences->setEnabled(settings_ != nullptr);
  connect(preferences, &QPushButton::clicked, this, &MainWindow::open_application_settings);
  side_layout->addWidget(preferences);

  // Right content area: header bar + offline/crash/port-busy banner + stacked screens
  auto* right = new QWidget(splitter);
  auto* right_layout = new QVBoxLayout(right);
  right_layout->setContentsMargins(0, 0, 0, 0);
  right_layout->setSpacing(0);

  header_bar_ = new QFrame(right);
  header_bar_->setObjectName("headerBar");
  auto* header_root = new QVBoxLayout(header_bar_);
  ui::theme_gaps(header_bar_, header_root, "space_xs", {"space_xl", "space_md", "space_xxl", "space_md"});

  auto* header_top_row = new QHBoxLayout();
  ui::theme_gaps(header_bar_, header_top_row, "space_sm", {"0"});

  sidebar_toggle_btn_ = new QPushButton(QStringLiteral("☰"), header_bar_);
  sidebar_toggle_btn_->setObjectName(QStringLiteral("headerNavBtn"));
  sidebar_toggle_btn_->setFixedWidth(32);
  sidebar_toggle_btn_->setCursor(Qt::PointingHandCursor);
  sidebar_toggle_btn_->setToolTip(QStringLiteral("Hide sidebar (Ctrl+B)"));
  sidebar_toggle_btn_->setAccessibleName(QStringLiteral("Toggle navigation sidebar"));
  QObject::connect(sidebar_toggle_btn_, &QPushButton::clicked, this,
                   [this]() { toggle_sidebar(); });
  header_top_row->addWidget(sidebar_toggle_btn_);

  nav_back_btn_ = new QPushButton(QStringLiteral("<"), header_bar_);
  nav_back_btn_->setObjectName(QStringLiteral("headerNavBtn"));
  nav_back_btn_->setFixedWidth(30);
  nav_back_btn_->setEnabled(false);
  nav_back_btn_->setCursor(Qt::PointingHandCursor);
  nav_back_btn_->setToolTip(QStringLiteral("Back (Alt+Left)"));
  nav_back_btn_->setAccessibleName(QStringLiteral("Back"));
  QObject::connect(nav_back_btn_, &QPushButton::clicked, this, [this]() { navigate_back(); });
  header_top_row->addWidget(nav_back_btn_);

  nav_forward_btn_ = new QPushButton(QStringLiteral(">"), header_bar_);
  nav_forward_btn_->setObjectName(QStringLiteral("headerNavBtn"));
  nav_forward_btn_->setFixedWidth(30);
  nav_forward_btn_->setEnabled(false);
  nav_forward_btn_->setCursor(Qt::PointingHandCursor);
  nav_forward_btn_->setToolTip(QStringLiteral("Forward (Alt+Right)"));
  nav_forward_btn_->setAccessibleName(QStringLiteral("Forward"));
  QObject::connect(nav_forward_btn_, &QPushButton::clicked, this,
                   [this]() { navigate_forward(); });
  header_top_row->addWidget(nav_forward_btn_);

  header_top_row->addStretch(1);
  // Wraps when large text makes the row wider than the window.
  auto* header_tools = new extract::FlowLayout(nullptr, 6, 4);
  ui::theme_flow_gaps(header_bar_, header_tools, "space_sm", "space_xs");
  header_top_row->addLayout(header_tools);

  // Reserved layout slot for the MULTI-ACCOUNT who-am-I badge widget (brief 7).
  header_account_slot_ = new QWidget(header_bar_);
  header_account_slot_->setObjectName(QStringLiteral("headerAccountSlot"));
  header_account_slot_layout_ = new QHBoxLayout(header_account_slot_);
  ui::theme_gaps(header_account_slot_, header_account_slot_layout_, "space_xs", {"0"});
  header_account_slot_->hide();
  header_tools->addWidget(header_account_slot_);

  health_pill_ = new QLabel("Control: checking...", header_bar_);
  header_tools->addWidget(health_pill_);

  // Floating open-tasks tray: overlays the top-right of the screen area below the
  // header on every screen; defaults collapsed so it never blocks controls on startup.
  // Its toggle sits here in the header bar; the panel drops below the header.
  task_tray_ = new TaskTrayWidget(right);
  task_tray_->move_header_to(header_tools);

  palette_btn_ = new QPushButton("Commands (Ctrl+K)", header_bar_);
  palette_btn_->setToolTip("Open command palette to jump to any screen or run actions (Ctrl+K)");
  QObject::connect(palette_btn_, &QPushButton::clicked, this,
                   [this]() { open_command_palette(); });
  header_tools->addWidget(palette_btn_);

  auto* settings = new QPushButton(tr("Settings"), header_bar_);
  settings->setObjectName("headerSettings");
  settings->setToolTip(tr("Application settings and keyboard shortcuts (Ctrl+,)"));
  connect(settings, &QPushButton::clicked, this, &MainWindow::open_application_settings);
  header_tools->addWidget(settings);

  check_dashboard_btn_ = new QPushButton("Check dashboard", header_bar_);
  QObject::connect(check_dashboard_btn_, &QPushButton::clicked, this,
                   [this]() { check_control_health(); });
  header_tools->addWidget(check_dashboard_btn_);

  questions_header_btn_ = new QPushButton(QStringLiteral("Questions (0)"), header_bar_);
  questions_header_btn_->setObjectName(QStringLiteral("questionsHeaderBtn"));
  questions_header_btn_->setProperty("role", QStringLiteral("primary"));
  questions_header_btn_->setCursor(Qt::PointingHandCursor);
  questions_header_btn_->setToolTip(
      QStringLiteral("Jump to next question waiting on Cross (Ctrl+Shift+Q)"));
  questions_header_btn_->hide();
  QObject::connect(questions_header_btn_, &QPushButton::clicked, this,
                   [this]() { open_next_waiting_question(); });
  header_tools->addWidget(questions_header_btn_);

  inspector_toggle_btn_ = new QPushButton(QStringLiteral("Studio"), header_bar_);
  inspector_toggle_btn_->setObjectName(QStringLiteral("inspectorToggleBtn"));
  inspector_toggle_btn_->setProperty("role", QStringLiteral("ghost"));
  inspector_toggle_btn_->setCursor(Qt::PointingHandCursor);
  inspector_toggle_btn_->setToolTip(
      QStringLiteral("Toggle docked Inspector & Theme Studio drawer (Ctrl+Shift+I)"));
  QObject::connect(inspector_toggle_btn_, &QPushButton::clicked, this, [this]() {
    if (inspector_drawer_) inspector_drawer_->toggle_expanded();
  });
  header_tools->addWidget(inspector_toggle_btn_);

  header_root->addLayout(header_top_row);

  // Second row: full-width title and subtitle so neither truncates at default window size.
  auto* title_col = new QVBoxLayout();
  ui::theme_gaps(header_bar_, title_col, "space_xxs", {"0"});
  header_title_ = new QLabel("Overview", header_bar_);
  QFont hf = header_title_->font();
  hf.setPointSize(hf.pointSize() + 3);
  hf.setBold(true);
  header_title_->setFont(hf);
  header_title_->setWordWrap(true);
  header_title_->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Preferred);
  header_summary_ = new QLabel("", header_bar_);
  header_summary_->setObjectName("mutedLabel");
  header_summary_->setWordWrap(true);
  header_summary_->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Preferred);
  header_summary_->hide();
  title_col->addWidget(header_title_);
  title_col->addWidget(header_summary_);
  header_root->addLayout(title_col);

  // Keep the account object available for the session controller even
  // when the control server is running without accounts.
  const auto auth = api_ ? api_->auth() : AuthResolution{};
  auto* account_badge = new AccountBadge(auth, header_account_slot_);
  header_account_slot_layout_->addWidget(account_badge);
  header_account_slot_->setVisible(auth.accounts_initialized && !auth.role.empty());
  header_bar_->installEventFilter(this);
  right_layout->addWidget(header_bar_);

  offline_banner_ = new QFrame(right);
  offline_banner_->setObjectName("offlineBanner");
  auto* banner_layout = new QHBoxLayout(offline_banner_);
  ui::theme_gaps(offline_banner_, banner_layout, "space_lg", {"space_xxl", "space_md"});
  offline_banner_label_ = new QLabel(
      "Control server offline — retrying automatically every 2 s.", offline_banner_);
  offline_banner_label_->setWordWrap(true);
  banner_layout->addWidget(offline_banner_label_, 1);

  start_server_btn_ = new QPushButton("Start server", offline_banner_);
  start_server_btn_->setVisible(launcher_ != nullptr);
  QObject::connect(start_server_btn_, &QPushButton::clicked, this, [this]() {
    if (!launcher_) return;
    if (banner_mode_ == BannerMode::Crashed) {
      launcher_->restart_server();
    } else {
      launcher_->ensure_running();
    }
  });
  banner_layout->addWidget(start_server_btn_);

  retry_now_btn_ = new QPushButton("Retry now", offline_banner_);
  QObject::connect(retry_now_btn_, &QPushButton::clicked, this,
                   [this]() { check_control_health(); });
  banner_layout->addWidget(retry_now_btn_);
  offline_banner_->hide();
  right_layout->addWidget(offline_banner_);

  // A wide screen can overflow at 200% text. Keep its controls reachable
  // without letting the minimum width of a hidden page stretch every other page.
  class ScreenStack final : public QStackedWidget {
   public:
    QSize minimumSizeHint() const override {
      if (!currentWidget()) return {};
      return currentWidget()->minimumSizeHint().expandedTo(currentWidget()->minimumSize());
    }
  };
  auto* viewport = new QScrollArea(right);
  viewport->setWidgetResizable(true);
  viewport->setFrameShape(QFrame::NoFrame);
  viewport->viewport()->setAutoFillBackground(false);
  stack_ = new ScreenStack();
  stack_->layout()->setSizeConstraint(QLayout::SetNoConstraint);
  viewport->setWidget(stack_);
  stack_->setAutoFillBackground(false);
  connect(stack_, &QStackedWidget::currentChanged, viewport, [this, viewport] {
    stack_->updateGeometry();
    viewport->ensureVisible(0, 0);
  });
  right_layout->addWidget(viewport, 1);

  task_tray_->raise();
  task_tray_->set_collapsed(!settings_ || settings_->value("ui.task_tray_collapsed") == "true");
  QObject::connect(task_tray_, &TaskTrayWidget::collapsed_changed, this, [this](bool collapsed) {
    if (settings_) settings_->set_bool("ui.task_tray_collapsed", collapsed);
    place_task_tray();
  });
  QObject::connect(task_tray_, &TaskTrayWidget::task_activated, this, [this](const QString& id) {
    navigate_to(NavigationRequest{"tasks", {{"open", id.toStdString()}}});
  });
  QObject::connect(task_tray_, &TaskTrayWidget::open_all_tasks_requested, this, [this]() {
    if (task_tray_) task_tray_->set_collapsed(true);
    navigate_to(NavigationRequest{"tasks", {}});
  });
  stack_->installEventFilter(this);

  splitter->addWidget(sidebar_);
  splitter->addWidget(right);
  splitter->setStretchFactor(0, 0);
  splitter->setStretchFactor(1, 1);
  common::LayoutStore::bind_splitter("window", "main", splitter, {240, 1120});

  auto* body_row = new QHBoxLayout();
  body_row->setContentsMargins(0, 0, 0, 0);
  body_row->setSpacing(0);

  workspace_rail_ = new ui::WorkspaceAccentRail(central);
  const QString ws_id = repo_root_.empty()
                            ? QStringLiteral("Agent-Assistants")
                            : QString::fromStdString(repo_root_);
  workspace_rail_->set_workspace(ws_id);
  body_row->addWidget(workspace_rail_, 0);
  body_row->addWidget(splitter, 1);

  inspector_drawer_ = new ui::InspectorDrawer(central);
  theme_studio_ = new ui::ThemeStudioWidget(inspector_drawer_);
  inspector_drawer_->set_tab_widget(ui::InspectorDrawer::DrawerTab::Theme, theme_studio_);
  {
    auto* tl_panel = new QWidget(inspector_drawer_);
    tl_panel->setObjectName(QStringLiteral("d1TimelineDrawerPanel"));
    auto* tl_layout = new QVBoxLayout(tl_panel);
    ui::theme_gaps(tl_panel, tl_layout, "space_md", {"space_lg"});
    timeline_drawer_title_ = new QLabel(QStringLiteral("Select an agent or handoff"), tl_panel);
    timeline_drawer_title_->setObjectName(QStringLiteral("d1TimelineDrawerTitle"));
    QFont tf = timeline_drawer_title_->font();
    tf.setBold(true);
    tf.setPointSizeF(tf.pointSizeF() * 1.1);
    timeline_drawer_title_->setFont(tf);
    timeline_drawer_title_->setWordWrap(true);
    timeline_drawer_provenance_ = new QLabel(QStringLiteral("UNKNOWN"), tl_panel);
    timeline_drawer_provenance_->setObjectName(QStringLiteral("d1TimelineDrawerProvenance"));
    timeline_drawer_summary_ = new QLabel(
        QStringLiteral("Left-click any node, ribbon, or chart mark on Overview to inspect its "
                       "live timeline context here."),
        tl_panel);
    timeline_drawer_summary_->setObjectName(QStringLiteral("d1TimelineDrawerSummary"));
    timeline_drawer_summary_->setWordWrap(true);
    auto* open_tl_btn = new QPushButton(QStringLiteral("Open Task Timeline"), tl_panel);
    open_tl_btn->setObjectName(QStringLiteral("d1TimelineDrawerOpenBtn"));
    QObject::connect(open_tl_btn, &QPushButton::clicked, this, [this]() {
      navigate_to({"ca-overview", {{"tab", "timeline"}}});
    });
    tl_layout->addWidget(timeline_drawer_title_);
    tl_layout->addWidget(timeline_drawer_provenance_);
    tl_layout->addWidget(timeline_drawer_summary_);
    tl_layout->addWidget(open_tl_btn);
    tl_layout->addStretch(1);
    inspector_drawer_->set_tab_widget(ui::InspectorDrawer::DrawerTab::Timeline, tl_panel);
  }
  // The drawer studio edits the same preference rows as Application Settings.
  if (settings_) {
    theme_studio_->set_options_source([this] { return load_theme_options(*settings_); });
  }
  QObject::connect(theme_studio_, &ui::ThemeStudioWidget::theme_changed, this,
                   [this](const ThemeOptions& opts) { apply_theme_options(opts); });
  body_row->addWidget(inspector_drawer_, 0);

  root_layout->addLayout(body_row, 1);

  // Global non-blocking /jobs/pipeline status & cancel strip (#600).
  pipeline_strip_ = new PipelineStatusStrip(central);
  pipeline_strip_->set_api_client(api_);
  QObject::connect(pipeline_strip_, &PipelineStatusStrip::open_screen_requested, this,
                   [this](const QString& screen) { navigate_to(screen.toStdString()); });
  root_layout->addWidget(pipeline_strip_);

  // Lane 28: Persistent status bar (server, GPU slots, running jobs, bus activity, font scale).
  persistent_status_bar_ = new QFrame(central);
  persistent_status_bar_->setObjectName(QStringLiteral("persistentStatusBar"));
  persistent_status_bar_->setAccessibleName(QStringLiteral("Persistent status bar"));
  auto* sb_layout = new QHBoxLayout(persistent_status_bar_);
  ui::theme_gaps(persistent_status_bar_, sb_layout, "space_md", {"space_xl", "space_xs"});

  footer_status_ = new StatusLine(QStringLiteral("Ready"), persistent_status_bar_);
  footer_status_->setAccessibleName(QStringLiteral("Status message"));
  footer_status_->setMinimumWidth(160);
  sb_layout->addWidget(footer_status_, 1);
  // The pills wrap when large text makes them wider than the window.
  auto* pills = new extract::FlowLayout(nullptr, 8, 4);
  ui::theme_flow_gaps(persistent_status_bar_, pills, "space_md", "space_xs");
  sb_layout->addLayout(pills);

  auto make_pill = [this](const QString& text, const QString& tip, const QString& a11y) {
    auto* btn = new QPushButton(text, persistent_status_bar_);
    btn->setObjectName(QStringLiteral("statusPill"));
    btn->setToolTip(tip);
    btn->setAccessibleName(a11y);
    btn->setCursor(Qt::PointingHandCursor);
    return btn;
  };

  status_server_pill_ = make_pill(QStringLiteral("Server: Offline"),
                                  QStringLiteral("Click to check control server health"),
                                  QStringLiteral("Server health status"));
  status_gpu_pill_ = make_pill(QStringLiteral("GPU: --"),
                               QStringLiteral("Open Command & Telemetry screen"),
                               QStringLiteral("GPU slot utilization"));
  status_jobs_pill_ = make_pill(QStringLiteral("Jobs: Idle"),
                                QStringLiteral("Open Job Queue screen"),
                                QStringLiteral("Running and queued jobs"));
  run_history_btn_ = make_pill(tr("History"), tr("Recent Workbench run transitions"), tr("Run history"));
  auto* history = new QMenu(run_history_btn_);
  history->setObjectName("workbenchTransitions");
  run_history_btn_->setMenu(history);
  connect(history, &QMenu::aboutToShow, this, &MainWindow::refresh_run_history);
  status_bus_pill_ = make_pill(QStringLiteral("Bus: 0 open"),
                               QStringLiteral("Open Agent Bus screen"),
                               QStringLiteral("Agent bus open claims"));
  status_reminders_pill_ = make_pill(QStringLiteral("Reminders off"),
                                     QStringLiteral("Toggle planner reminders"),
                                     QStringLiteral("Reminder status"));

  QObject::connect(status_server_pill_, &QPushButton::clicked, this,
                   [this]() { check_control_health(); });
  QObject::connect(status_gpu_pill_, &QPushButton::clicked, this,
                   [this]() { navigate_to("telemetry"); });
  auto* job_menu = new QMenu(status_jobs_pill_);
  job_menu->setObjectName("recentJobs");
  status_jobs_pill_->setMenu(job_menu);
  status_jobs_pill_->setToolTip(tr("Job queue, recent notices and pinned runs"));
  connect(job_menu, &QMenu::aboutToShow, this, &MainWindow::populate_jobs_menu);
  pinned_runs_ = new QWidget(central);
  pinned_runs_->setObjectName("pinnedRuns");
  pin_strip_ = new QHBoxLayout(pinned_runs_);
  ui::theme_gaps(pinned_runs_, pin_strip_, nullptr, {"space_md", "space_xxs"});
  pinned_runs_->hide();
  root_layout->addWidget(pinned_runs_);
  QObject::connect(status_bus_pill_, &QPushButton::clicked, this,
                   [this]() { navigate_to("bus"); });
  QObject::connect(status_reminders_pill_, &QPushButton::clicked, this, [this]() {
    if (!api_ || !control_online_) return;
    QJsonObject body;
    body.insert(QStringLiteral("enabled"), !reminder_status_.enabled);
    api_->post_json(QStringLiteral("/ca/reminders/enabled"), body, this, [this](const ApiResponse& res) {
      if (res.ok) refresh_status_bar();
    });
  });

  font_dec_btn_ = make_pill(QStringLiteral("A-"), QStringLiteral("Decrease font size (Ctrl+-)"),
                            QStringLiteral("Decrease font scale"));
  font_pct_btn_ = make_pill(QStringLiteral("100%"), QStringLiteral("Reset font size (Ctrl+0)"),
                            QStringLiteral("Current font scale"));
  font_inc_btn_ = make_pill(QStringLiteral("A+"), QStringLiteral("Increase font size (Ctrl+=)"),
                            QStringLiteral("Increase font scale"));
  QObject::connect(font_dec_btn_, &QPushButton::clicked, this,
                   [this]() { step_font_scale_by(-1); });
  QObject::connect(font_pct_btn_, &QPushButton::clicked, this, [this]() { set_font_scale(1.0); });
  QObject::connect(font_inc_btn_, &QPushButton::clicked, this,
                   [this]() { step_font_scale_by(1); });

  pills->addWidget(status_server_pill_);
  pills->addWidget(status_gpu_pill_);
  pills->addWidget(status_jobs_pill_);
  pills->addWidget(run_history_btn_);
  pills->addWidget(status_bus_pill_);
  pills->addWidget(status_reminders_pill_);
  pills->addWidget(font_dec_btn_);
  pills->addWidget(font_pct_btn_);
  pills->addWidget(font_inc_btn_);
  root_layout->addWidget(persistent_status_bar_);

  // Lane 28: Non-blocking job completion/failure toast notification overlay.
  toast_overlay_ = new QFrame(right);
  toast_overlay_->setObjectName(QStringLiteral("toastOverlay"));
  toast_overlay_->setAccessibleName(QStringLiteral("Job notification"));
  auto* toast_l = new QHBoxLayout(toast_overlay_);
  ui::theme_gaps(toast_overlay_, toast_l, "space_md", {"space_xl", "space_md", "space_lg", "space_md"});
  auto* toast_text = new QVBoxLayout();
  ui::theme_gaps(toast_overlay_, toast_text, "space_xxs");
  toast_title_label_ = new QLabel(toast_overlay_);
  toast_title_label_->setStyleSheet(QStringLiteral("font-weight: bold;"));
  toast_detail_label_ = new QLabel(toast_overlay_);
  toast_detail_label_->setWordWrap(true);
  toast_text->addWidget(toast_title_label_);
  toast_text->addWidget(toast_detail_label_);
  toast_l->addLayout(toast_text, 1);
  toast_open_btn_ = new QPushButton(QStringLiteral("View"), toast_overlay_);
  auto* toast_close_btn = new QPushButton(QStringLiteral("×"), toast_overlay_);
  toast_close_btn->setObjectName(QStringLiteral("toastCloseBtn"));
  toast_close_btn->setAccessibleName(QStringLiteral("Dismiss notification"));
  toast_close_btn->setMaximumWidth(28);
  QObject::connect(toast_open_btn_, &QPushButton::clicked, this, [this]() {
    const std::string target = toast_target_screen_.empty() ? "jobs" : toast_target_screen_;
    dismiss_notification();
    if (toast_job_.isEmpty()) navigate_to(target);
    else open_record(toast_job_);
  });
  QObject::connect(toast_close_btn, &QPushButton::clicked, this,
                   [this]() { dismiss_notification(); });
  toast_l->addWidget(toast_open_btn_);
  toast_l->addWidget(toast_close_btn);
  toast_overlay_->hide();

  toast_timer_ = new QTimer(this);
  toast_timer_->setSingleShot(true);
  toast_timer_->setInterval(8000);
  QObject::connect(toast_timer_, &QTimer::timeout, this, [this]() { dismiss_notification(); });

  // Accessibility: clean names & logical tab order.
  if (nav_filter_) nav_filter_->setAccessibleName(QStringLiteral("Filter navigation screens"));
  if (nav_tree_) nav_tree_->setAccessibleName(QStringLiteral("Navigation sidebar"));
  if (theme_box_) theme_box_->setAccessibleName(QStringLiteral("Dashboard theme selector"));
  if (desk_box_ && nav_filter_) QWidget::setTabOrder(desk_box_, nav_filter_);
  if (nav_filter_ && nav_tree_) QWidget::setTabOrder(nav_filter_, nav_tree_);

  setCentralWidget(central);
  // Typing starts in the filter, as it did while the filter was the sidebar's first control.
  if (nav_filter_) nav_filter_->setFocus(Qt::OtherFocusReason);
  update_status_bar_pills();

  // Global window shortcuts (#250 + Lane 28 font scaling): active across all screens. The
  // keys come from ui.shortcuts.<id> when the person rebound them (apply_shortcut_bindings).
  bind_global_shortcut("global.command_palette", [this]() { open_command_palette(); });
  bind_global_shortcut("global.settings", [this]() { open_application_settings(); });
  bind_global_shortcut("global.shortcut_help", [this]() { open_shortcut_help(); });
  bind_global_shortcut("global.refresh", [this]() { refresh_active_screen(); });
  bind_global_shortcut("global.focus_nav_filter", [this]() { focus_nav_filter(); });
  bind_global_shortcut("global.toggle_sidebar", [this]() { toggle_sidebar(); });
  bind_global_shortcut("global.back", [this]() { navigate_back(); });
  bind_global_shortcut("global.forward", [this]() { navigate_forward(); });
  bind_global_shortcut("global.previous_screen", [this]() { cycle_screen(-1); });
  bind_global_shortcut("global.next_screen", [this]() { cycle_screen(1); });
  bind_global_shortcut("global.font_larger", [this]() { step_font_scale_by(1); });
  bind_global_shortcut("global.font_smaller", [this]() { step_font_scale_by(-1); });
  bind_global_shortcut("global.font_reset", [this]() { set_font_scale(1.0); });
  bind_global_shortcut("global.next_question", [this]() { open_next_waiting_question(); });
  bind_global_shortcut("global.inspector", [this]() {
    if (inspector_drawer_) inspector_drawer_->toggle_expanded();
  });
  apply_shortcut_bindings();

  // Window-scoped Escape handling (nav filter clear -> toast dismiss -> task tray collapse)
  // even when a child widget has focus, without interfering with dialogs or popups.
  new EscapeEventFilter([this](QWidget* target) { return handle_escape_for_widget(target); }, this);
}

}  // namespace rp::dashboard
