#pragma once

// Native Qt 6 "Agent Traces" tab inside Command Telemetry (AGENT-TELEMETRY-V1).
// Strictly read-only: queries /api/telemetry/agent-traces/* with `this` as the
// ApiClient request owner, uses semantic theme tokens from ui/theme/theme_colors.hpp
// (zero literal colours/spacing/font-sizes), and degrades gracefully when agent_traces.db
// does not exist yet.

#include <QComboBox>
#include <QLabel>
#include <QLineEdit>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QTableWidget>
#include <QWidget>

#include <string>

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
  void load_session_events(const std::string& session_id);
  void load_compare();
  void set_snapshot(const AgentTracesSnapshot& snapshot);
  const AgentTracesSnapshot& snapshot() const { return snapshot_; }
  bool has_loaded() const { return snapshot_.loaded; }
  std::string csv_for(const std::string& section = "sessions") const;

  // Test & inspection accessors.
  QLabel* status_banner() const { return status_banner_; }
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

 private:
  void build_ui();
  AgentTracesFilter current_filter() const;
  void refresh_agent_combos();
  void update_compare_inputs();
  void render();
  void render_banner();
  void render_sessions();
  void render_timeline();
  void render_hotspots();
  void render_compare();
  void update_step_detail();
  void export_csv_dialog();

  ApiClient* api_ = nullptr;
  AgentTracesSnapshot snapshot_{};
  QString transport_error_;

  QLabel* status_banner_ = nullptr;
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
