// Board: the Kanban board and the workspace's branches.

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

QString server_error_of(const rp::dashboard::ApiResponse& res) {
  return res.json.object().value(QStringLiteral("error")).toString();
}

std::string today() { return QDate::currentDate().toString(Qt::ISODate).toStdString(); }

}  // namespace

CaBoardWidget::CaBoardWidget(QWidget* parent) : QWidget(parent) { build_ui(); }

QString CaBoardWidget::stat_text(int index) const {
  if (index < 0 || index >= static_cast<int>(stats_.size())) return {};
  return stats_[static_cast<size_t>(index)].value->text();
}

QString CaBoardWidget::branch_stat_text(int index) const {
  if (index < 0 || index >= static_cast<int>(branch_stats_.size())) return {};
  return branch_stats_[static_cast<size_t>(index)].value->text();
}

void CaBoardWidget::set_api(rp::dashboard::ApiClient* api) {
  api_ = api;
  show_card_detail();
}

void CaBoardWidget::set_settings(rp::dashboard::SettingsStore* settings) {
  settings_ = settings;
  if (settings_ && workspace_edit_->text().isEmpty()) {
    workspace_edit_->setText(q(settings_->get_string(kWorkspaceKey, "")));
  }
}

void CaBoardWidget::set_workspace(const QString& workspace) {
  const QString clean = workspace.trimmed();
  if (workspace_edit_->text() != clean) workspace_edit_->setText(clean);
  if (settings_ && settings_->get_string(kWorkspaceKey, "") != clean.toStdString()) {
    settings_->set_string(kWorkspaceKey, clean.toStdString());
    settings_->save();
  }
}

std::string CaBoardWidget::workspace() const {
  return workspace_edit_->text().trimmed().toStdString();
}

void CaBoardWidget::refresh() {
  if (!api_) return;
  if (in_flight_) {  // one board GET at a time (it runs gh); run again when it lands
    refresh_again_ = true;
    return;
  }
  in_flight_ = true;
  const int mark = banner_.mark();
  api_->send(rp::dashboard::ApiRequest{"GET", q(board_path(workspace())), {}, {}, {}, 60000, true},
             this, [this, mark](const rp::dashboard::ApiResponse& res) {
               in_flight_ = false;
               if (refresh_again_) {  // a newer refresh was asked for: this reply is stale
                 refresh_again_ = false;
                 refresh();
                 return;
               }
               if (!res.ok) {
                 show_problem(res.status, server_error_of(res), res.transport_error);
                 return;
               }
               ProjectBoard board;
               std::string error;
               if (!parse_board(res.raw_body.toStdString(), board, &error)) {
                 banner_.show_text(QStringLiteral("CA control sent an unexpected reply: ") + q(error));
                 return;
               }
               banner_.clear_since(mark);  // keeps a write's refusal that landed meanwhile
               show_board(board);
             });
  load_branches();
}

void CaBoardWidget::load_branches() {
  if (!api_) return;
  if (!is_absolute_workspace(workspace())) {
    ++branches_gen_;  // any reply still out is for another workspace
    branches_workspace_.clear();
    show_branches(BranchList{});
    branch_notice_->setText(QStringLiteral(
        "Set an absolute workspace path above to list its local and remote-tracking branches."));
    return;
  }
  // No single-flight here (the board GET has it), but only the newest branch list may land:
  // a slow reply for an older workspace must not list its branches under the new one.
  const int gen = ++branches_gen_;
  const int mark = branch_banner_.mark();
  const std::string ws = workspace();
  api_->send(rp::dashboard::ApiRequest{"GET", q(branches_path(ws)), {}, {}, {}, 60000, true},
             this, [this, gen, mark, ws](const rp::dashboard::ApiResponse& res) {
               if (gen != branches_gen_) return;  // stale
               if (!res.ok) {
                 branch_banner_.show_reply(res.status, server_error_of(res), res.transport_error);
                 return;
               }
               BranchList list;
               std::string error;
               if (!parse_branch_list(res.raw_body.toStdString(), list, &error)) {
                 branch_banner_.show_text(QStringLiteral("Unexpected reply: ") + q(error));
                 return;
               }
               branch_banner_.clear_since(mark);
               branches_workspace_ = ws;  // links go to the repository these branches are in
               show_branches(list);
             });
}

void CaBoardWidget::show_problem(int status, const QString& server_error,
                                 const QString& transport_error) {
  banner_.show_reply(status, server_error, transport_error);
}

void CaBoardWidget::show_board(const ProjectBoard& board) {
  board_ = board;
  if (card_) {  // keep the selection on the refreshed copy
    std::optional<BoardCard> fresh;
    for (const auto& col : board_.columns) {
      for (const auto& c : col.cards) {
        if (c.id == card_->id && c.kind == card_->kind) fresh = c;
      }
    }
    card_ = fresh;
  }
  if (!wanted_card_.isEmpty()) {
    for (const auto& col : board_.columns) {
      for (const auto& c : col.cards) {
        if (q(c.id) == wanted_card_) card_ = c;
      }
    }
    if (card_ && q(card_->id) == wanted_card_) wanted_card_.clear();
  }
  render_board();
}

void CaBoardWidget::open_card(const QString& id) {
  wanted_card_ = id;
  select_card(id);
  if (card_ && q(card_->id) == id) wanted_card_.clear();
}

void CaBoardWidget::render_board() {
  const BoardCounts c = count_board(board_, today());
  const int values[] = {c.cards, c.internal, c.github, c.overdue};
  for (size_t i = 0; i < stats_.size(); ++i) stats_[i].value->setText(QString::number(values[i]));
  QString notice = board_.owner.empty()
                       ? QStringLiteral("Not loaded yet. Hub-only cards can still be added below.")
                       : QStringLiteral("GitHub project %1 #%2.").arg(q(board_.owner)).arg(board_.project_number);
  if (!board_.notice.empty()) notice += " " + q(board_.notice);
  notice_label_->setText(notice);

  // Rebuild the column widgets when the column names change.
  bool same = column_lists_.size() == board_.columns.size();
  for (size_t i = 0; same && i < board_.columns.size(); ++i) {
    same = column_headers_[i]->property("columnName").toString() == q(board_.columns[i].name);
  }
  if (!same) {
    for (auto* l : column_lists_) {
      l->disconnect(this);
      l->parentWidget()->deleteLater();
    }
    column_lists_.clear();
    column_headers_.clear();
    auto* row = static_cast<QHBoxLayout*>(columns_host_->layout());
    for (const auto& col : board_.columns) {
      auto* frame = new QWidget(columns_host_);
      auto* v = new QVBoxLayout(frame);
      v->setContentsMargins(0, 0, 0, 0);
      auto* header = bold_label(frame, q(col.name));
      header->setProperty("columnName", q(col.name));
      auto* list = new QListWidget(frame);
      list->setObjectName(QStringLiteral("caBoardColumn"));
      list->setWordWrap(true);
      list->setMinimumWidth(110);
      list->setTextElideMode(Qt::ElideRight);
      ui::theme_list_gap(list, "space_xs");  // a gap between cards
      v->addWidget(header);
      v->addWidget(list, 1);
      row->addWidget(frame, 1);
      column_headers_.push_back(header);
      column_lists_.push_back(list);
      // currentItemChanged follows the keyboard; itemClicked covers a click on the item that
      // is already current in its column (no change signal then).
      connect(list, &QListWidget::itemClicked, this, [this](QListWidgetItem* item) {
        if (item) select_card(item->data(Qt::UserRole).toString());
      });
      connect(list, &QListWidget::currentItemChanged, this,
              [this](QListWidgetItem* item, QListWidgetItem*) {
                if (item) select_card(item->data(Qt::UserRole).toString());
              });
    }
    move_combo_->clear();
    new_status_combo_->clear();
    for (const auto& col : board_.columns) {
      move_combo_->addItem(q(col.name));
      new_status_combo_->addItem(q(col.name));
    }
  }

  const std::string filter = card_filter_->text().toStdString();
  const std::string now = today();
  for (size_t i = 0; i < board_.columns.size(); ++i) {
    const auto& col = board_.columns[i];
    QListWidget* list = column_lists_[i];
    const QSignalBlocker block(list);  // rebuilding is not a selection
    list->clear();
    int shown = 0;
    for (const auto& card : col.cards) {
      if (!card_matches(card, filter)) continue;
      ++shown;
      QString text = q(card_heading(card)) + "\n" + q(card_assignees(card));
      if (!card.deadline.empty()) {
        // The date alone when the deadline is a date (with or without a time); free text
        // from another client as written.
        const std::string date = deadline_date(card.deadline);
        text += QStringLiteral("  ·  due ") + (date.empty() ? q(card.deadline).trimmed() : q(date));
        if (card_overdue(card, col.name, now)) text += QStringLiteral(" (overdue)");
      }
      text += QStringLiteral("\n") + (card.kind == "internal" ? QStringLiteral("Hub-only")
                                                              : QStringLiteral("GitHub"));
      if (!card.labels.empty()) text += "  ·  " + q(join(card.labels));
      if (!card.linked_branches.empty()) text += "  ·  " + q(join(card.linked_branches));
      auto* item = new QListWidgetItem(text, list);
      item->setData(Qt::UserRole, q(card.id));
      item->setToolTip(text + (card.url.empty() ? QString() : "\n" + q(card.url)));
      if (card_ && card_->id == card.id) item->setSelected(true);
    }
    column_headers_[i]->setText(QStringLiteral("%1 (%2)").arg(q(col.name)).arg(shown));
  }
  show_card_detail();
}

void CaBoardWidget::select_card(const QString& id) {
  for (const auto& col : board_.columns) {
    for (const auto& c : col.cards) {
      if (q(c.id) != id) continue;
      card_ = c;
      for (auto* list : column_lists_) {
        const QSignalBlocker block(list);
        for (int r = 0; r < list->count(); ++r) {
          list->item(r)->setSelected(list->item(r)->data(Qt::UserRole).toString() == id);
        }
      }
      show_card_detail();
      return;
    }
  }
}

void CaBoardWidget::show_card_detail() {
  const bool has = card_.has_value();
  for (QWidget* w : std::initializer_list<QWidget*>{assignees_edit_, deadline_edit_, save_meta_btn_}) {
    w->setEnabled(has);
  }
  // The target columns come from GET /ca/board (overseer only). A partner who added a card
  // has none, so Move stays off and says why rather than doing nothing on click.
  const bool columns = move_combo_->count() > 0;
  move_combo_->setEnabled(has && columns);
  move_btn_->setEnabled(has && columns);
  move_btn_->setToolTip(columns ? QStringLiteral("Overseer only: a GitHub card is moved with gh")
                                : QStringLiteral("The board's columns are not loaded: listing the "
                                                 "board (GET /ca/board) needs the overseer account"));
  // POST /ca/board/cards is ANY: offered even when the board (OVERSEER) did not load.
  add_card_btn_->setEnabled(api_ != nullptr);
  if (!has) {
    selected_label_->setText(QStringLiteral("No card selected: click a card to move it or edit it"));
    assignees_edit_->clear();
    deadline_edit_->clear();
    editors_card_.clear();
    editors_assignees_.clear();
    editors_deadline_.clear();
    return;
  }
  selected_label_->setText(q(card_heading(*card_)) + "  ·  " + q(card_->status) + "  ·  " +
                           (card_->kind == "internal" ? QStringLiteral("Hub-only card")
                                                      : QStringLiteral("GitHub card")));
  const int idx = move_combo_->findText(q(card_->status));
  if (idx >= 0) move_combo_->setCurrentIndex(idx);
  const bool same_card = editors_card_ == card_->kind + "\n" + card_->id;
  const bool edited = same_card && (assignees_edit_->text() != editors_assignees_ ||
                                    deadline_edit_->text() != editors_deadline_);
  if (!edited) fill_card_editors();
}

void CaBoardWidget::fill_card_editors() {
  if (!card_) return;
  editors_card_ = card_->kind + "\n" + card_->id;
  editors_assignees_ = q(join(card_->roster_assignees));
  editors_deadline_ = q(card_->deadline);
  assignees_edit_->setText(editors_assignees_);
  deadline_edit_->setText(editors_deadline_);
}

void CaBoardWidget::show_branches(const BranchList& list) {
  branches_ = list;
  if (branch_) {
    bool still = false;
    for (const auto& b : branches_.branches) still = still || b.name == *branch_;
    if (!still) branch_.reset();
  }
  render_branches();
}

void CaBoardWidget::render_branches() {
  const BranchCounts c = count_branches(branches_);
  const int values[] = {c.total, c.in_sync, c.diverged, c.linked};
  for (size_t i = 0; i < branch_stats_.size(); ++i) {
    branch_stats_[i].value->setText(QString::number(values[i]));
  }
  branch_notice_->setText(q(branches_.notice));
  const std::string filter = branch_filter_->text().toStdString();
  const int64_t now = QDateTime::currentSecsSinceEpoch();
  branch_table_->blockSignals(true);
  branch_table_->setRowCount(0);
  for (const auto& b : branches_.branches) {
    if (!branch_matches(b, filter)) continue;
    const int row = branch_table_->rowCount();
    branch_table_->insertRow(row);
    branch_table_->setItem(row, 0, new QTableWidgetItem(q(b.name)));
    branch_table_->setItem(row, 1, new QTableWidgetItem(q(b.kind)));
    branch_table_->setItem(row, 2, new QTableWidgetItem(q(ahead_behind(b))));
    auto* commit = new QTableWidgetItem(q(commit_age(b.committed_at, now)) + "  " + q(b.tip) +
                                        "  " + q(b.subject));
    commit->setToolTip(q(b.subject));
    branch_table_->setItem(row, 3, commit);
    auto* issue = new QTableWidgetItem(q(branch_issue_text(b)));
    issue->setToolTip(q(b.issue_url));
    branch_table_->setItem(row, 4, issue);
    if (branch_ && *branch_ == b.name) branch_table_->selectRow(row);
  }
  branch_table_->blockSignals(false);
  const bool has = branch_.has_value();
  link_btn_->setEnabled(has);
  unlink_btn_->setEnabled(has);
  issue_edit_->setEnabled(has);
  branch_selected_->setText(has ? q(*branch_) : QStringLiteral("No branch selected"));
}

void CaBoardWidget::select_branch(const QString& name) {
  for (const auto& b : branches_.branches) {
    if (q(b.name) != name) continue;
    branch_ = b.name;
    issue_edit_->setText(b.issue_number ? QString::number(*b.issue_number) : QString());
    render_branches();
    return;
  }
}

void CaBoardWidget::send_write(const QByteArray& verb, const QString& path, const std::string& body,
                               const QString& done, bool branches,
                               std::function<void(const QByteArray&)> on_ok) {
  if (!api_) return;
  result_label_->setText(done + QStringLiteral("..."));
  api_->send(rp::dashboard::ApiRequest{verb, path, QByteArray::fromStdString(body),
                                       "application/json", {}, 60000, true},
             this, [this, done, branches, on_ok](const rp::dashboard::ApiResponse& res) {
               ProblemBanner& target = branches ? branch_banner_ : banner_;
               if (!res.ok) {
                 result_label_->clear();
                 target.show_reply(res.status, server_error_of(res), res.transport_error);
                 return;
               }
               target.clear();
               result_label_->setText(done);
               if (on_ok) on_ok(res.raw_body);
               if (branches) {
                 BranchList list;
                 if (parse_branch_list(res.raw_body.toStdString(), list)) {
                   ++branches_gen_;  // this list is newer than any GET still out
                   show_branches(list);
                 }
               } else {
                 refresh();
               }
             });
}

CaBoardScreen::CaBoardScreen(QWidget* parent) { widget_ = new CaBoardWidget(parent); }

rp::dashboard::ScreenDescriptor CaBoardScreen::descriptor() const {
  return {kScreenId, "Board", "Agents",
          "Kanban board (GitHub and Hub-only cards) and git branches"};
}

void CaBoardScreen::attach(const rp::dashboard::ScreenContext& ctx) {
  widget_->set_api(ctx.api);
  widget_->set_settings(ctx.settings);
}

void CaBoardScreen::on_activated(const rp::dashboard::NavigationRequest& request) {
  if (auto it = request.params.find("workspace"); it != request.params.end()) {
    widget_->set_workspace(QString::fromStdString(it->second));
  }
  if (auto it = request.params.find("card"); it != request.params.end()) {
    widget_->open_card(QString::fromStdString(it->second));
  }
  if (auto it = request.params.find("tab"); it != request.params.end()) {
    widget_->tabs()->setCurrentIndex(it->second == "branches" ? 1 : 0);
  }
  widget_->refresh();
}

std::vector<rp::dashboard::ScreenCommand> CaBoardScreen::commands() {
  return {{"ca-board.refresh", "Refresh board and branches", "Board", "",
           "board kanban branches github refresh", [w = widget_]() { w->refresh(); }}};
}

}  // namespace rp::dashboard::ca_board
