// Tasks: the widget layout.

#include "ca_tasks_screen.hpp"

#include <algorithm>

#include <QFrame>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QJsonObject>
#include <QSplitter>
#include <QVBoxLayout>

#include "net/api_client.hpp"
#include "ui/theme/theme_metrics.hpp"
#include "ca_tasks_screen_detail.hpp"

namespace rp::dashboard::ca_tasks {

using namespace rp::dashboard::ca_work;

using detail_ca_tasks_screen::q;

void CaTasksWidget::build_ui() {
  auto* layout = new QVBoxLayout(this);

  // --- Toolbar -------------------------------------------------------------
  auto* top = new QHBoxLayout();
  top->addWidget(bold_label(this, QStringLiteral("Workflow tasks")));
  top->addWidget(muted_label(this, QStringLiteral("Multi-agent pipelines recorded in the hub")), 1);
  top->addWidget(muted_label(this, QStringLiteral("Status:")));
  status_filter_ = new QComboBox(this);
  status_filter_->setObjectName(QStringLiteral("caTasksStatusFilter"));
  for (const auto& status : status_filters()) {
    status_filter_->addItem(q(status_label(status)), q(status));
  }
  connect(status_filter_, QOverload<int>::of(&QComboBox::currentIndexChanged), this,
          [this](int) { refresh(); });
  top->addWidget(status_filter_);
  refresh_btn_ = new QPushButton(QStringLiteral("Refresh"), this);
  refresh_btn_->setObjectName(QStringLiteral("caTasksRefresh"));
  connect(refresh_btn_, &QPushButton::clicked, this, [this] { refresh(); });
  top->addWidget(refresh_btn_);
  layout->addLayout(top);
  layout->addWidget(banner_.frame());

  // --- Counts --------------------------------------------------------------
  auto* stats_row = new QHBoxLayout();
  for (const char* caption : {"Tasks", "Active", "Waiting on a gate", "Done", "Failed",
                              "Cancelled"}) {
    stats_.push_back(make_stat(this, QString::fromLatin1(caption)));
    stats_row->addWidget(stats_.back().frame, 1);
  }
  layout->addLayout(stats_row);

  // --- List | detail -------------------------------------------------------
  auto* split = new QSplitter(Qt::Horizontal, this);
  task_table_ = new QTableWidget(0, 4, split);
  task_table_->setObjectName(QStringLiteral("caTasksTable"));
  task_table_->setHorizontalHeaderLabels({QStringLiteral("Title"), QStringLiteral("Status"),
                                          QStringLiteral("Stage"), QStringLiteral("Updated")});
  task_table_->horizontalHeader()->setSectionResizeMode(0, QHeaderView::Stretch);
  for (int col = 1; col < 4; ++col) {
    task_table_->horizontalHeader()->setSectionResizeMode(col, QHeaderView::ResizeToContents);
  }
  task_table_->verticalHeader()->setVisible(false);
  task_table_->setSelectionBehavior(QAbstractItemView::SelectRows);
  task_table_->setSelectionMode(QAbstractItemView::SingleSelection);
  task_table_->setEditTriggers(QAbstractItemView::NoEditTriggers);
  connect(task_table_, &QTableWidget::itemSelectionChanged, this, [this] {
    const auto rows = task_table_->selectionModel()->selectedRows();
    if (rows.isEmpty()) return;
    const auto* item = task_table_->item(rows.first().row(), 0);
    if (item) select_task(item->data(Qt::UserRole).toString());
  });

  auto* detail = new QWidget(split);
  auto* dl = new QVBoxLayout(detail);
  ui::theme_gaps(detail, dl, nullptr, {"space_sm", "0", "0", "0"});
  auto* head = new QHBoxLayout();
  title_label_ = bold_label(detail, QStringLiteral("No task selected"));
  title_label_->setObjectName(QStringLiteral("caTasksTitle"));
  title_label_->setWordWrap(true);
  head->addWidget(title_label_, 1);
  status_pill_ = make_pill(detail);
  status_pill_->hide();
  head->addWidget(status_pill_);
  dl->addLayout(head);
  meta_label_ = muted_label(detail, QString());
  meta_label_->setTextInteractionFlags(Qt::TextSelectableByMouse);
  dl->addWidget(meta_label_);

  step_tree_ = new QTreeWidget(detail);
  step_tree_->setObjectName(QStringLiteral("caTasksSteps"));
  step_tree_->setRootIsDecorated(false);
  step_tree_->setHeaderLabels({QStringLiteral("Stage"), QStringLiteral("Agent"),
                               QStringLiteral("State"), QStringLiteral("Instruction")});
  step_tree_->setMaximumHeight(150);
  dl->addWidget(step_tree_);

  // Actions.
  auto* actions = new QFrame(detail);
  actions->setObjectName(QStringLiteral("pipelineRow"));
  auto* grid = new QGridLayout(actions);
  ui::theme_gaps(actions, grid, nullptr, {"space_md", "space_sm"});
  grid->addWidget(muted_label(actions, QStringLiteral("From")), 0, 0);
  from_edit_ = new QLineEdit(actions);
  from_edit_->setObjectName(QStringLiteral("caTasksFrom"));
  from_edit_->setPlaceholderText(QStringLiteral("human"));
  grid->addWidget(from_edit_, 0, 1);
  grid->addWidget(muted_label(actions, QStringLiteral("Note")), 0, 2);
  note_edit_ = new QLineEdit(actions);
  note_edit_->setObjectName(QStringLiteral("caTasksNote"));
  note_edit_->setPlaceholderText(QStringLiteral("Passed on with the handoff (optional)"));
  grid->addWidget(note_edit_, 0, 3, 1, 3);
  advance_btn_ = new QPushButton(QStringLiteral("Advance"), actions);
  advance_btn_->setObjectName(QStringLiteral("caTasksAdvance"));
  retry_btn_ = new QPushButton(QStringLiteral("Retry stage"), actions);
  retry_btn_->setObjectName(QStringLiteral("caTasksRetry"));
  cancel_btn_ = new QPushButton(QStringLiteral("Cancel task"), actions);
  cancel_btn_->setObjectName(QStringLiteral("caTasksCancel"));
  member_combo_ = new QComboBox(actions);
  member_combo_->setObjectName(QStringLiteral("caTasksMember"));
  member_combo_->setMinimumContentsLength(10);
  complete_btn_ = new QPushButton(QStringLiteral("Complete member"), actions);
  complete_btn_->setObjectName(QStringLiteral("caTasksComplete"));
  grid->addWidget(advance_btn_, 1, 0, 1, 2);
  grid->addWidget(retry_btn_, 1, 2);
  grid->addWidget(cancel_btn_, 1, 3);
  grid->addWidget(member_combo_, 1, 4);
  grid->addWidget(complete_btn_, 1, 5);
  grid->setColumnStretch(3, 1);
  dl->addWidget(actions);
  result_label_ = muted_label(detail, QString());
  dl->addWidget(result_label_);

  connect(advance_btn_, &QPushButton::clicked, this, [this] {
    if (!selected_) return;
    run_action(QStringLiteral("Advanced"), QStringLiteral("/ca/tasks/advance"),
               advance_body(selected_->id, from_edit_->text().trimmed().toStdString(),
                            note_edit_->text().toStdString()));
  });
  connect(retry_btn_, &QPushButton::clicked, this, [this] {
    if (!selected_) return;
    run_action(QStringLiteral("Retried"), QStringLiteral("/ca/tasks/retry"),
               retry_body(selected_->id, from_edit_->text().trimmed().toStdString(),
                          note_edit_->text().toStdString()));
  });
  connect(cancel_btn_, &QPushButton::clicked, this, [this] {
    if (!selected_) return;
    run_action(QStringLiteral("Cancelled"), QStringLiteral("/ca/tasks/cancel"),
               cancel_body(selected_->id));
  });
  connect(complete_btn_, &QPushButton::clicked, this, [this] {
    if (!selected_ || member_combo_->currentText().isEmpty()) return;
    run_action(QStringLiteral("Completed ") + member_combo_->currentText(),
               QStringLiteral("/ca/tasks/complete-member"),
               complete_member_body(selected_->id, member_combo_->currentText().toStdString(),
                                    note_edit_->text().toStdString()));
  });

  timeline_label_ = bold_label(detail, QStringLiteral("Timeline"));
  dl->addWidget(timeline_label_);
  timeline_tree_ = new QTreeWidget(detail);
  timeline_tree_->setObjectName(QStringLiteral("caTasksTimeline"));
  timeline_tree_->setRootIsDecorated(false);
  timeline_tree_->setHeaderLabels({QStringLiteral("Time"), QStringLiteral("Event"),
                                   QStringLiteral("Summary"), QStringLiteral("Status")});
  dl->addWidget(timeline_tree_, 1);

  split->addWidget(task_table_);
  split->addWidget(detail);
  task_table_->setMinimumWidth(380);
  split->setStretchFactor(0, 2);
  split->setStretchFactor(1, 3);
  split->setSizes({460, 700});
  layout->addWidget(split, 1);
  planner_label_ = bold_label(this, QStringLiteral("Planner work items"));
  layout->addWidget(planner_label_);
  planner_table_ = new QTableWidget(0, 5, this);
  planner_table_->setObjectName(QStringLiteral("caTasksPlannerTable"));
  planner_table_->setHorizontalHeaderLabels({QStringLiteral("Title"), QStringLiteral("Kind"),
                                             QStringLiteral("Status"), QStringLiteral("Priority"),
                                             QStringLiteral("Schedule")});
  planner_table_->horizontalHeader()->setSectionResizeMode(0, QHeaderView::Stretch);
  for (int col = 1; col < 5; ++col) {
    planner_table_->horizontalHeader()->setSectionResizeMode(col, QHeaderView::ResizeToContents);
  }
  planner_table_->verticalHeader()->setVisible(false);
  planner_table_->setEditTriggers(QAbstractItemView::NoEditTriggers);
  planner_table_->setMaximumHeight(170);
  planner_label_->hide();
  planner_table_->hide();
  layout->addWidget(planner_table_);
  show_detail();
}

QString CaTasksWidget::stat_text(int index) const {
  if (index < 0 || index >= static_cast<int>(stats_.size())) return {};
  return stats_[static_cast<size_t>(index)].value->text();
}

}  // namespace rp::dashboard::ca_tasks
