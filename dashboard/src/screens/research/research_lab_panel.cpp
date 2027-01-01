#include "research_lab_panel.hpp"

#include <QColor>
#include <QFont>
#include <QFormLayout>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QSplitter>
#include <QVBoxLayout>

#include "research_net.hpp"
#include "ui/theme/theme_colors.hpp"
#include "ui/theme/theme_metrics.hpp"

namespace rp::dashboard::research {

namespace {

QString qs(const std::string& s) { return QString::fromStdString(s); }

}  // namespace

LabPanel::LabPanel(ResearchClient* client, QWidget* parent) : QWidget(parent), client_(client) {
  setObjectName("researchLabPanel");
  build_ui();
}

void LabPanel::build_ui() {
  auto* root = new QVBoxLayout(this);
  ui::theme_gaps(this, root, "space_sm", {"0"});

  auto* header = new QHBoxLayout();
  auto* title = new QLabel(tr("Research Lab"), this);
  QFont tf = title->font();
  tf.setBold(true);
  tf.setPointSize(tf.pointSize() + 2);
  title->setFont(tf);
  header->addWidget(title);
  header->addStretch(1);
  auto* refresh = new QPushButton(tr("Check again"), this);
  refresh->setObjectName("researchLabCheckAgain");
  connect(refresh, &QPushButton::clicked, this, &LabPanel::reload);
  header->addWidget(refresh);
  root->addLayout(header);

  auto* hint = new QLabel(
      tr("Agents propose research directions toward a goal and what to learn next. "
         "Claim records follow ADR-001: a run may only write empirical evidence."),
      this);
  hint->setWordWrap(true);
  ui::set_label_tone(hint, "muted");
  root->addWidget(hint);

  auto* split = new QSplitter(Qt::Horizontal, this);
  root->addWidget(split, 1);

  auto* left = new QWidget(split);
  auto* left_layout = new QVBoxLayout(left);
  left_layout->setContentsMargins(0, 0, 0, 0);
  status_heading_ = new QLabel(tr("What this machine has"), left);
  status_heading_->setStyleSheet("font-weight: bold;");
  left_layout->addWidget(status_heading_);
  checks_list_ = new QListWidget(left);
  checks_list_->setObjectName("researchLabChecks");
  left_layout->addWidget(checks_list_, 1);

  claims_meta_ = new QLabel(tr("Claim records"), left);
  claims_meta_->setStyleSheet("font-weight: bold;");
  left_layout->addWidget(claims_meta_);
  claims_list_ = new QListWidget(left);
  claims_list_->setObjectName("researchLabClaims");
  claims_list_->setWordWrap(true);
  left_layout->addWidget(claims_list_, 2);

  auto* right = new QWidget(split);
  auto* right_layout = new QVBoxLayout(right);
  ui::theme_gaps(right, right_layout, nullptr, {"space_xs", "0", "0", "0"});

  auto* goals_box = new QGroupBox(tr("Goals"), right);
  auto* goals_layout = new QVBoxLayout(goals_box);
  goals_list_ = new QListWidget(goals_box);
  goals_list_->setObjectName("researchLabGoals");
  goals_layout->addWidget(goals_list_, 1);
  connect(goals_list_, &QListWidget::currentRowChanged, this, [this](int row) {
    if (updating_ || row < 0) return;
    auto* item = goals_list_->item(row);
    if (!item) return;
    selected_goal_id_ = item->data(Qt::UserRole).toString().toStdString();
    load_proposals(selected_goal_id_);
  });

  auto* form = new QFormLayout();
  goal_title_ = new QLineEdit(goals_box);
  goal_title_->setObjectName("researchLabGoalTitle");
  goal_title_->setPlaceholderText(tr("New goal title"));
  goal_body_ = new QPlainTextEdit(goals_box);
  goal_body_->setObjectName("researchLabGoalBody");
  goal_body_->setPlaceholderText(tr("What should the agents drive toward?"));
  goal_body_->setFixedHeight(72);
  form->addRow(tr("Title"), goal_title_);
  form->addRow(tr("Body"), goal_body_);
  goals_layout->addLayout(form);
  auto* add = new QPushButton(tr("Add goal"), goals_box);
  add->setObjectName("researchLabAddGoal");
  connect(add, &QPushButton::clicked, this, &LabPanel::submit_goal);
  goals_layout->addWidget(add, 0, Qt::AlignLeft);
  right_layout->addWidget(goals_box, 1);

  auto* prop_box = new QGroupBox(tr("Directions and what to learn next"), right);
  auto* prop_layout = new QVBoxLayout(prop_box);
  proposals_meta_ = new QLabel(tr("Select a goal."), prop_box);
  ui::set_label_tone(proposals_meta_, "muted");
  proposals_meta_->setWordWrap(true);
  prop_layout->addWidget(proposals_meta_);
  proposals_list_ = new QListWidget(prop_box);
  proposals_list_->setObjectName("researchLabProposals");
  proposals_list_->setWordWrap(true);
  prop_layout->addWidget(proposals_list_, 1);
  propose_btn_ = new QPushButton(tr("Propose directions"), prop_box);
  propose_btn_->setObjectName("researchLabPropose");
  propose_btn_->setEnabled(false);
  connect(propose_btn_, &QPushButton::clicked, this, &LabPanel::submit_propose);
  prop_layout->addWidget(propose_btn_, 0, Qt::AlignLeft);
  right_layout->addWidget(prop_box, 1);

  auto* runs_box = new QGroupBox(tr("WSmart-Route runs"), right);
  auto* runs_layout = new QVBoxLayout(runs_box);
  runs_list_ = new QListWidget(runs_box);
  runs_list_->setObjectName("researchLabRuns");
  runs_list_->setWordWrap(true);
  runs_layout->addWidget(runs_list_, 1);
  auto* import_row = new QHBoxLayout();
  import_path_ = new QLineEdit(runs_box);
  import_path_->setObjectName("researchLabImportPath");
  import_path_->setPlaceholderText(tr("Archived run bundle or manifest path"));
  import_row->addWidget(import_path_, 1);
  import_btn_ = new QPushButton(tr("Import run"), runs_box);
  import_btn_->setObjectName("researchLabImportRun");
  connect(import_btn_, &QPushButton::clicked, this, &LabPanel::submit_import_run);
  import_row->addWidget(import_btn_);
  runs_layout->addLayout(import_row);
  right_layout->addWidget(runs_box, 1);

  split->setStretchFactor(0, 1);
  split->setStretchFactor(1, 1);
}

void LabPanel::reload() {
  load_status();
  load_claims();
  load_goals();
  load_runs();
}

void LabPanel::focus_goal_title() {
  goal_title_->setFocus();
}

bool LabPanel::select_goal(const QString& id) {
  for (int i = 0; i < goals_list_->count(); ++i) {
    if (goals_list_->item(i)->data(Qt::UserRole).toString() == id) {
      goals_list_->setCurrentRow(i);
      return true;
    }
  }
  return false;
}

void LabPanel::load_status() {
  client_->get("/ca/lab/status", this, [this](const HttpResult& r) {
    if (!r.ok) {
      emit status_message(r.error.isEmpty() ? tr("Lab status failed") : r.error);
      return;
    }
    std::string err;
    if (!parse_lab_status_json(r.body_str(), status_, &err)) {
      emit status_message(qs(err));
      return;
    }
    render_status();
  });
}

void LabPanel::load_claims() {
  client_->get("/ca/lab/claims", this, [this](const HttpResult& r) {
    if (!r.ok) {
      emit status_message(r.error.isEmpty() ? tr("Lab claims failed") : r.error);
      return;
    }
    std::string err;
    if (!parse_lab_claims_json(r.body_str(), claims_, &err)) {
      emit status_message(qs(err));
      return;
    }
    render_claims();
  });
}

void LabPanel::load_goals() {
  client_->get("/ca/lab/goals", this, [this](const HttpResult& r) {
    if (!r.ok) {
      emit status_message(r.error.isEmpty() ? tr("Lab goals failed") : r.error);
      return;
    }
    std::string err;
    if (!parse_lab_goals_json(r.body_str(), goals_, &err)) {
      emit status_message(qs(err));
      return;
    }
    render_goals();
    if (!selected_goal_id_.empty()) load_proposals(selected_goal_id_);
  });
}

void LabPanel::load_proposals(const std::string& goal_id) {
  if (goal_id.empty()) return;
  const QString path = QStringLiteral("/ca/lab/goals/%1/proposals").arg(qs(goal_id));
  client_->get(path, this, [this, goal_id](const HttpResult& r) {
    if (!r.ok) {
      emit status_message(r.error.isEmpty() ? tr("Lab proposals failed") : r.error);
      return;
    }
    std::string err;
    if (!parse_lab_proposals_json(r.body_str(), proposals_, &err)) {
      emit status_message(qs(err));
      return;
    }
    render_proposals();
  });
}

void LabPanel::render_status() {
  checks_list_->clear();
  const int missing = lab_missing_count(status_);
  status_heading_->setText(tr("What this machine has (%1 missing)").arg(missing));
  for (const auto& check : status_.checks) {
    auto* item = new QListWidgetItem(
        QStringLiteral("%1 %2: %3 — needed for %4")
            .arg(check.available ? tr("Available") : tr("Missing"), qs(check.label), qs(check.detail),
                 qs(check.needed_for)),
        checks_list_);
    ui::set_item_tone(checks_list_, item, check.available ? "ok" : "error");
  }
}

void LabPanel::render_claims() {
  claims_list_->clear();
  const int failing = lab_failing_claims(claims_);
  claims_meta_->setText(tr("Claim records (%1, %2 failing the rules)")
                            .arg(claims_.size())
                            .arg(failing));
  if (claims_.empty()) {
    claims_list_->addItem(
        tr("No #Claim notes yet. Tag a note #Claim and give its frontmatter the four fields "
           "empirical, formal, faithfulness and review."));
    return;
  }
  for (const auto& report : claims_) {
    QString line = QStringLiteral("%1  %2\n%3 · empirical: %4 · formal: %5 · faithfulness: %6 · review: %7")
                       .arg(qs(report.title), lab_verdict_label(report.verdict), qs(report.path),
                            qs(report.record.empirical), qs(report.record.formal),
                            qs(report.record.faithfulness), qs(report.record.review));
    for (const auto& finding : report.findings) {
      line += QStringLiteral("\n  %1 %2 %3").arg(qs(finding.severity), qs(finding.code), qs(finding.message));
    }
    auto* item = new QListWidgetItem(line, claims_list_);
    ui::set_item_tone(claims_list_, item, lab_verdict_token(report.verdict));
  }
}

void LabPanel::render_goals() {
  updating_ = true;
  goals_list_->clear();
  int selected = -1;
  for (int i = 0; i < static_cast<int>(goals_.size()); ++i) {
    const auto& goal = goals_[static_cast<size_t>(i)];
    auto* item = new QListWidgetItem(QStringLiteral("%1 (%2)").arg(qs(goal.title), qs(goal.status)), goals_list_);
    item->setData(Qt::UserRole, qs(goal.id));
    item->setToolTip(qs(goal.body));
    if (goal.id == selected_goal_id_) selected = i;
  }
  if (selected >= 0) goals_list_->setCurrentRow(selected);
  updating_ = false;
  propose_btn_->setEnabled(!selected_goal_id_.empty());
}

void LabPanel::render_proposals() {
  proposals_list_->clear();
  if (selected_goal_id_.empty()) {
    proposals_meta_->setText(tr("Select a goal."));
    propose_btn_->setEnabled(false);
    return;
  }
  propose_btn_->setEnabled(true);
  if (proposals_.empty()) {
    proposals_meta_->setText(tr("No directions yet. Propose directions to ask the Lab heuristic "
                                "(and the orchestrator, when a config is posted)."));
    return;
  }
  proposals_meta_->setText(tr("%1 direction(s) toward this goal.").arg(proposals_.size()));
  for (const auto& p : proposals_) {
    QString line = QStringLiteral("%1\n%2").arg(qs(p.title), qs(p.rationale));
    if (!p.learn_next.empty()) {
      line += tr("\nLearn next: ");
      for (size_t i = 0; i < p.learn_next.size(); ++i) {
        if (i) line += QStringLiteral("; ");
        line += qs(p.learn_next[i]);
      }
    }
    if (!p.source.empty()) line += QStringLiteral("\n[%1]").arg(qs(p.source));
    proposals_list_->addItem(line);
  }
}

void LabPanel::submit_goal() {
  std::string body;
  std::string err;
  const std::string title = goal_title_->text().trimmed().toStdString();
  if (!lab_goal_create_body(title, goal_body_->toPlainText().toStdString(), body, &err)) {
    emit status_message(qs(err));
    return;
  }
  client_->post("/ca/lab/goals", body, this, [this](const HttpResult& r) {
    if (!r.ok) {
      emit status_message(r.error.isEmpty() ? tr("Could not create the goal") : r.error);
      return;
    }
    LabGoal goal;
    std::string parse_err;
    if (parse_lab_goal_json(r.body_str(), goal, &parse_err)) selected_goal_id_ = goal.id;
    goal_title_->clear();
    goal_body_->clear();
    load_goals();
    emit status_message(tr("Lab: goal saved"));
  });
}

void LabPanel::submit_propose() {
  if (selected_goal_id_.empty()) return;
  const QString path = QStringLiteral("/ca/lab/goals/%1/propose").arg(qs(selected_goal_id_));
  emit status_message(tr("Lab: proposing directions…"));
  client_->post(path, "{}", this, [this](const HttpResult& r) {
    if (!r.ok) {
      emit status_message(r.error.isEmpty() ? tr("Propose failed") : r.error);
      return;
    }
    load_proposals(selected_goal_id_);
    emit status_message(tr("Lab: directions stored"));
  });
}

void LabPanel::load_runs() {
  client_->get("/ca/lab/runs", this, [this](const HttpResult& r) {
    if (!r.ok) return;
    std::string err;
    if (!parse_lab_runs_json(r.body_str(), runs_, &err)) {
      emit status_message(qs(err));
      return;
    }
    render_runs();
  });
}

void LabPanel::render_runs() {
  if (!runs_list_) return;
  runs_list_->clear();
  if (runs_.empty()) {
    runs_list_->addItem(tr("No WSmart-Route runs imported yet."));
    return;
  }
  for (const auto& run : runs_) {
    const QString badge = run.exploration_mode ? tr("exploration / non-golden")
                          : run.golden_eligible ? tr("golden-eligible")
                                                : tr("non-golden");
    QString line = QStringLiteral("%1 · %2 · %3")
                       .arg(qs(run.run_id), qs(run.problem), badge);
    if (!run.metrics_sha256.empty()) {
      line += QStringLiteral("\nmetrics: %1").arg(qs(run.metrics_sha256.substr(0, 12)));
    }
    auto* item = new QListWidgetItem(line, runs_list_);
    ui::set_item_tone(runs_list_, item, run.golden_eligible ? "ok" : "warn");
  }
}

void LabPanel::submit_import_run() {
  if (!import_path_) return;
  std::string body;
  std::string err;
  const std::string raw = import_path_->text().trimmed().toStdString();
  if (!lab_run_import_body(raw, body, &err)) {
    emit status_message(qs(err));
    return;
  }
  client_->post("/ca/lab/runs/import", body, this, [this](const HttpResult& r) {
    if (!r.ok) {
      emit status_message(r.error.isEmpty() ? tr("Run import failed") : r.error);
      return;
    }
    LabImportedRun imported;
    std::string parse_err;
    if (parse_lab_run_import_json(r.body_str(), imported, &parse_err)) {
      import_path_->clear();
      load_runs();
      emit status_message(tr("Lab: imported run %1").arg(qs(imported.run_id)));
    }
  });
}

}  // namespace rp::dashboard::research
