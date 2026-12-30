// Qt 6 Widgets layer for Review bulk selection, preview, writes and undo (#541).
#include "review_screen.hpp"

#include <QApplication>
#include <QDateTime>
#include <QLabel>
#include <QPushButton>

#include <algorithm>

#include "review_screen_detail.hpp"

namespace rp::dashboard::review {

void ReviewWidget::on_grid_clicked(const std::string& key) {
  const Qt::KeyboardModifiers mods = QApplication::keyboardModifiers();
  const bool additive = mods.testFlag(Qt::ControlModifier);
  const bool range = mods.testFlag(Qt::ShiftModifier);
  select_item(key, additive, range);
  if (!additive && !range) open_item(key);
  else rebuild_grid();
}

void ReviewWidget::select_item(const std::string& key, bool additive, bool range) {
  if (key.empty()) return;
  if (range && !selection_anchor_.empty()) {
    int from = -1;
    int to = -1;
    for (int i = 0; i < static_cast<int>(filtered_.size()); ++i) {
      const std::string item = item_key(filtered_[static_cast<std::size_t>(i)]);
      if (item == selection_anchor_) from = i;
      if (item == key) to = i;
    }
    if (from >= 0 && to >= 0) {
      if (from > to) std::swap(from, to);
      if (!additive) selected_keys_.clear();
      for (int i = from; i <= to; ++i) selected_keys_.insert(item_key(filtered_[static_cast<std::size_t>(i)]));
    }
  } else if (additive) {
    if (selected_keys_.count(key)) selected_keys_.erase(key);
    else selected_keys_.insert(key);
    selection_anchor_ = key;
  } else {
    selected_keys_.clear();
    selected_keys_.insert(key);
    selection_anchor_ = key;
  }
  bulk_preview_ready_ = false;
  pending_bulk_verdict_.clear();
  refresh_bulk_bar();
}

std::vector<std::string> ReviewWidget::selected_keys() const {
  return std::vector<std::string>(selected_keys_.begin(), selected_keys_.end());
}

QString ReviewWidget::bulk_preview_text() const {
  return bulk_label_ ? bulk_label_->text() : QString();
}

QString ReviewWidget::bulk_result_text() const {
  return bulk_label_ ? bulk_label_->text() : QString();
}

void ReviewWidget::refresh_bulk_bar() {
  if (!bulk_label_) return;
  const bool packs = is_pack_root(library_);
  const int n = static_cast<int>(selected_keys_.size());
  if (bulk_keep_btn_) bulk_keep_btn_->setEnabled(!packs && n > 0 && !bulk_in_flight_);
  if (bulk_maybe_btn_) bulk_maybe_btn_->setEnabled(!packs && n > 0 && !bulk_in_flight_);
  if (bulk_reject_btn_) bulk_reject_btn_->setEnabled(!packs && n > 0 && !bulk_in_flight_);
  bool retry_bulk = false;
  for (const BulkItemResult& row : bulk_results_) {
    if (row.outcome != BulkOutcome::Confirmed) retry_bulk = true;
  }
  if (bulk_confirm_btn_)
    bulk_confirm_btn_->setEnabled(!packs && (bulk_preview_ready_ || retry_bulk) && !bulk_in_flight_);
  if (bulk_undo_btn_) bulk_undo_btn_->setEnabled(!packs && !last_bulk_id_.empty() && !bulk_in_flight_);
  if (bulk_preview_ready_) {
    const BulkPreview preview = preview_bulk(pinned_, filtered_);
    bulk_label_->setText(qstr(format_bulk_preview(pending_bulk_verdict_, preview)));
    return;
  }
  if (!bulk_results_.empty()) {
    bulk_label_->setText(qstr(format_bulk_results(bulk_results_)));
    return;
  }
  if (!undo_results_.empty()) {
    bulk_label_->setText(qstr(format_undo_results(undo_results_)));
    return;
  }
  if (n == 0) bulk_label_->setText(QStringLiteral("Ctrl+click to select items for a bulk verdict."));
  else bulk_label_->setText(QStringLiteral("%1 selected. A bulk action pins this set first.").arg(n));
}

void ReviewWidget::request_bulk_verdict(const std::string& verdict) {
  if (is_pack_root(library_) || selected_keys_.empty() || bulk_in_flight_) return;
  std::vector<std::string> keys(selected_keys_.begin(), selected_keys_.end());
  pinned_ = pin_selection(keys, items_, verdicts_);
  if (pinned_.members.empty()) {
    set_error(QStringLiteral("Nothing in the selection can take a verdict."));
    return;
  }
  pending_bulk_verdict_ = verdict;
  bulk_preview_ready_ = true;
  bulk_results_.clear();
  undo_results_.clear();
  refresh_bulk_bar();
  set_notice(qstr(format_bulk_preview(verdict, preview_bulk(pinned_, filtered_))));
}

void ReviewWidget::confirm_bulk_verdict() {
  if (pending_bulk_verdict_.empty() || bulk_in_flight_) return;
  if (!bulk_preview_ready_) {
    bool retry = false;
    for (const BulkItemResult& row : bulk_results_) {
      if (row.outcome != BulkOutcome::Confirmed) retry = true;
    }
    if (!retry) return;
  }
  if (last_bulk_id_.empty() || last_bulk_verdict_ != pending_bulk_verdict_ || bulk_results_.empty()) {
    last_bulk_id_ = "bulk-" + std::to_string(QDateTime::currentMSecsSinceEpoch());
    last_bulk_verdict_ = pending_bulk_verdict_;
    bulk_results_.assign(pinned_.members.size(), BulkItemResult{});
    for (std::size_t i = 0; i < pinned_.members.size(); ++i) {
      bulk_results_[i].key = item_key(pinned_.members[i].item);
      bulk_results_[i].name = pinned_.members[i].item.name;
      bulk_results_[i].outcome = BulkOutcome::Unknown;
    }
  }
  bulk_preview_ready_ = false;
  bulk_in_flight_ = true;
  bulk_index_ = 0;
  refresh_bulk_bar();
  post_next_bulk();
}

void ReviewWidget::reread_then(const PinnedMember& member, const std::string& intended_verdict,
                               const std::string& op_id,
                               std::function<void(BulkOutcome, const std::string&)> done) {
  const std::string rel_dir = dir_;
  get_json(qstr(media_verdicts_url(member.item.library, rel_dir, member.item.worktree)),
           [this, member, intended_verdict, op_id, done](const QString& body) {
             JsonValue payload;
             std::optional<Verdict> current;
             if (json_parse(stdstr(body), payload)) {
               VerdictIndex index = index_verdicts(payload);
               if (const Verdict* found = verdict_of(member.item, index)) current = *found;
             }
             const BulkOutcome outcome =
                 classify_reread(current, member.prior, intended_verdict, op_id);
             done(outcome, "re-read after an uncertain write");
           },
           [done](const QString& error) { done(BulkOutcome::Unknown, stdstr(error)); });
}

void ReviewWidget::post_next_bulk() {
  while (bulk_index_ < pinned_.members.size() &&
         bulk_results_[bulk_index_].outcome == BulkOutcome::Confirmed) {
    ++bulk_index_;
  }
  if (bulk_index_ >= pinned_.members.size()) {
    finish_bulk();
    return;
  }
  const PinnedMember member = pinned_.members[bulk_index_];
  const std::string key = item_key(member.item);
  const std::string op_id = bulk_item_op_id(last_bulk_id_, key);
  const std::string rel = item_rel(member.item, "");
  const std::string body =
      verdict_request_json(member.item.library, rel, pending_bulk_verdict_, "", false, member.item.worktree,
                           std::nullopt, std::nullopt, {}, member.item.revision, op_id);
  api_.post(QStringLiteral("/media/verdict"), QByteArray::fromStdString(body),
            [this, member, op_id](const rp::dashboard::ApiResponse& reply) {
              BulkItemResult& row = bulk_results_[bulk_index_];
              const BulkOutcome first = classify_write(reply.status, reply.timed_out);
              if (first == BulkOutcome::Confirmed) {
                row.outcome = BulkOutcome::Confirmed;
                row.detail = "saved";
                ++bulk_index_;
                post_next_bulk();
                return;
              }
              if (first == BulkOutcome::Rejected) {
                row.outcome = BulkOutcome::Rejected;
                row.detail = stdstr(reply.error);
                ++bulk_index_;
                post_next_bulk();
                return;
              }
              reread_then(member, pending_bulk_verdict_, op_id,
                          [this](BulkOutcome outcome, const std::string& detail) {
                            bulk_results_[bulk_index_].outcome = outcome;
                            bulk_results_[bulk_index_].detail = detail;
                            ++bulk_index_;
                            post_next_bulk();
                          });
            });
}

void ReviewWidget::finish_bulk() {
  bulk_in_flight_ = false;
  const std::string text = format_bulk_results(bulk_results_);
  set_notice(qstr(text));
  emit status_message(qstr(text));
  refresh_bulk_bar();
  refresh_listing();
}

void ReviewWidget::undo_last_bulk() {
  if (last_bulk_id_.empty() || bulk_in_flight_ || pinned_.members.empty()) return;
  undo_results_.assign(pinned_.members.size(), UndoItemResult{});
  for (std::size_t i = 0; i < pinned_.members.size(); ++i) {
    undo_results_[i].key = item_key(pinned_.members[i].item);
    undo_results_[i].name = pinned_.members[i].item.name;
  }
  bulk_in_flight_ = true;
  undo_index_ = 0;
  refresh_bulk_bar();
  post_next_undo();
}

void ReviewWidget::post_next_undo() {
  while (undo_index_ < pinned_.members.size()) {
    if (undo_index_ < bulk_results_.size() &&
        bulk_results_[undo_index_].outcome != BulkOutcome::Confirmed) {
      undo_results_[undo_index_].detail = "not confirmed; nothing to undo";
      ++undo_index_;
      continue;
    }
    break;
  }
  if (undo_index_ >= pinned_.members.size()) {
    finish_undo();
    return;
  }
  const PinnedMember member = pinned_.members[undo_index_];
  const std::string key = item_key(member.item);
  const std::string bulk_op = bulk_item_op_id(last_bulk_id_, key);
  const std::string undo_op = bulk_undo_op_id(last_bulk_id_, key);
  const std::string rel = item_rel(member.item, "");
  const std::string body =
      verdict_request_json(member.item.library, rel, "", "", false, member.item.worktree, std::nullopt,
                           std::nullopt, {}, member.item.revision, undo_op, false, {}, bulk_op);
  api_.post(QStringLiteral("/media/verdict"), QByteArray::fromStdString(body),
            [this](const rp::dashboard::ApiResponse& reply) {
              UndoItemResult& row = undo_results_[undo_index_];
              if (reply.ok) {
                row.restored = true;
                row.detail = "restored";
              } else if (reply.status == 409) {
                row.conflict = true;
                row.detail = stdstr(reply.error);
              } else if (reply.status == 0 || reply.timed_out || reply.status >= 500) {
                row.detail = stdstr(reply.transport_error);
              } else {
                row.conflict = true;
                row.detail = stdstr(reply.error);
              }
              ++undo_index_;
              post_next_undo();
            });
}

void ReviewWidget::finish_undo() {
  bulk_in_flight_ = false;
  const std::string text = format_undo_results(undo_results_);
  set_notice(qstr(text));
  emit status_message(qstr(text));
  refresh_bulk_bar();
  refresh_listing();
}

}  // namespace rp::dashboard::review
