#include "research_journals_panel.hpp"

#include <QBrush>
#include <QColor>
#include <QComboBox>
#include <QDate>
#include <QDateEdit>
#include <QFont>
#include <QFormLayout>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QJsonDocument>
#include "paper_briefing.hpp"
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QScrollArea>
#include <QSignalBlocker>
#include <QSplitter>
#include <QTabWidget>
#include <QTableWidget>
#include <QTextBrowser>
#include <QVBoxLayout>
#include <algorithm>
#include "ui/frame/layout_store.hpp"
#include "ui/frame/screen_status_strip.hpp"
#include "research_net.hpp"
#include "research_journals_panel_detail.hpp"





namespace rp::dashboard::research {
using namespace detail_research_journals_panel;


void JournalsPanel::set_journal_detail(const JournalDetail& detail) {
  if (briefing_) {
    inner_tabs_->removeTab(inner_tabs_->indexOf(briefing_));
    delete briefing_;
    briefing_ = nullptr;
  }
  detail_ = detail;
  if (selected_id_.empty()) selected_id_ = detail_.id;
  all_rows_ = detail_.all_rows();
  const std::string title = detail_.front("title");
  header_title_->setText(qs(title.empty() ? detail_.id : title));
  QStringList meta;
  if (!detail_.front("status").empty()) meta << tr("status: %1").arg(qs(detail_.front("status")));
  if (!detail_.front("pipeline").empty()) meta << tr("pipeline: %1").arg(qs(detail_.front("pipeline")));
  if (!detail_.front("updated").empty()) meta << tr("updated %1").arg(qs(detail_.front("updated")));
  QString meta_text = meta.join("  ·  ");
  if (!detail_.front("baseline").empty()) {
    meta_text += "\n" + tr("baseline: %1").arg(qs(detail_.front("baseline")));
  }
  if (!detail_.front("candidate").empty() && detail_.front("candidate") != "null") {
    meta_text += "\n" + tr("candidate: %1").arg(qs(detail_.front("candidate")));
  }
  meta_text += "\n" + qs(detail_.path);
  header_meta_->setText(meta_text);
  if (!detail_.errors.empty()) {
    QStringList lines;
    for (const auto& e : detail_.errors) {
      lines << tr("line %1: %2").arg(e.line).arg(qs(e.message));
    }
    header_errors_->setText(tr("Parse problems in this journal:\n") + lines.join("\n"));
    header_errors_->show();
  } else {
    header_errors_->hide();
  }
  rebuild_filter_choices();
  rebuild_table();
  {
    QSignalBlocker b(section_list_);
    section_list_->clear();
    section_list_->addItem(tr("All sections"));
    for (const auto& s : detail_.sections) section_list_->addItem(qs(s.heading));
    section_list_->setCurrentRow(0);
  }
  rebuild_sections();
  rebuild_session_combo();
  narrative_->clear();
  emit journal_loaded(qs(detail_.id));
}

void JournalsPanel::rebuild_filter_choices() {
  QSignalBlocker b(base_filter_);
  const QString prev = qs(filter_.base);
  base_filter_->clear();
  base_filter_->addItem(tr("Any base"), QString());
  for (const auto& b2 : distinct_bases(all_rows_)) base_filter_->addItem(qs(b2), qs(b2));
  const int idx = base_filter_->findData(prev);
  base_filter_->setCurrentIndex(idx >= 0 ? idx : 0);
  if (idx < 0) filter_.base.clear();
}

void JournalsPanel::set_filter(const RowFilter& filter) {
  updating_ = true;
  filter_ = filter;
  verdict_filter_->setCurrentIndex(std::max(0, verdict_filter_->findData(qs(filter.verdict))));
  shots_filter_->setCurrentText(qs(filter.shots));
  int bi = base_filter_->findData(qs(filter.base));
  if (bi < 0 && !filter.base.empty()) {
    base_filter_->addItem(qs(filter.base), qs(filter.base));
    bi = base_filter_->count() - 1;
  }
  base_filter_->setCurrentIndex(std::max(0, bi));
  text_filter_->setText(qs(filter.text));
  updating_ = false;
  rebuild_table();
}

void JournalsPanel::sort_by(RowColumn column, bool ascending) {
  sort_column_ = column;
  sort_ascending_ = ascending;
  sorted_by_user_ = true;
  rebuild_table();
}

void JournalsPanel::rebuild_table() {
  visible_rows_ = filter_rows(all_rows_, filter_);
  if (sorted_by_user_) sort_rows(visible_rows_, sort_column_, sort_ascending_);
  table_->horizontalHeader()->setSortIndicator(
      sorted_by_user_ ? static_cast<int>(sort_column_) : -1,
      sort_ascending_ ? Qt::AscendingOrder : Qt::DescendingOrder);
  table_->setRowCount(static_cast<int>(visible_rows_.size()));
  for (int r = 0; r < static_cast<int>(visible_rows_.size()); ++r) {
    const auto& row = visible_rows_[r];
    const QColor tint = highlight_color(row_highlight(row.verdict));
    auto set = [&](RowColumn col, const QString& text, const QString& tip = QString()) {
      auto* item = new QTableWidgetItem(text);
      if (!tip.isEmpty()) item->setToolTip(tip);
      if (tint.isValid()) item->setBackground(tint);
      table_->setItem(r, static_cast<int>(col), item);
      return item;
    };
    set(RowColumn::Session, qs(row.session_date), qs(row.session_title));
    auto* id_item = set(RowColumn::Id, qs(row.id));
    if (row_highlight(row.verdict) != RowHighlight::None) {
      QFont f = id_item->font();
      f.setBold(true);
      id_item->setFont(f);
    }
    set(RowColumn::Base, qs(row.base));
    set(RowColumn::Shots, qs(strip_markdown_inline(row.shots)));
    const QString change = qs(strip_markdown_inline(row.change));
    set(RowColumn::Change, change, change);
    for (RowColumn col : {RowColumn::Dev, RowColumn::Eval}) {
      const ScoreCell& cell = col == RowColumn::Dev ? row.dev : row.eval;
      QString text = cell.present ? qs(strip_markdown_inline(cell.text)) : QStringLiteral("—");
      if (cell.present && text.isEmpty() && cell.value) {
        text = qs(format_score(*cell.value));
        if (cell.delta) text += " (" + qs(format_delta(*cell.delta)) + ")";
      }
      auto* item = set(col, text, cell.present ? qs(cell.text) : tr("not scored"));
      const QColor c = tone_color(delta_tone(cell));
      if (c.isValid()) item->setForeground(c);
      if (is_bold_cell(cell.text)) {
        QFont f = item->font();
        f.setBold(true);
        item->setFont(f);
      }
    }
    set(RowColumn::Verdict, qs(strip_markdown_inline(row.verdict_text)), qs(row.verdict_text));
    auto* run = set(RowColumn::Run, qs(row.run),
                    row.run.empty() ? QString() : tr("Open %1 in the Runs tab").arg(qs(row.run)));
    if (!row.run.empty()) {
      QFont f = run->font();
      f.setUnderline(true);
      run->setFont(f);
      run->setForeground(QColor("#4f8fe6"));
    }
  }
  table_->resizeRowsToContents();
  const int total = static_cast<int>(all_rows_.size());
  const int shown = static_cast<int>(visible_rows_.size());
  count_label_->setText(shown == total ? tr("%n row(s)", nullptr, total)
                                       : tr("%1 of %2 rows").arg(shown).arg(total));
  if (!detail_.id.empty() && total == 0) {
    narrative_->setPlainText(tr("This journal has no experiment rows yet. Use Append → Add result."));
  } else if (total > 0 && shown == 0) {
    narrative_->setPlainText(tr("No rows match the filters."));
  }
}

void JournalsPanel::show_session_narrative(int visible_row) {
  if (visible_row < 0 || visible_row >= static_cast<int>(visible_rows_.size())) return;
  const auto& row = visible_rows_[visible_row];
  for (const auto& s : detail_.sessions) {
    if (s.anchor == row.session_anchor && s.date == row.session_date) {
      narrative_->setMarkdown(QStringLiteral("### ") + session_label(s) + "\n\n" +
                              qs(s.narrative));
      return;
    }
  }
}

void JournalsPanel::rebuild_sections() {
  const int sel = section_list_->currentRow();  // 0 = all
  std::string md;
  auto log_md = [this]() {
    std::string out;
    for (const auto& s : detail_.sessions) {
      out += "### " + s.date + " · " + s.title + "\n\n";
      if (!s.rows.empty()) {
        out += "| ID | Base | Shots | Change | DEV | EVAL | Verdict | Run |\n";
        out += "| --- | --- | --- | --- | --- | --- | --- | --- |\n";
        for (const auto& r : s.rows) {
          out += "| " + r.id + " | " + r.base + " | " + r.shots + " | " + r.change + " | " +
                 score_md(r.dev) + " | " + score_md(r.eval) + " | " + r.verdict_text + " | `" +
                 r.run + "` |\n";
        }
        out += "\n";
      }
      out += s.narrative + "\n\n";
    }
    return out;
  };
  for (int i = 0; i < static_cast<int>(detail_.sections.size()); ++i) {
    if (sel > 0 && sel - 1 != i) continue;
    const auto& s = detail_.sections[i];
    md += std::string(static_cast<size_t>(std::max(1, std::min(6, s.level))), '#') + " " +
          s.heading + "\n\n" + s.markdown + "\n\n";
    if (s.heading == "Log") md += log_md();
  }
  if (detail_.sections.empty() && !detail_.sessions.empty()) md = log_md();
  section_view_->setMarkdown(qs(md));
}

void JournalsPanel::rebuild_session_combo() {
  add_session_->clear();
  for (const auto& s : detail_.sessions) {
    add_session_->addItem(session_label(s), qs(s.anchor));
  }
  if (detail_.sessions.empty()) add_session_->addItem(tr("(newest session)"), QString());
}

std::vector<std::string> JournalsPanel::existing_ids() const {
  std::vector<std::string> ids;
  for (const auto& r : all_rows_) ids.push_back(r.id);
  return ids;
}

void JournalsPanel::set_form_message(QLabel* label, const QString& text, bool error) {
  label->setText(text);
  label->setStyleSheet(error ? "color: #eb3b5a; font-weight: bold;" : "color: #26a65b;");
  label->setVisible(!text.isEmpty());
}

QString JournalsPanel::add_result_message() const {
  return add_message_->isVisible() ? add_message_->text() : QString();
}

QString JournalsPanel::new_session_message() const {
  return sess_message_->isVisible() ? sess_message_->text() : QString();
}

void JournalsPanel::fill_add_result(const AddRowForm& form) {
  if (!form.session_anchor.empty()) {
    const int i = add_session_->findData(qs(form.session_anchor));
    if (i >= 0) add_session_->setCurrentIndex(i);
  }
  add_id_->setText(qs(form.id));
  add_base_->setText(qs(form.base));
  add_shots_->setText(qs(form.shots));
  add_change_->setText(qs(form.change));
  add_dev_->setText(qs(form.dev));
  add_eval_->setText(qs(form.eval));
  const int v = add_verdict_->findData(qs(form.verdict));
  if (v >= 0) add_verdict_->setCurrentIndex(v);
  else if (form.verdict.empty()) add_verdict_->setCurrentIndex(-1);  // the user picks
  add_run_->setText(qs(form.run));
}

void JournalsPanel::fill_new_session(const NewSessionForm& form) {
  const QDate d = QDate::fromString(qs(form.date), "yyyy-MM-dd");
  if (d.isValid()) sess_date_->setDate(d);
  sess_title_->setText(qs(form.title));
  sess_narrative_->setPlainText(qs(form.narrative));
}

AddRowForm JournalsPanel::add_result_form() const {
  AddRowForm f;
  f.session_anchor = add_session_->currentData().toString().toStdString();
  f.id = add_id_->text().toStdString();
  f.base = add_base_->text().toStdString();
  f.shots = add_shots_->text().toStdString();
  f.change = add_change_->text().toStdString();
  f.dev = add_dev_->text().toStdString();
  f.eval = add_eval_->text().toStdString();
  f.verdict = add_verdict_->currentData().toString().toStdString();
  f.run = add_run_->text().toStdString();
  return f;
}

void JournalsPanel::submit_add_result() {
  if (detail_.id.empty()) {
    set_form_message(add_message_, tr("Open a journal first."), true);
    return;
  }
  const AddRowForm f = add_result_form();
  const std::string err = validate_add_row(f, existing_ids());
  if (!err.empty()) {
    set_form_message(add_message_, qs(err), true);
    return;
  }
  if (!client_) return;
  add_submit_->setEnabled(false);
  set_form_message(add_message_, tr("Appending…"), false);
  const std::string jid = detail_.id;
  const QString path = "/research/journals/" + qs(url_encode_component(jid)) + "/rows";
  const QString row_id = qs(f.id).trimmed();
  client_->post(path, add_row_body_json(f), this, [this, jid, row_id](const HttpResult& r) {
    add_submit_->setEnabled(true);
    if (!r.ok) {
      QString msg = r.error;
      if (r.status == 409) msg = tr("Duplicate ID (409): %1").arg(r.error);
      set_form_message(add_message_, msg, true);
      return;
    }
    set_form_message(add_message_, tr("Row %1 appended.").arg(row_id), false);
    add_id_->clear();
    add_change_->clear();
    add_dev_->clear();
    add_eval_->clear();
    add_run_->clear();
    emit row_appended(row_id);
    emit status_message(tr("Research: row %1 appended to %2").arg(row_id, qs(jid)));
    if (jid == selected_id_) load_detail(jid);
  });
}

void JournalsPanel::submit_new_session() {
  if (detail_.id.empty()) {
    set_form_message(sess_message_, tr("Open a journal first."), true);
    return;
  }
  NewSessionForm f;
  f.date = sess_date_->date().toString("yyyy-MM-dd").toStdString();
  f.title = sess_title_->text().toStdString();
  f.narrative = sess_narrative_->toPlainText().toStdString();
  const std::string err = validate_new_session(f);
  if (!err.empty()) {
    set_form_message(sess_message_, qs(err), true);
    return;
  }
  if (!client_) return;
  sess_submit_->setEnabled(false);
  set_form_message(sess_message_, tr("Inserting…"), false);
  const std::string jid = detail_.id;
  const QString path = "/research/journals/" + qs(url_encode_component(jid)) + "/sessions";
  const QString title = qs(f.title).trimmed();
  client_->post(path, new_session_body_json(f), this, [this, jid, title](const HttpResult& r) {
    sess_submit_->setEnabled(true);
    if (!r.ok) {
      set_form_message(sess_message_, r.error, true);
      return;
    }
    set_form_message(sess_message_, tr("Session “%1” inserted at the top of the log.").arg(title),
                     false);
    sess_title_->clear();
    sess_narrative_->clear();
    emit session_appended(title);
    if (jid == selected_id_) load_detail(jid);
  });
}

void JournalsPanel::focus_journal_list() {
  inner_tabs_->setCurrentIndex(0);
  if (journal_list_->currentRow() < 0 && journal_list_->count() > 0) {
    journal_list_->setCurrentRow(0);
  }
  journal_list_->setFocus();
}

void JournalsPanel::focus_add_result() {
  inner_tabs_->setCurrentIndex(2);
  add_id_->setFocus();
}

}  // namespace rp::dashboard::research
