#pragma once

#include <QCloseEvent>
#include <QComboBox>
#include <QElapsedTimer>
#include <QFileSystemWatcher>
#include <QFrame>
#include <QHBoxLayout>
#include <QKeyEvent>
#include <QLabel>
#include <QLineEdit>
#include <QMainWindow>
#include <QPaintEvent>
#include <QPointer>
#include <QPushButton>
#include <QShortcut>
#include <QSplitter>
#include <QStackedWidget>
#include <QTimer>
#include <QTreeWidget>

#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <set>
#include <string>
#include <utility>
#include <vector>

#include "app/command_palette_dialog.hpp"
#include "app/pipeline_status_strip.hpp"
#include "app/server_launcher.hpp"
#include "app/session_state.hpp"
#include "app/shortcut_help_dialog.hpp"
#include "app/task_tray_widget.hpp"
#include "net/api_client.hpp"
#include "core/command_palette.hpp"
#include "core/local_account.hpp"
#include "core/screen.h"
#include "core/settings_store.hpp"
#include "core/reminder_status.hpp"
#include "core/status_bar_model.hpp"
#include "core/theme.hpp"
#include "screens/server/server_core.hpp"
#include "ui/frame/inspector_drawer.hpp"
#include "ui/frame/workspace_accent_rail.hpp"
#include "ui/theme/theme_studio_widget.hpp"

namespace rp::dashboard {

class ApplicationSettingsDialog;
class BackgroundCanvas;

class MainWindow : public QMainWindow {
  Q_OBJECT

 public:
  enum class BannerMode {
    Hidden,
    Offline,
    Crashed,
    PortBusy,
  };

  MainWindow(ApiClient* api,
             SettingsStore* settings,
             ServerLauncher* launcher,
             std::string data_root,
             std::string repo_root,
             std::optional<NavigationRequest> initial_nav = std::nullopt,
             std::string screen_data_root = {},
             std::string account_layout_ini = {},
             QWidget* parent = nullptr);
  ~MainWindow() override;

  // Shows `who` in the window title and, when that account may open it,
  // unlocks References from the local catalog key.
  void set_local_operator(LocalAccountStore* store, const LocalAccount& who);

  // Registers (or replaces) an already-instantiated screen behind the Screen interface.
  // Screens remain alive inside the QStackedWidget across tab switches.
  void register_screen(std::unique_ptr<Screen> screen);

  // Registers a lazy screen factory: the nav entry appears immediately at zero
  // startup cost, and the Qt widget is created on first navigation or lookup.
  void register_screen_factory(ScreenDescriptor descriptor,
                               std::function<std::unique_ptr<Screen>()> factory);

  // Navigates to a screen by id (resolving legacy aliases) and passes params.
  bool navigate_to(const NavigationRequest& request);
  bool navigate_to(const std::string& uri_or_id);
  bool can_go_back() const;
  bool can_go_forward() const;
  bool navigate_back();
  bool navigate_forward();

  // Collapsible left navigation sidebar (Ctrl+B).
  bool is_sidebar_collapsed() const { return sidebar_collapsed_; }
  void set_sidebar_collapsed(bool collapsed);
  void toggle_sidebar() { set_sidebar_collapsed(!sidebar_collapsed_); }

  // The sidebar's desk (core/nav_desks.hpp): "review" to "crew", or "all" for every screen
  // under its group. A desk filters the sidebar; it opens no screen. Opening a screen the
  // desk does not list shows the first desk that lists it.
  const std::string& nav_desk() const { return nav_desk_; }
  void set_nav_desk(const std::string& desk);
  QComboBox* nav_desk_box() const { return desk_box_; }
  // Every sidebar item that opens a screen, top to bottom, in a desk or under the groups.
  std::vector<QTreeWidgetItem*> nav_screen_items() const;

  // Handles single-instance activation from a secondary launch: focuses the
  // window and opens `--video` or `--screen` if provided.
  void activate_from_external(const QString& video_path, const QString& screen_uri);

  std::string active_screen_id() const { return active_screen_id_; }
  const NavigationRequest& active_route() const { return active_route_; }
  QSplitter* main_splitter() const { return main_splitter_; }
  QWidget* sidebar_widget() const { return sidebar_; }
  QTreeWidget* nav_tree() const { return nav_tree_; }
  QLineEdit* nav_filter() const { return nav_filter_; }
  QPushButton* nav_back_button() const { return nav_back_btn_; }
  QPushButton* nav_forward_button() const { return nav_forward_btn_; }
  QPushButton* sidebar_toggle_button() const { return sidebar_toggle_btn_; }
  std::string selected_nav_screen_id() const;
  Screen* screen_by_id(const std::string& id) const;
  Screen* active_screen() const { return screen_by_id(active_screen_id_); }
  void set_nav_filter(const QString& query);
  int visible_nav_item_count() const;
  QString nav_item_text(const std::string& screen_id) const;

  void check_control_health();
  void refresh_tasks_unread();
  void set_tasks_unread_count(int unread);
  int tasks_unread_count() const { return tasks_unread_count_; }
  QString tasks_unread_error() const { return tasks_unread_error_; }
  // Floating open-tasks tray over every screen (collapsible).
  TaskTrayWidget* task_tray() const { return task_tray_; }
  // Global active /jobs/pipeline progress & cancel strip (#600).
  PipelineStatusStrip* pipeline_strip() const { return pipeline_strip_; }

  // Header layout inspection and extension points.
  QFrame* header_bar() const { return header_bar_; }
  QLabel* header_title_label() const { return header_title_; }
  QLabel* header_summary_label() const { return header_summary_; }
  // Reserved slot in the header bar for the MULTI-ACCOUNT who-am-I badge widget (brief 7).
  QWidget* header_account_slot() const { return header_account_slot_; }
  // Places (or replaces) the who-am-I badge widget inside the reserved header slot.
  // Passing nullptr clears and hides the slot.
  void set_header_account_badge(QWidget* badge);

  void apply_theme(const std::string& theme_id, bool persist = true);
  // Applies `options`; with `persist` it also writes them to the preference rows (or, with no
  // SettingsStore, to layout.ini).
  void apply_theme_options(const ThemeOptions& options, bool persist = true);
  // Shows draft options without storing them (Application Settings preview);
  // revert_theme_preview() goes back to what the preferences hold.
  void preview_theme_options(const ThemeOptions& options);
  void revert_theme_preview();
  // While a batch is open, preference changes are collected and applied once at the end.
  void begin_settings_batch();
  void end_settings_batch();
  BackgroundCanvas* background_canvas() const { return background_canvas_; }
  // The one notice shown when the background image file cannot be read (empty when fine).
  QString background_notice() const { return background_notice_; }
  // The keys bound to a global action (ui.shortcuts.<id>), in order.
  QList<QKeySequence> shortcut_keys(const std::string& action_id) const;
  // Starts a new dashboard process once this one has closed.
  void request_relaunch();
  bool relaunch_requested() const { return relaunch_requested_; }
  const std::string& data_root() const { return data_root_; }
  // Review's thumbnail cache: where its disk copies live, and a clear of both levels (the
  // in-memory thumbnails of every open Review screen and the PNGs on disk). Returns the
  // number of disk files removed. Thumbnails reload as Review is browsed.
  std::string review_thumbnail_dir() const;
  int clear_thumbnail_caches();
  ApplicationSettingsDialog* open_application_settings();
  std::string current_theme() const { return current_theme_; }
  ThemeOptions current_theme_options() const { return theme_options_; }
  void set_font_scale(double scale, bool persist = true);
  void step_font_scale_by(int delta_steps);
  double font_scale() const { return font_scale_; }

  // Questions badge, live notification, and one-click jump (SWARM-GEMINI-AA-UI-2 / R3).
  void set_questions_waiting_count(int count,
                                   const QString& newest_id = {},
                                   const QString& newest_title = {},
                                   const QString& newest_from = {},
                                   int64_t oldest_age_minutes = -1);
  int questions_waiting_count() const { return questions_waiting_count_; }
  int64_t oldest_waiting_question_age_minutes() const {
    return oldest_waiting_question_age_minutes_;
  }
  void open_next_waiting_question();
  void open_timeline_drawer(const QString& focus_id,
                            const QString& title,
                            const QString& summary,
                            const QString& provenance_tag);

  // Hybrid Option B chrome: 4px workspace accent rail + docked right inspector drawer.
  ui::WorkspaceAccentRail* workspace_rail() const { return workspace_rail_; }
  ui::InspectorDrawer* inspector_drawer() const { return inspector_drawer_; }
  ui::ThemeStudioWidget* theme_studio() const { return theme_studio_; }
  QPushButton* questions_header_button() const { return questions_header_btn_; }

  // Persistent status bar & job completion/failure notifications (Lane 28).
  void refresh_status_bar();
  void ingest_status_payloads(const std::string& gpu_json,
                              const std::string& jobs_json,
                              const std::string& bus_json);
  void push_notification(const JobNotification& note);
  void dismiss_notification();
  bool notification_visible() const;
  QString notification_text() const;
  QString status_gpu_pill_text() const;
  QString status_jobs_pill_text() const;
  QString status_bus_pill_text() const;

  // Walk registered screens. `delta` is +1 (next) or -1 (previous); wraps.
  void cycle_screen(int delta);

  // #250: Ctrl+K command palette & F1 shortcut help overlay across all screens.
  CommandPaletteDialog* open_command_palette();
  CommandPaletteDialog* active_command_palette() const { return palette_dialog_.data(); }
  ShortcutHelpDialog* open_shortcut_help();
  ShortcutHelpDialog* active_shortcut_help() const { return shortcut_help_dialog_.data(); }
  void refresh_active_screen();
  void focus_nav_filter();
  void reset_layout();
  void save_layout_state();
  std::vector<PaletteEntry> collect_palette_entries(
      std::vector<std::function<void()>>* action_callbacks = nullptr) const;
  std::vector<ShortcutGroup> collect_shortcut_groups() const;

  bool is_control_online() const { return control_online_; }
  bool is_offline_banner_visible() const;
  BannerMode banner_mode() const { return banner_mode_; }
  QString offline_banner_text() const;
  QString start_server_button_text() const;
  QString health_pill_text() const;

  static QIcon make_app_icon();

 signals:
  void first_painted();

 protected:
  void closeEvent(QCloseEvent* event) override;
  void paintEvent(QPaintEvent* event) override;
  void keyPressEvent(QKeyEvent* event) override;
  bool eventFilter(QObject* watched, QEvent* event) override;
  void changeEvent(QEvent* event) override;

 private:
  friend class ApplicationSettingsDialog;

  struct LazyFactory {
    ScreenDescriptor descriptor;
    std::function<std::unique_ptr<Screen>()> create;
  };

  void build_ui();
  void register_default_screens();
  Screen* ensure_screen_materialized(const std::string& resolved_id) const;
  ScreenDescriptor descriptor_for_id(const std::string& id) const;
  void rebuild_nav_tree(const QString& query);
  void sync_nav_selection(const std::string& screen_id);
  void update_nav_history_buttons();
  void apply_sidebar_collapsed(bool collapsed, bool persist);
  QComboBox* build_desk_box(QWidget* parent);
  void apply_nav_desk(const std::string& desk, bool persist);
  void fill_desk_tree();
  void announce_nav_desk();
  std::vector<std::string> folded_nav_groups() const;
  void fold_nav_groups();
  void size_desk_rule();
  bool handle_escape_for_widget(QWidget* target);
  void update_tasks_nav_badge();
  void update_questions_nav_badge();
  void update_checkout_title();
  void refresh_worktrees();
  void refresh_run_history();
  void update_offline_banner(BannerMode mode, const QString& detail);
  void restore_window_geometry();
  void refresh_local_access();
  bool may_use_private_routes() const;
  void wire_account_settings(Screen* screen);
  void apply_setting_change(const std::string& key, const std::string& value);
  void apply_settings_from_store();
  bool apply_background(const ThemeOptions& options);
  void bind_global_shortcut(const char* action_id, std::function<void()> handler);
  void apply_shortcut_bindings();
  void migrate_layout_theme();
  void wire_catalog_screen(Screen* screen);
  void save_window_geometry();
  void init_session_restore();
  void restore_startup_navigation(const std::optional<NavigationRequest>& initial_nav);
  void save_shutdown_session();
  std::filesystem::path session_file_path() const;
  bool should_restore_screen_on_open(std::string_view screen_id) const;
  void apply_saved_screen_session(const std::string& screen_id, Screen* screen) const;
  void place_task_tray();
  void place_toast_overlay();
  void update_status_bar_pills();
  ScreenContext make_context() const;

  QFileSystemWatcher* account_watcher_ = nullptr;
  LocalAccountStore* local_accounts_ = nullptr;
  LocalAccount local_operator_{};
  bool has_local_operator_ = false;
  ApiClient* api_ = nullptr;
  SettingsStore* settings_ = nullptr;
  ServerLauncher* launcher_ = nullptr;
  // Qt-free control surface handed to the Server screen (lane 29).
  std::shared_ptr<server::ServerControl> server_control_;
  std::string data_root_;         // the dashboard's own data root (settings, layouts, accounts)
  std::string screen_data_root_;  // ScreenContext::data_root for the art screens; empty = data_root_
  std::string account_layout_ini_;
  std::string repo_root_;
  std::string current_theme_ = kDefaultThemeId;
  ThemeOptions theme_options_{};
  BackgroundCanvas* background_canvas_ = nullptr;
  QString background_notice_;
  std::string background_notice_path_;
  struct GlobalShortcut {
    std::function<void()> handler;
    std::vector<QShortcut*> shortcuts;
  };
  std::map<std::string, GlobalShortcut> global_shortcuts_;
  int settings_batch_depth_ = 0;
  bool settings_batch_pending_ = false;
  bool relaunch_requested_ = false;
  int screen_default_provider_ = 0;
  int screen_restore_predicate_token_ = 0;
  std::optional<AppSessionSnapshot> loaded_session_;
  mutable std::set<std::string> materialized_this_run_;
  mutable std::set<std::string> materializing_screens_;
  double font_scale_ = 1.0;

  std::vector<std::string> screen_order_;
  mutable std::map<std::string, LazyFactory> screen_factories_;
  mutable std::map<std::string, std::unique_ptr<Screen>> screens_;
  bool defer_nav_rebuild_ = false;
  std::string active_screen_id_;
  NavigationRequest active_route_;
  std::vector<NavigationRequest> nav_history_;
  int nav_history_index_ = -1;
  bool navigating_history_ = false;
  bool sidebar_collapsed_ = false;
  int last_sidebar_width_ = 240;
  std::string nav_desk_ = "all";
  QComboBox* desk_box_ = nullptr;
  // The groups folded on All Screens, kept while a desk or a search shows another list.
  std::vector<std::string> folded_groups_;
  bool plain_groups_showing_ = false;
  bool restoring_startup_ = false;  // reopening where the person was is not a jump of theirs

  // Tracks online state and avoids duplicate screen re-activation / overlapping polls.
  bool control_online_ = false;
  bool reactivated_online_ = false;
  bool health_check_in_flight_ = false;
  bool sign_in_required_ = false;  // what the last health check found
  bool tasks_unread_in_flight_ = false;
  bool first_painted_ = false;
  int tasks_unread_count_ = 0;
  QString tasks_unread_error_;
  int questions_waiting_count_ = 0;
  QString newest_question_id_;
  QString last_notified_question_id_;
  BannerMode banner_mode_ = BannerMode::Hidden;
  QTimer* health_timer_ = nullptr;

  QSplitter* main_splitter_ = nullptr;
  QWidget* sidebar_ = nullptr;
  QLineEdit* nav_filter_ = nullptr;
  QTreeWidget* nav_tree_ = nullptr;
  QComboBox* theme_box_ = nullptr;
  QFrame* header_bar_ = nullptr;
  QWidget* header_account_slot_ = nullptr;
  QHBoxLayout* header_account_slot_layout_ = nullptr;
  QPushButton* sidebar_toggle_btn_ = nullptr;
  QPushButton* nav_back_btn_ = nullptr;
  QPushButton* nav_forward_btn_ = nullptr;
  QLabel* header_title_ = nullptr;
  QLabel* header_summary_ = nullptr;
  QLabel* health_pill_ = nullptr;
  QPushButton* palette_btn_ = nullptr;
  QPushButton* check_dashboard_btn_ = nullptr;
  QPushButton* questions_header_btn_ = nullptr;
  QPushButton* inspector_toggle_btn_ = nullptr;
  ui::WorkspaceAccentRail* workspace_rail_ = nullptr;
  ui::InspectorDrawer* inspector_drawer_ = nullptr;
  ui::ThemeStudioWidget* theme_studio_ = nullptr;
  QLabel* timeline_drawer_title_ = nullptr;
  QLabel* timeline_drawer_provenance_ = nullptr;
  QLabel* timeline_drawer_summary_ = nullptr;
  QString timeline_drawer_focus_id_;
  int64_t oldest_waiting_question_age_minutes_ = -1;
  QFrame* offline_banner_ = nullptr;
  QLabel* offline_banner_label_ = nullptr;
  QPushButton* start_server_btn_ = nullptr;
  QPushButton* retry_now_btn_ = nullptr;
  QStackedWidget* stack_ = nullptr;
  QLabel* footer_status_ = nullptr;
  TaskTrayWidget* task_tray_ = nullptr;

  // Lane 28: Persistent status bar, font scale controls & job toast overlay.
  StatusBarState status_bar_state_;
  JobNotificationTracker job_notifier_;
  QHBoxLayout* pin_strip_ = nullptr;
  QWidget* pinned_runs_ = nullptr;
  std::vector<JobNotification> recent_jobs_;
  QStringList pinned_ids_;
  QHash<QString, QString> job_names_;
  QTimer* outside_batch_ = nullptr;
  int outside_count_ = 0;
  void refresh_pins();
  void record_notifications(const std::vector<JobNotification>& notes);
  void open_record(const QString& id);
  void populate_jobs_menu();
  QString toast_job_;
  QTimer* status_bar_timer_ = nullptr;
  PipelineStatusStrip* pipeline_strip_ = nullptr;
  QFrame* persistent_status_bar_ = nullptr;
  QPushButton* status_server_pill_ = nullptr;
  QPushButton* status_gpu_pill_ = nullptr;
  QPushButton* status_jobs_pill_ = nullptr;
  QPushButton* run_history_btn_ = nullptr;
  QString write_target_;
  QElapsedTimer worktree_refresh_;
  std::string worktree_origin_;
  int worktree_generation_ = 0;
  int history_generation_ = 0;
  QPushButton* status_bus_pill_ = nullptr;
  QPushButton* status_reminders_pill_ = nullptr;
  ReminderStatus reminder_status_;
  QPushButton* font_dec_btn_ = nullptr;
  QPushButton* font_pct_btn_ = nullptr;
  QPushButton* font_inc_btn_ = nullptr;

  QFrame* toast_overlay_ = nullptr;
  QLabel* toast_title_label_ = nullptr;
  QLabel* toast_detail_label_ = nullptr;
  QPushButton* toast_open_btn_ = nullptr;
  QTimer* toast_timer_ = nullptr;
  std::string toast_target_screen_;

  QPointer<CommandPaletteDialog> palette_dialog_;
  QPointer<ShortcutHelpDialog> shortcut_help_dialog_;
};

}  // namespace rp::dashboard
