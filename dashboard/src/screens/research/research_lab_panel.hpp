#pragma once

// Research screen, "Lab" tab: Second-Mind Research Lab (environment probes,
// ADR-001 claim lint, goals, and agent-proposed directions) against /ca/lab.

#include <QWidget>

#include <string>
#include <vector>

#include "research_lab_core.hpp"

class QLabel;
class QLineEdit;
class QListWidget;
class QPlainTextEdit;
class QPushButton;
class QSplitter;

namespace rp::dashboard::research {

class ResearchClient;

class LabPanel : public QWidget {
  Q_OBJECT

 public:
  explicit LabPanel(ResearchClient* client, QWidget* parent = nullptr);

  void reload();
  void focus_goal_title();

  const LabStatus& status() const { return status_; }
  const std::vector<LabClaimReport>& claims() const { return claims_; }
  const std::vector<LabGoal>& goals() const { return goals_; }
  const std::vector<LabProposal>& proposals() const { return proposals_; }
  const std::vector<LabImportedRun>& runs() const { return runs_; }
  std::string selected_goal_id() const { return selected_goal_id_; }
  bool select_goal(const QString& id);

 signals:
  void status_message(const QString& text);

 private:
  void build_ui();
  void load_status();
  void load_claims();
  void load_goals();
  void load_proposals(const std::string& goal_id);
  void load_runs();
  void render_status();
  void render_claims();
  void render_goals();
  void render_proposals();
  void render_runs();
  void submit_goal();
  void submit_propose();
  void submit_import_run();

  ResearchClient* client_ = nullptr;
  LabStatus status_;
  std::vector<LabClaimReport> claims_;
  std::vector<LabGoal> goals_;
  std::vector<LabProposal> proposals_;
  std::vector<LabImportedRun> runs_;
  std::string selected_goal_id_;
  bool updating_ = false;

  QLabel* status_heading_ = nullptr;
  QListWidget* checks_list_ = nullptr;
  QListWidget* claims_list_ = nullptr;
  QListWidget* goals_list_ = nullptr;
  QListWidget* proposals_list_ = nullptr;
  QListWidget* runs_list_ = nullptr;
  QLineEdit* goal_title_ = nullptr;
  QPlainTextEdit* goal_body_ = nullptr;
  QLineEdit* import_path_ = nullptr;
  QPushButton* propose_btn_ = nullptr;
  QPushButton* import_btn_ = nullptr;
  QLabel* claims_meta_ = nullptr;
  QLabel* proposals_meta_ = nullptr;
};

}  // namespace rp::dashboard::research
