#pragma once

// Native Qt 6 "Agent Traces" tab inside Command Telemetry (AGENT-TELEMETRY-V1).
// Strictly read-only: queries /api/telemetry/agent-traces/* with `this` as the
// ApiClient request owner, uses semantic theme tokens from ui/theme/theme_colors.hpp
// (zero literal colours/spacing/font-sizes), and degrades gracefully when agent_traces.db
// does not exist yet.

#include <QCache>
#include <QComboBox>
#include <QFrame>
#include <QHBoxLayout>
#include <QImage>
#include <QLabel>
#include <QLineEdit>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QScrollArea>
#include <QSplitter>
#include <QTableWidget>
#include <QWidget>

#include <set>
#include <string>
#include <vector>

#include "agent_traces_classroom.hpp"
#include "agent_traces_model.hpp"

namespace rp::dashboard {
class ApiClient;
}

namespace rp::dashboard::telemetry {

class AgentTracesTab : public QWidget {
  Q_OBJECT

 public:
  explicit AgentTracesTab(QWidget* parent = nullptr);

  void set_api(ApiClient* api);
  void reload();
  void reload_watch_sessions();
  void load_session_events(const std::string& session_id);
  void load_classroom_last_events();
  void load_sessions_page(const AgentTracesFilter& filter, int limit, int offset, int gen,
                          bool replace, bool load_selected_events);
  void load_compare();
  void set_snapshot(const AgentTracesSnapshot& snapshot);
  const AgentTracesSnapshot& snapshot() const { return snapshot_; }
  bool has_loaded() const { return snapshot_.loaded; }
  std::string csv_for(const std::string& section = "sessions") const;

  // v1.1 polish: agent pinning, focus jump, and inline artifact preview.
  void set_pinned_agents(const std::vector<std::string>& agents, bool persist = true);
  void toggle_pin_agent(const std::string& agent);
  const std::vector<std::string>& pinned_agents() const { return pinned_agents_; }
  std::vector<PinnedWatchTile> watch_tiles() const;
  void focus_agent_session(const std::string& agent, const std::string& session_id);
  void open_artifact_preview(const TraceArtifactRef& artifact);
  void open_artifact_preview_path(const std::string& path, const std::string& verdict = {});

  void set_classroom_mode(bool on);
  bool classroom_mode() const { return classroom_mode_; }
  void set_classroom_now_unix(int64_t now_unix);
  ClassroomView* classroom_view() const { return classroom_view_; }
  int classroom_desk_count() const;

  // Test & inspection accessors.
  QLabel* status_banner() const { return status_banner_; }
  QWidget* agent_tiles_strip() const { return agent_tiles_strip_; }
  QWidget* artifacts_strip() const { return artifacts_strip_; }
  int rendered_artifact_cards() const { return rendered_artifact_cards_; }
  int rendered_agent_tiles() const { return rendered_agent_tiles_; }
  QComboBox* agent_combo() const { return agent_combo_; }
  QComboBox* severity_combo() const { return severity_combo_; }
  QLineEdit* worktree_edit() const { return worktree_edit_; }
  QLineEdit* branch_edit() const { return branch_edit_; }
  QLineEdit* since_edit() const { return since_edit_; }
  QPushButton* apply_button() const { return apply_btn_; }
  QTableWidget* sessions_table() const { return sessions_table_; }
  QTableWidget* timeline_table() const { return timeline_table_; }
  QPlainTextEdit* step_detail() const { return step_detail_; }
  QTableWidget* hotspots_table() const { return hotspots_table_; }
  QComboBox* compare_mode_combo() const { return compare_mode_combo_; }
  QComboBox* compare_a_combo() const { return compare_a_combo_; }
  QComboBox* compare_b_combo() const { return compare_b_combo_; }
  QLineEdit* cutoff_edit() const { return cutoff_edit_; }
  QLabel* compare_summary() const { return compare_summary_; }
  QTableWidget* compare_table() const { return compare_table_; }

 signals:
  void watch_tiles_updated(const std::vector<PinnedWatchTile>& tiles);
  void quick_open_navigation_requested(const rp::dashboard::NavigationRequest& nav);

 private:
  void build_ui();
  AgentTracesFilter current_filter() const;
  void refresh_agent_combos();
  void update_compare_inputs();
  void render();
  void render_banner();
  void render_agent_tiles();
  void render_classroom();
  void render_sessions();
  void render_timeline();
  void render_artifacts_for_selection();
  void request_artifact_image(const TraceArtifactRef& artifact, QPushButton* thumb_btn);
  void render_hotspots();
  void render_compare();
  void update_step_detail();
  void export_csv_dialog();
  void load_pinned_agents();
  void finish_sessions_load(bool load_selected_events);
  void fetch_classroom_session_events(const std::string& session_id, int64_t event_count,
                                      int offset = -1);

  ApiClient* api_ = nullptr;
  AgentTracesSnapshot snapshot_{};
  int sessions_load_gen_ = 0;
  QString transport_error_;
  std::vector<std::string> pinned_agents_;
  QCache<QString, QImage> image_cache_{32};
  std::set<QString> inflight_images_;
  int rendered_agent_tiles_ = 0;
  int rendered_artifact_cards_ = 0;

  QLabel* status_banner_ = nullptr;
  QWidget* agent_tiles_strip_ = nullptr;
  QHBoxLayout* agent_tiles_layout_ = nullptr;
  QSplitter* main_split_ = nullptr;
  ClassroomView* classroom_view_ = nullptr;
  bool classroom_mode_ = false;
  int64_t classroom_now_unix_ = 0;
  QComboBox* agent_combo_ = nullptr;
  QComboBox* severity_combo_ = nullptr;
  QLineEdit* worktree_edit_ = nullptr;
  QLineEdit* branch_edit_ = nullptr;
  QLineEdit* since_edit_ = nullptr;
  QPushButton* apply_btn_ = nullptr;
  QPushButton* export_csv_btn_ = nullptr;

  QTableWidget* sessions_table_ = nullptr;
  QTableWidget* timeline_table_ = nullptr;
  QPlainTextEdit* step_detail_ = nullptr;
  QScrollArea* artifacts_scroll_ = nullptr;
  QWidget* artifacts_strip_ = nullptr;
  QHBoxLayout* artifacts_layout_ = nullptr;
  QLabel* artifacts_empty_ = nullptr;
  QTableWidget* hotspots_table_ = nullptr;

  QComboBox* compare_mode_combo_ = nullptr;
  QComboBox* compare_a_combo_ = nullptr;
  QComboBox* compare_b_combo_ = nullptr;
  QLineEdit* cutoff_edit_ = nullptr;
  QPushButton* compare_btn_ = nullptr;
  QLabel* compare_summary_ = nullptr;
  QTableWidget* compare_table_ = nullptr;
};

}  // namespace rp::dashboard::telemetry
