// Board: the widget layout, its board tab and its branches tab.

#include "ca_board_screen.hpp"

#include <QDate>
#include <QDateTime>
#include <QFrame>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QJsonObject>
#include <QLineEdit>
#include <QSignalBlocker>
#include <QVBoxLayout>

#include "core/settings_store.hpp"
#include "net/api_client.hpp"
#include "ui/theme/theme_metrics.hpp"
#include "ca_board_screen_detail.hpp"

namespace rp::dashboard::ca_board {

using namespace rp::dashboard::ca_work;

using detail_ca_board_screen::q;

namespace {

const QString kDeadlineHelp = QStringLiteral("A deadline is a date as YYYY-MM-DD, or empty for none.");

// Wide enough that the placeholder is not clipped, with room for the theme's padding and a
// larger stylesheet font.
void fit_placeholder(QLineEdit* edit) {
  const int text = edit->fontMetrics().horizontalAdvance(edit->placeholderText());
  edit->setMinimumWidth(text * 5 / 4 + 40);
  edit->setToolTip(QStringLiteral("A date as YYYY-MM-DD; empty for none"));
}

QLineEdit* line(QWidget* parent, const char* name, const QString& placeholder) {
  auto* edit = new QLineEdit(parent);
  edit->setObjectName(QString::fromLatin1(name));
  edit->setPlaceholderText(placeholder);
  return edit;
}

}  // namespace

void CaBoardWidget::build_ui() {
  auto* layout = new QVBoxLayout(this);
  auto* top = new QHBoxLayout();
  top->addWidget(bold_label(this, QStringLiteral("Board and branches")));
  top->addWidget(muted_label(this, QStringLiteral("Workspace:")));
  workspace_edit_ = line(this, "caBoardWorkspace",
                         QStringLiteral("Absolute repository path (links branches to cards)"));
  connect(workspace_edit_, &QLineEdit::returnPressed, this, [this] {
    set_workspace(workspace_edit_->text());
    refresh();
  });
  top->addWidget(workspace_edit_, 1);
  auto* refresh_btn = new QPushButton(QStringLiteral("Refresh"), this);
  refresh_btn->setObjectName(QStringLiteral("caBoardRefresh"));
  connect(refresh_btn, &QPushButton::clicked, this, [this] {
    set_workspace(workspace_edit_->text());
    refresh();
  });
  top->addWidget(refresh_btn);
  layout->addLayout(top);
  result_label_ = muted_label(this, QString());

  tabs_ = new QTabWidget(this);
  tabs_->setObjectName(QStringLiteral("caBoardTabs"));
  tabs_->addTab(build_board_tab(), QStringLiteral("Board"));
  tabs_->addTab(build_branches_tab(), QStringLiteral("Branches"));
  layout->addWidget(tabs_, 1);
  layout->addWidget(result_label_);
  render_board();
  render_branches();
}

QWidget* CaBoardWidget::build_board_tab() {
  auto* tab = new QWidget(this);
  auto* layout = new QVBoxLayout(tab);
  banner_ = ProblemBanner(tab);
  layout->addWidget(banner_.frame());

  auto* row = new QHBoxLayout();
  for (const char* caption : {"Cards", "Hub-only", "GitHub", "Overdue"}) {
    stats_.push_back(make_stat(tab, QString::fromLatin1(caption)));
    row->addWidget(stats_.back().frame, 1);
  }
  layout->addLayout(row);

  auto* filter_row = new QHBoxLayout();
  notice_label_ = muted_label(tab, QString());
  filter_row->addWidget(notice_label_, 1);
  card_filter_ = line(tab, "caBoardFilter", QStringLiteral("Filter cards (#issue, title, assignee, label)"));
  card_filter_->setMinimumWidth(300);
  connect(card_filter_, &QLineEdit::textChanged, this, [this] { render_board(); });
  filter_row->addWidget(card_filter_);
  layout->addLayout(filter_row);

  columns_host_ = new QWidget(tab);
  auto* columns = new QHBoxLayout(columns_host_);
  columns->setContentsMargins(0, 0, 0, 0);
  layout->addWidget(columns_host_, 1);

  // Selected card: move, assignees and deadline.
  auto* edit = new QFrame(tab);
  edit->setObjectName(QStringLiteral("pipelineRow"));
  auto* grid = new QGridLayout(edit);
  ui::theme_gaps(edit, grid, nullptr, {"space_md", "space_sm"});
  selected_label_ = bold_label(edit, QStringLiteral("No card selected"));
  selected_label_->setObjectName(QStringLiteral("caBoardSelected"));
  grid->addWidget(selected_label_, 0, 0, 1, 7);
  grid->addWidget(muted_label(edit, QStringLiteral("Move to")), 1, 0);
  move_combo_ = new QComboBox(edit);
  move_combo_->setObjectName(QStringLiteral("caBoardMoveTo"));
  move_combo_->setSizeAdjustPolicy(QComboBox::AdjustToContents);  // "In progress" in full
  grid->addWidget(move_combo_, 1, 1);
  move_btn_ = new QPushButton(QStringLiteral("Move"), edit);
  move_btn_->setObjectName(QStringLiteral("caBoardMove"));
  move_btn_->setToolTip(QStringLiteral("Overseer only: a GitHub card is moved with gh"));
  grid->addWidget(move_btn_, 1, 2);
  assignees_edit_ = line(edit, "caBoardAssignees", QStringLiteral("Roster assignees, comma separated"));
  grid->addWidget(assignees_edit_, 1, 3, 1, 2);
  deadline_edit_ = line(edit, "caBoardDeadline", QStringLiteral("Deadline YYYY-MM-DD"));
  fit_placeholder(deadline_edit_);
  grid->addWidget(deadline_edit_, 1, 5);
  save_meta_btn_ = new QPushButton(QStringLiteral("Save"), edit);
  save_meta_btn_->setObjectName(QStringLiteral("caBoardSaveMeta"));
  grid->addWidget(save_meta_btn_, 1, 6);

  grid->addWidget(muted_label(edit, QStringLiteral("New card")), 2, 0);
  new_title_edit_ = line(edit, "caBoardNewTitle", QStringLiteral("Hub-only card title"));
  grid->addWidget(new_title_edit_, 2, 1, 1, 2);
  new_status_combo_ = new QComboBox(edit);
  new_status_combo_->setObjectName(QStringLiteral("caBoardNewStatus"));
  // Editable: a partner cannot list the board (OVERSEER) but may still add a Hub-only card;
  // left empty, the status goes out as null and the server puts the card in Backlog.
  new_status_combo_->setEditable(true);
  new_status_combo_->lineEdit()->setPlaceholderText(QStringLiteral("Backlog (default)"));
  grid->addWidget(new_status_combo_, 2, 3);
  new_assignees_edit_ = line(edit, "caBoardNewAssignees", QStringLiteral("Assignees"));
  grid->addWidget(new_assignees_edit_, 2, 4);
  new_deadline_edit_ = line(edit, "caBoardNewDeadline", QStringLiteral("Deadline YYYY-MM-DD"));
  fit_placeholder(new_deadline_edit_);
  grid->addWidget(new_deadline_edit_, 2, 5);
  add_card_btn_ = new QPushButton(QStringLiteral("Add card"), edit);
  add_card_btn_->setObjectName(QStringLiteral("caBoardAddCard"));
  grid->addWidget(add_card_btn_, 2, 6);
  grid->setColumnStretch(3, 1);
  grid->setColumnStretch(4, 1);
  layout->addWidget(edit);

  connect(move_btn_, &QPushButton::clicked, this, [this] {
    if (!card_ || move_combo_->currentText().isEmpty()) return;  // disabled then (show_card_detail)
    send_write("POST", QStringLiteral("/ca/board/cards/move"),
               move_body(*card_, move_combo_->currentText().toStdString()),
               QStringLiteral("Moved to ") + move_combo_->currentText(), false, {});
  });
  connect(save_meta_btn_, &QPushButton::clicked, this, [this] {
    if (!card_) return;
    const auto names = split_names(assignees_edit_->text().toStdString());
    const std::string deadline = deadline_edit_->text().trimmed().toStdString();
    // Checked only when edited: a stored deadline from another client (say with a time)
    // must not block an assignee-only change.
    if (deadline != card_->deadline && !valid_deadline_input(deadline)) {
      banner_.show_text(kDeadlineHelp);
      return;
    }
    const BoardCard target = *card_;
    send_write("PATCH", QStringLiteral("/ca/board/overlay"), overlay_body(target, names, deadline),
               QStringLiteral("Saved assignees and deadline"), false,
               [this, target, names, deadline](const QByteArray&) {
                 // The route answers null; keep the shown card in step even when the board
                 // cannot be listed (a partner).
                 if (card_ && card_->id == target.id && card_->kind == target.kind) {
                   card_->roster_assignees = names;
                   card_->deadline = deadline;
                   fill_card_editors();  // saved: what the editors hold is no longer an edit
                 }
               });
  });
  connect(add_card_btn_, &QPushButton::clicked, this, [this] {
    const QString title = new_title_edit_->text().trimmed();
    if (title.isEmpty()) {
      banner_.show_text(QStringLiteral("A new card needs a title."));
      return;
    }
    const std::string deadline = new_deadline_edit_->text().trimmed().toStdString();
    if (!valid_deadline_input(deadline)) {
      banner_.show_text(kDeadlineHelp);
      return;
    }
    send_write("POST", QStringLiteral("/ca/board/cards"),
               create_card_body(title.toStdString(),
                                new_status_combo_->currentText().trimmed().toStdString(),
                                split_names(new_assignees_edit_->text().toStdString()), deadline),
               QStringLiteral("Added \"") + title + "\"", false, [this](const QByteArray& reply) {
                 new_title_edit_->clear();  // only once the server took it: a refusal keeps it
                 // The reply is the new card: select it, so its assignees and deadline can be
                 // edited even when the board cannot be listed (a partner).
                 BoardCard created;
                 if (parse_card_body(reply.toStdString(), created)) {
                   card_ = created;
                   show_card_detail();
                 }
               });
  });
  return tab;
}

QWidget* CaBoardWidget::build_branches_tab() {
  auto* tab = new QWidget(this);
  auto* layout = new QVBoxLayout(tab);
  branch_banner_ = ProblemBanner(tab);
  layout->addWidget(branch_banner_.frame());
  auto* row = new QHBoxLayout();
  for (const char* caption : {"Branches", "In sync", "Ahead or behind", "Linked issues"}) {
    branch_stats_.push_back(make_stat(tab, QString::fromLatin1(caption)));
    row->addWidget(branch_stats_.back().frame, 1);
  }
  layout->addLayout(row);
  auto* filter_row = new QHBoxLayout();
  branch_notice_ = muted_label(tab, QString());
  filter_row->addWidget(branch_notice_, 1);
  branch_filter_ = line(tab, "caBranchFilter", QStringLiteral("Filter branches or #issue"));
  branch_filter_->setMinimumWidth(240);
  connect(branch_filter_, &QLineEdit::textChanged, this, [this] { render_branches(); });
  filter_row->addWidget(branch_filter_);
  layout->addLayout(filter_row);

  branch_table_ = new QTableWidget(0, 5, tab);
  branch_table_->setObjectName(QStringLiteral("caBranchTable"));
  branch_table_->setHorizontalHeaderLabels({QStringLiteral("Branch"), QStringLiteral("Kind"),
                                            QStringLiteral("Ahead / behind"),
                                            QStringLiteral("Last commit"), QStringLiteral("Issue")});
  branch_table_->horizontalHeader()->setSectionResizeMode(QHeaderView::ResizeToContents);
  branch_table_->horizontalHeader()->setSectionResizeMode(3, QHeaderView::Stretch);
  branch_table_->verticalHeader()->setVisible(false);
  branch_table_->setSelectionBehavior(QAbstractItemView::SelectRows);
  branch_table_->setSelectionMode(QAbstractItemView::SingleSelection);
  branch_table_->setEditTriggers(QAbstractItemView::NoEditTriggers);
  connect(branch_table_, &QTableWidget::itemSelectionChanged, this, [this] {
    const auto rows = branch_table_->selectionModel()->selectedRows();
    if (rows.isEmpty()) return;
    if (const auto* item = branch_table_->item(rows.first().row(), 0)) select_branch(item->text());
  });
  layout->addWidget(branch_table_, 1);

  auto* link = new QFrame(tab);
  link->setObjectName(QStringLiteral("pipelineRow"));
  auto* lrow = new QHBoxLayout(link);
  ui::theme_gaps(link, lrow, nullptr, {"space_md", "space_sm"});
  branch_selected_ = bold_label(link, QStringLiteral("No branch selected"));
  lrow->addWidget(branch_selected_, 1);
  lrow->addWidget(muted_label(link, QStringLiteral("Issue #")));
  issue_edit_ = line(link, "caBranchIssue", QStringLiteral("e.g. 42"));
  issue_edit_->setMaximumWidth(120);
  lrow->addWidget(issue_edit_);
  link_btn_ = new QPushButton(QStringLiteral("Link issue"), link);
  link_btn_->setObjectName(QStringLiteral("caBranchLink"));
  unlink_btn_ = new QPushButton(QStringLiteral("Remove link"), link);
  unlink_btn_->setObjectName(QStringLiteral("caBranchUnlink"));
  lrow->addWidget(link_btn_);
  lrow->addWidget(unlink_btn_);
  layout->addWidget(link);
  layout->addWidget(muted_label(tab, QStringLiteral(
      "Listing and linking run git and gh in CA control, so both need the overseer account. "
      "A link set by hand overrides the issue number read from the branch name.")));

  connect(link_btn_, &QPushButton::clicked, this, [this] {
    if (!branch_) return;
    std::string error;
    const auto issue = parse_issue_input(issue_edit_->text().toStdString(), &error);
    if (!error.empty() || !issue) {
      branch_banner_.show_text(error.empty() ? QStringLiteral("Enter an issue number to link.")
                                             : q(error));
      return;
    }
    send_write("PATCH", QStringLiteral("/ca/branches/issue"),
               branch_issue_body(branches_workspace_, *branch_, issue),
               QStringLiteral("Linked %1 to #%2").arg(q(*branch_)).arg(*issue), true, {});
  });
  connect(unlink_btn_, &QPushButton::clicked, this, [this] {
    if (!branch_) return;
    send_write("PATCH", QStringLiteral("/ca/branches/issue"),
               branch_issue_body(branches_workspace_, *branch_, std::nullopt),
               QStringLiteral("Removed the link of ") + q(*branch_), true, {});
  });
  return tab;
}

}  // namespace rp::dashboard::ca_board
