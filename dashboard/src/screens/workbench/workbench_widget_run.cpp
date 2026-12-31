#include "screens/workbench/workbench_widget.hpp"

#include <QCheckBox>
#include <QComboBox>
#include <QDoubleSpinBox>
#include <QFile>
#include <QFileDialog>
#include <QFormLayout>
#include <QFrame>
#include <QHBoxLayout>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QPixmap>
#include <QPlainTextEdit>
#include <QPointer>
#include <QPushButton>
#include <QSaveFile>
#include <QScrollArea>
#include <QSignalBlocker>
#include <QSpinBox>
#include <QSplitter>
#include <QTabWidget>
#include <QTextEdit>
#include <QTimer>
#include <QVBoxLayout>

#include <algorithm>
#include <cmath>
#include <filesystem>
#include <limits>
#include <set>

#include "screens/workbench/workbench_canvas.hpp"

#include "net/api_client.hpp"
#include "ui/theme/theme_colors.hpp"
#include "ui/theme/theme_metrics.hpp"

#include "workbench_widget_detail.hpp"

namespace rp::dashboard::workbench {

void WorkbenchWidget::poll_active_run() {
  if (api_ == nullptr || active_run_id_.isEmpty()) {
    poll_timer_->stop();
    return;
  }
  const QString run_id = active_run_id_;
  QPointer<WorkbenchWidget> guard(this);
  api_->get_json(QStringLiteral("/workbench/runs/%1").arg(run_id),
                 [guard, run_id](const rp::dashboard::ApiResponse& resp) {
                   if (!guard || guard->active_run_id_ != run_id) return;
                   if (!resp.ok || !resp.json.isObject()) return;
                   const QJsonObject obj = resp.json.object();
                   const QJsonObject run_obj =
                       obj.contains("run") ? obj.value("run").toObject() : obj;
                   const std::string st = run_obj.value("status").toString().toStdString();
                   guard->apply_run_status(st, guard->active_log_lines_);
                   if (is_terminal_status(st)) {
                     guard->poll_timer_->stop();
                     if (guard->stop_btn_) guard->stop_btn_->setEnabled(false);
                     guard->set_status(QStringLiteral("Run %1 finished: %2")
                                           .arg(run_id, QString::fromStdString(st)),
                                       st == "failed" || st == "error");
                   }
                 });
  api_->get_json(QStringLiteral("/workbench/runs/%1/logs").arg(run_id),
                 [guard, run_id](const rp::dashboard::ApiResponse& resp) {
                   if (!guard || guard->active_run_id_ != run_id) return;
                   if (!resp.ok || !resp.json.isObject()) return;
                   const QJsonObject log_obj = resp.json.object();
                   // GET /workbench/runs/{id}/logs returns {id, lines, next_seq}.
                   // Keep "logs" only as a fallback for older replies.
                   const QJsonArray arr = log_obj.value("lines").isArray()
                                              ? log_obj.value("lines").toArray()
                                              : log_obj.value("logs").toArray();
                   std::vector<std::string> lines;
                   lines.reserve(static_cast<std::size_t>(arr.size()));
                   for (const auto& v : arr) {
                     if (v.isObject()) {
                       lines.push_back(v.toObject().value("line").toString().toStdString());
                     } else if (v.isString()) {
                       lines.push_back(v.toString().toStdString());
                     }
                   }
                   if (lines.size() != guard->active_log_lines_.size()) {
                     guard->active_log_lines_ = std::move(lines);
                     QString joined;
                     for (const auto& l : guard->active_log_lines_) {
                       joined += QString::fromStdString(l) + "\n";
                     }
                     guard->run_log_view_->setPlainText(joined);
                   }
                 });
}

void WorkbenchWidget::apply_run_status(const std::string& run_status,
                                       const std::vector<std::string>& log_lines) {
  auto states = derive_node_statuses(graph_, run_status, log_lines);
  canvas_->set_node_statuses(states);
}

NodeRunState WorkbenchWidget::node_run_state(const std::string& node_id) const {
  return canvas_ ? canvas_->node_status(node_id) : NodeRunState::Idle;
}

QString WorkbenchWidget::run_log_text() const {
  return run_log_view_ ? run_log_view_->toPlainText() : QString();
}

void WorkbenchWidget::auto_layout_graph() {
  push_undo_snapshot("Auto-layout");
  auto_layout(graph_);
  canvas_->rebuild();
  canvas_->fit_all();
}

void WorkbenchWidget::fit_canvas() { canvas_->fit_all(); }

void WorkbenchWidget::reset_layout_state() {
  if (main_splitter_) main_splitter_->setSizes({210, 620, 340});
  if (prompt_splitter_) prompt_splitter_->setSizes({560, 680});
  if (palette_search_) palette_search_->clear();
  if (history_filter_edit_) history_filter_edit_->clear();
  fit_canvas();
}

bool WorkbenchWidget::load_catalog_file(const QString& path, QString* error) {
  std::string text;
  if (!read_text_file(path, &text, error)) return false;
  ComponentCatalog loaded;
  std::vector<SpecIssue> spec_issues;
  if (!load_catalog_text(text, &loaded, &spec_issues)) {
    const QString msg = spec_issues.empty()
                            ? QStringLiteral("Invalid L0 catalog file")
                            : QString::fromStdString(spec_issues.front().path + ": " +
                                                     spec_issues.front().message);
    if (error) *error = msg;
    set_status(msg, true);
    return false;
  }
  catalog_ = std::move(loaded);
  rebuild_palette();
  canvas_->set_graph(&graph_, &catalog_);
  rebuild_inspector();
  refresh_validation_and_preview();
  set_status(QStringLiteral("Loaded L0 catalog (%1 components)").arg(catalog_.components.size()));
  return true;
}

bool WorkbenchWidget::open_graph_file(const QString& path, QString* error) {
  std::string text;
  if (!read_text_file(path, &text, error)) return false;
  WorkbenchGraph loaded;
  std::string perr;
  if (!load_graph_text(text, &loaded, &perr)) {
    const QString msg = QString::fromStdString(perr);
    if (error) *error = msg;
    set_status(msg, true);
    return false;
  }
  push_undo_snapshot("Open graph");
  graph_ = std::move(loaded);
  selected_node_id_ = graph_.nodes.empty() ? "" : graph_.nodes.front().id;
  {
    const QSignalBlocker b1(mode_combo_);
    mode_combo_->setCurrentIndex(graph_.mode == WorkbenchMode::MlModel ? 0 : 1);
    const QSignalBlocker b2(run_name_edit_);
    run_name_edit_->setText(QString::fromStdString(graph_.name));
  }
  canvas_->clear_node_statuses();
  rebuild_palette();
  canvas_->set_graph(&graph_, &catalog_);
  if (!selected_node_id_.empty()) canvas_->select_node(selected_node_id_);
  rebuild_inspector();
  refresh_validation_and_preview();
  set_status(QStringLiteral("Opened graph %1").arg(path));
  return true;
}

bool WorkbenchWidget::save_graph_file(const QString& path, QString* error) {
  const std::string text = dump_json(graph_to_json(graph_), 2) + "\n";
  if (!write_text_atomic(path, text, error)) {
    set_status(error ? *error : QStringLiteral("Save failed"), true);
    return false;
  }
  set_status(QStringLiteral("Saved graph to %1").arg(path));
  return true;
}

bool WorkbenchWidget::export_l2_file(const QString& path, QString* error) {
  ExportOptions opts;
  opts.run_name = run_name_edit_->text().trimmed().toStdString();
  auto exp = export_l2_config(graph_, catalog_, opts);
  refresh_validation_and_preview();
  if (!exp.ok) {
    const QString msg = QStringLiteral("Refused L2 export: fix L0 validation errors first");
    if (error) *error = msg;
    set_status(msg, true);
    return false;
  }
  if (!write_text_atomic(path, exp.json_text + "\n", error)) {
    set_status(error ? *error : QStringLiteral("Export write failed"), true);
    return false;
  }
  set_status(QStringLiteral("Exported L2 config to %1").arg(path));
  return true;
}

QString WorkbenchWidget::export_preview_text() const { return export_preview_->toPlainText(); }

QString WorkbenchWidget::status_text() const { return status_label_->text(); }

void WorkbenchWidget::set_status(const QString& msg, bool is_error) {
  status_label_->setText(msg);
  status_label_->setStyleSheet(is_error ? QStringLiteral("color: #e06c75;")
                                        : QStringLiteral("color: #c8c0d4;"));
  if (status_cb_) status_cb_(msg.toStdString());
}

void WorkbenchWidget::on_mode_combo_changed(int index) {
  const auto m = (index == 0) ? WorkbenchMode::MlModel : WorkbenchMode::Solver;
  if (m != graph_.mode) load_starter_graph(m);
}

void WorkbenchWidget::on_load_catalog_clicked() {
  const QString path = QFileDialog::getOpenFileName(this, QStringLiteral("Load L0 Catalog JSON"),
                                                    QString(), QStringLiteral("JSON (*.json)"));
  if (!path.isEmpty()) load_catalog_file(path);
}

void WorkbenchWidget::on_open_graph_clicked() {
  const QString path = QFileDialog::getOpenFileName(this, QStringLiteral("Open Workbench Graph"),
                                                    QString(), QStringLiteral("JSON (*.json)"));
  if (!path.isEmpty()) open_graph_file(path);
}

void WorkbenchWidget::on_save_graph_clicked() {
  const QString path = QFileDialog::getSaveFileName(this, QStringLiteral("Save Workbench Graph"),
                                                    QStringLiteral("graph.json"),
                                                    QStringLiteral("JSON (*.json)"));
  if (!path.isEmpty()) save_graph_file(path);
}

void WorkbenchWidget::on_export_l2_clicked() {
  const QString path = QFileDialog::getSaveFileName(this, QStringLiteral("Export L2 Run Config"),
                                                    QStringLiteral("workbench_run.json"),
                                                    QStringLiteral("JSON (*.json)"));
  if (!path.isEmpty()) export_l2_file(path);
}

namespace {

QString html_escaped(const std::string& text) {
  return QString::fromStdString(text).toHtmlEscaped();
}

QString format_stats_line(const PromptStats& stats) {
  return QStringLiteral("Tokens: %1  |  Clauses: %2  |  Commas: %3  |  Chars: %4")
      .arg(stats.token_count)
      .arg(stats.clause_count)
      .arg(stats.comma_count)
      .arg(stats.char_count);
}

QString render_diff_section_html(const QString& heading, const PromptTokenDiff& diff,
                                 const QColor& ok_color, const QColor& err_color,
                                 const QColor& muted_color) {
  QString html;
  html += QStringLiteral("<div style='margin-bottom:6px;'><b>%1</b> "
                         "<span style='color:%2;'>+%3 added</span> &nbsp; "
                         "<span style='color:%4;'>-%5 removed</span> &nbsp; "
                         "<span style='color:%6;'>=%7 kept</span></div>")
              .arg(heading.toHtmlEscaped(), ok_color.name(), QString::number(diff.added.size()),
                   err_color.name(), QString::number(diff.removed.size()), muted_color.name(),
                   QString::number(diff.unchanged.size()));

  if (diff.ops.empty()) {
    html += QStringLiteral("<div style='color:%1;'>(empty)</div>").arg(muted_color.name());
    return html;
  }

  QStringList parts;
  for (const auto& op : diff.ops) {
    const QString escaped = html_escaped(op.text);
    if (op.kind == PromptDiffOp::Kind::Added) {
      parts << QStringLiteral("<span style='color:%1; font-weight:600;'>+ %2</span>")
                   .arg(ok_color.name(), escaped);
    } else if (op.kind == PromptDiffOp::Kind::Removed) {
      parts << QStringLiteral("<span style='color:%1; text-decoration:line-through;'>- %2</span>")
                   .arg(err_color.name(), escaped);
    } else {
      parts << QStringLiteral("<span style='color:%1;'>%2</span>")
                   .arg(muted_color.name(), escaped);
    }
  }
  html += QStringLiteral("<div style='line-height:1.4;'>") + parts.join(QStringLiteral(", ")) +
          QStringLiteral("</div>");
  return html;
}

}  // namespace

QWidget* WorkbenchWidget::build_prompt_workbench_tab(QWidget* parent) {
  auto* page = new QWidget(parent);
  auto* root = new QVBoxLayout(page);
  ui::theme_gaps(page, root, "space_sm", {"space_sm"});

  // Header strip: title, explicit manual-only badge, history & draft actions.
  auto* header = new QHBoxLayout();
  ui::theme_gaps(page, header, "space_sm");

  auto* title_lbl = new QLabel(QStringLiteral("Prompt Workbench (Hand-Written)"), page);
  ui::set_text_role(title_lbl, "section");

  auto* manual_badge = new QLabel(QStringLiteral("Autocomplete & AI Rewrite: OFF"), page);
  ui::set_chip_tone(manual_badge, "ok");
  manual_badge->setToolTip(
      QStringLiteral("Human-first editor: QCompleter is disabled (nullptr) and no AI rewrite runs."));

  auto* load_btn = new QPushButton(QStringLiteral("Load log.jsonl…"), page);
  connect(load_btn, &QPushButton::clicked, this, &WorkbenchWidget::on_load_prompt_history_clicked);

  auto* reload_btn = new QPushButton(QStringLiteral("Reload Repo History"), page);
  connect(reload_btn, &QPushButton::clicked, this,
          [this]() { reload_repo_prompt_history(); });

  auto* copy_past_btn = new QPushButton(QStringLiteral("Copy Past -> Draft"), page);
  copy_past_btn->setToolTip(
      QStringLiteral("Explicitly copy the selected past run's prompts into the manual draft"));
  connect(copy_past_btn, &QPushButton::clicked, this,
          &WorkbenchWidget::on_copy_past_prompts_clicked);

  auto* clear_btn = new QPushButton(QStringLiteral("Clear Draft"), page);
  connect(clear_btn, &QPushButton::clicked, this, [this]() {
    set_manual_prompts(QString(), QString());
    if (draft_note_edit_) draft_note_edit_->clear();
    set_status(QStringLiteral("Cleared manual prompt draft"));
  });

  header->addWidget(title_lbl);
  header->addWidget(manual_badge);
  header->addStretch(1);
  header->addWidget(load_btn);
  header->addWidget(reload_btn);
  header->addWidget(copy_past_btn);
  header->addWidget(clear_btn);
  root->addLayout(header);

  // Two-column splitter: Left = Manual Draft | Right = Past Run & Token Diff.
  prompt_splitter_ = new QSplitter(Qt::Horizontal, page);

  // Left pane: Cross's hand-written prompt editors.
  auto* draft_pane = new QWidget(prompt_splitter_);
  auto* draft_lay = new QVBoxLayout(draft_pane);
  ui::theme_gaps(draft_pane, draft_lay, "space_xs", {"space_xs"});

  auto* draft_hdr = new QLabel(QStringLiteral("Current Manual Draft (Hand-Written)"), draft_pane);
  ui::set_text_role(draft_hdr, "section");
  draft_lay->addWidget(draft_hdr);

  auto* note_row = new QHBoxLayout();
  ui::theme_gaps(draft_pane, note_row, "space_xs");
  draft_note_edit_ = new QLineEdit(draft_pane);
  draft_note_edit_->setCompleter(nullptr);
  draft_note_edit_->setInputMethodHints(Qt::ImhNoPredictiveText | Qt::ImhNoAutoUppercase);
  draft_note_edit_->setPlaceholderText(
      QStringLiteral("Manual tag / phrase to append by hand (autocomplete OFF)…"));
  auto* append_btn = new QPushButton(QStringLiteral("Append +"), draft_pane);
  connect(append_btn, &QPushButton::clicked, this, [this]() {
    if (!draft_note_edit_ || !pos_prompt_edit_) return;
    const QString tag = draft_note_edit_->text().trimmed();
    if (tag.isEmpty()) return;
    QString cur = pos_prompt_edit_->toPlainText().trimmed();
    if (!cur.isEmpty() && !cur.endsWith(QLatin1Char(','))) cur += QStringLiteral(", ");
    else if (!cur.isEmpty()) cur += QLatin1Char(' ');
    cur += tag;
    pos_prompt_edit_->setPlainText(cur);
    draft_note_edit_->clear();
  });
  note_row->addWidget(draft_note_edit_, 1);
  note_row->addWidget(append_btn);
  draft_lay->addLayout(note_row);

  auto* pos_lbl = new QLabel(QStringLiteral("Positive Prompt"), draft_pane);
  pos_prompt_edit_ = new QPlainTextEdit(draft_pane);
  pos_prompt_edit_->setTabChangesFocus(true);
  pos_prompt_edit_->setInputMethodHints(Qt::ImhNoPredictiveText | Qt::ImhNoAutoUppercase);
  pos_prompt_edit_->setPlaceholderText(
      QStringLiteral("Write positive prompt by hand (autocomplete and AI rewrite are OFF)…"));
  connect(pos_prompt_edit_, &QPlainTextEdit::textChanged, this, [this]() {
    prompt_model_.set_positive_draft(pos_prompt_edit_->toPlainText().toStdString());
    refresh_prompt_stats();
    refresh_prompt_diff();
  });
  pos_stats_label_ = new QLabel(draft_pane);
  ui::set_caption(pos_stats_label_, "secondary");

  auto* neg_lbl = new QLabel(QStringLiteral("Negative Prompt"), draft_pane);
  neg_prompt_edit_ = new QPlainTextEdit(draft_pane);
  neg_prompt_edit_->setTabChangesFocus(true);
  neg_prompt_edit_->setInputMethodHints(Qt::ImhNoPredictiveText | Qt::ImhNoAutoUppercase);
  neg_prompt_edit_->setPlaceholderText(
      QStringLiteral("Write negative prompt by hand (autocomplete and AI rewrite are OFF)…"));
  connect(neg_prompt_edit_, &QPlainTextEdit::textChanged, this, [this]() {
    prompt_model_.set_negative_draft(neg_prompt_edit_->toPlainText().toStdString());
    refresh_prompt_stats();
    refresh_prompt_diff();
  });
  neg_stats_label_ = new QLabel(draft_pane);
  ui::set_caption(neg_stats_label_, "secondary");

  draft_lay->addWidget(pos_lbl);
  draft_lay->addWidget(pos_prompt_edit_, 3);
  draft_lay->addWidget(pos_stats_label_);
  draft_lay->addWidget(neg_lbl);
  draft_lay->addWidget(neg_prompt_edit_, 2);
  draft_lay->addWidget(neg_stats_label_);

  // Right pane: Past-run selector, settings/verdict/thumbnail, past prompts, token diff.
  auto* compare_pane = new QWidget(prompt_splitter_);
  auto* compare_lay = new QVBoxLayout(compare_pane);
  ui::theme_gaps(compare_pane, compare_lay, "space_xs", {"space_xs"});

  auto* cmp_hdr = new QLabel(QStringLiteral("Past Run Comparison (experiments/log.jsonl)"), compare_pane);
  ui::set_text_role(cmp_hdr, "section");
  compare_lay->addWidget(cmp_hdr);

  auto* sel_row = new QHBoxLayout();
  ui::theme_gaps(compare_pane, sel_row, "space_xs");
  history_filter_edit_ = new QLineEdit(compare_pane);
  history_filter_edit_->setCompleter(nullptr);
  history_filter_edit_->setInputMethodHints(Qt::ImhNoPredictiveText);
  history_filter_edit_->setMinimumWidth(150);
  history_filter_edit_->setMaximumWidth(210);
  history_filter_edit_->setPlaceholderText(QStringLiteral("Filter workflow/verdict…"));
  connect(history_filter_edit_, &QLineEdit::textChanged, this,
          [this]() { rebuild_past_run_combo(); });

  prev_run_btn_ = new QPushButton(QStringLiteral("<"), compare_pane);
  prev_run_btn_->setToolTip(QStringLiteral("Previous past run"));
  connect(prev_run_btn_, &QPushButton::clicked, this, [this]() {
    if (history_combo_ && history_combo_->currentIndex() > 0) {
      history_combo_->setCurrentIndex(history_combo_->currentIndex() - 1);
    }
  });

  history_combo_ = new QComboBox(compare_pane);
  history_combo_->setEditable(false);
  history_combo_->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
  history_combo_->setMinimumContentsLength(22);
  connect(history_combo_, QOverload<int>::of(&QComboBox::currentIndexChanged), this,
          [this](int combo_idx) {
            if (!history_combo_ || combo_idx < 0) return;
            const int run_idx = history_combo_->itemData(combo_idx).toInt();
            prompt_model_.select_run(run_idx);
            refresh_past_run_comparison();
            refresh_prompt_diff();
          });

  next_run_btn_ = new QPushButton(QStringLiteral(">"), compare_pane);
  next_run_btn_->setToolTip(QStringLiteral("Next past run"));
  connect(next_run_btn_, &QPushButton::clicked, this, [this]() {
    if (history_combo_ && history_combo_->currentIndex() + 1 < history_combo_->count()) {
      history_combo_->setCurrentIndex(history_combo_->currentIndex() + 1);
    }
  });

  sel_row->addWidget(history_filter_edit_);
  sel_row->addWidget(prev_run_btn_);
  sel_row->addWidget(history_combo_, 1);
  sel_row->addWidget(next_run_btn_);
  compare_lay->addLayout(sel_row);

  // Thumbnail + Run settings/verdict card.
  auto* card = new QFrame(compare_pane);
  card->setFrameShape(QFrame::StyledPanel);
  auto* card_lay = new QHBoxLayout(card);
  ui::theme_gaps(card, card_lay, "space_sm", {"space_sm"});

  past_thumb_label_ = new QLabel(QStringLiteral("No run selected"), card);
  past_thumb_label_->setFixedSize(124, 168);
  past_thumb_label_->setAlignment(Qt::AlignCenter);
  past_thumb_label_->setWordWrap(true);
  ui::set_caption(past_thumb_label_, "muted");

  past_meta_label_ = new QLabel(card);
  past_meta_label_->setWordWrap(true);
  past_meta_label_->setAlignment(Qt::AlignLeft | Qt::AlignTop);
  past_meta_label_->setTextInteractionFlags(Qt::TextSelectableByMouse);
  ui::follow_theme(past_meta_label_, QStringLiteral("promptMetaTheme"),
                   [this]() { refresh_past_run_comparison(); });

  card_lay->addWidget(past_thumb_label_);
  card_lay->addWidget(past_meta_label_, 1);
  compare_lay->addWidget(card);

  // Past run prompt views (Positive / Negative tabs).
  auto* past_tabs = new QTabWidget(compare_pane);
  past_pos_view_ = new QPlainTextEdit(past_tabs);
  past_pos_view_->setReadOnly(true);
  past_pos_view_->setPlaceholderText(QStringLiteral("Past run positive prompt will appear here…"));
  past_neg_view_ = new QPlainTextEdit(past_tabs);
  past_neg_view_->setReadOnly(true);
  past_neg_view_->setPlaceholderText(QStringLiteral("Past run negative prompt will appear here…"));
  past_tabs->addTab(past_pos_view_, QStringLiteral("Past Positive"));
  past_tabs->addTab(past_neg_view_, QStringLiteral("Past Negative"));
  compare_lay->addWidget(past_tabs, 2);

  // Token-level added/removed diff against Cross's current manual text.
  auto* diff_hdr = new QLabel(QStringLiteral("Token Diff (Manual Draft vs Past Run)"), compare_pane);
  diff_summary_label_ = new QLabel(compare_pane);
  ui::set_caption(diff_summary_label_, "secondary");
  diff_view_ = new QTextEdit(compare_pane);
  diff_view_->setReadOnly(true);
  ui::follow_theme(diff_view_, QStringLiteral("promptDiffTheme"),
                   [this]() { refresh_prompt_diff(); });

  compare_lay->addWidget(diff_hdr);
  compare_lay->addWidget(diff_summary_label_);
  compare_lay->addWidget(diff_view_, 2);

  prompt_splitter_->addWidget(draft_pane);
  prompt_splitter_->addWidget(compare_pane);
  prompt_splitter_->setSizes({560, 680});
  root->addWidget(prompt_splitter_, 1);

  refresh_prompt_stats();
  rebuild_past_run_combo();
  return page;
}

void WorkbenchWidget::set_workspace_roots(const std::string& repo_root,
                                          const std::string& data_root) {
  repo_root_ = repo_root;
  data_root_ = data_root;
  if (!repo_root_.empty()) reload_repo_prompt_history();
}

void WorkbenchWidget::show_graph_builder() {
  if (workspace_tabs_ && graph_builder_page_) {
    workspace_tabs_->setCurrentWidget(graph_builder_page_);
  }
}

void WorkbenchWidget::show_prompt_workbench() {
  if (workspace_tabs_ && prompt_workbench_page_) {
    workspace_tabs_->setCurrentWidget(prompt_workbench_page_);
  }
}

bool WorkbenchWidget::is_prompt_workbench_active() const {
  return workspace_tabs_ && prompt_workbench_page_ &&
         workspace_tabs_->currentWidget() == prompt_workbench_page_;
}

bool WorkbenchWidget::load_prompt_history_file(const QString& path, QString* error) {
  std::vector<std::string> roots;
  if (!data_root_.empty()) {
    const std::filesystem::path dr(data_root_);
    roots.push_back((dr / "agent-scratch").string());
    roots.push_back((dr / "artlab").string());
    roots.push_back(dr.string());
  }
  if (!repo_root_.empty()) {
    const std::filesystem::path rr(repo_root_);
    roots.push_back((rr / "temp" / "renders").string());
    roots.push_back((rr / "game" / "art" / "concepts").string());
  }
  std::string err;
  if (!prompt_model_.load_history_file(path.toStdString(), roots, &err)) {
    const QString msg = QString::fromStdString(err.empty() ? "No past runs loaded" : err);
    if (error) *error = msg;
    rebuild_past_run_combo();
    set_status(msg, true);
    return false;
  }
  rebuild_past_run_combo();
  set_status(QStringLiteral("Loaded %1 past run(s) from %2")
                 .arg(prompt_model_.past_runs().size())
                 .arg(path));
  return true;
}

bool WorkbenchWidget::reload_repo_prompt_history(QString* error) {
  if (repo_root_.empty()) {
    if (error) *error = QStringLiteral("Repository root is not set");
    return false;
  }
  const std::filesystem::path log_path =
      std::filesystem::path(repo_root_) / "generation" / "output" / "workflows" / "experiments" /
      "log.jsonl";
  std::error_code ec;
  if (!std::filesystem::is_regular_file(log_path, ec)) {
    if (error) {
      *error = QStringLiteral("History log not found: %1")
                   .arg(QString::fromStdString(log_path.string()));
    }
    return false;
  }
  return load_prompt_history_file(QString::fromStdString(log_path.string()), error);
}

void WorkbenchWidget::set_manual_prompts(const QString& positive, const QString& negative) {
  if (pos_prompt_edit_) {
    const QSignalBlocker b(pos_prompt_edit_);
    pos_prompt_edit_->setPlainText(positive);
  }
  if (neg_prompt_edit_) {
    const QSignalBlocker b(neg_prompt_edit_);
    neg_prompt_edit_->setPlainText(negative);
  }
  prompt_model_.set_positive_draft(positive.toStdString());
  prompt_model_.set_negative_draft(negative.toStdString());
  refresh_prompt_stats();
  refresh_prompt_diff();
}

QString WorkbenchWidget::manual_positive_prompt() const {
  return QString::fromStdString(prompt_model_.positive_draft());
}

QString WorkbenchWidget::manual_negative_prompt() const {
  return QString::fromStdString(prompt_model_.negative_draft());
}

QString WorkbenchWidget::positive_stats_text() const {
  return pos_stats_label_ ? pos_stats_label_->text() : QString();
}

QString WorkbenchWidget::negative_stats_text() const {
  return neg_stats_label_ ? neg_stats_label_->text() : QString();
}

QString WorkbenchWidget::prompt_diff_summary_text() const {
  return diff_summary_label_ ? diff_summary_label_->text() : QString();
}

int WorkbenchWidget::past_run_count() const {
  return static_cast<int>(prompt_model_.past_runs().size());
}

bool WorkbenchWidget::select_past_run(int index) {
  if (!prompt_model_.select_run(index)) return false;
  if (history_combo_) {
    const QSignalBlocker b(history_combo_);
    for (int i = 0; i < history_combo_->count(); ++i) {
      if (history_combo_->itemData(i).toInt() == index) {
        history_combo_->setCurrentIndex(i);
        break;
      }
    }
  }
  refresh_past_run_comparison();
  refresh_prompt_diff();
  return true;
}

void WorkbenchWidget::refresh_prompt_stats() {
  if (pos_stats_label_) pos_stats_label_->setText(format_stats_line(prompt_model_.positive_stats()));
  if (neg_stats_label_) neg_stats_label_->setText(format_stats_line(prompt_model_.negative_stats()));
}

void WorkbenchWidget::rebuild_past_run_combo() {
  if (!history_combo_) return;
  const int prev_selected = prompt_model_.selected_run_index();
  const std::string query =
      history_filter_edit_ ? history_filter_edit_->text().toStdString() : std::string();
  const std::vector<int> indices = prompt_model_.filter_run_indices(query);

  {
    const QSignalBlocker b(history_combo_);
    history_combo_->clear();
    int restore_combo_idx = -1;
    for (int run_idx : indices) {
      const auto& r = prompt_model_.past_runs()[static_cast<std::size_t>(run_idx)];
      const QString verdict = r.verdict.empty() ? QStringLiteral("unrated")
                                                : QString::fromStdString(r.verdict);
      const QString wf = r.workflow_path.empty() ? QString::fromStdString(r.id)
                                                 : QString::fromStdString(r.workflow_path);
      QString label = QStringLiteral("[%1] %2").arg(verdict, wf);
      if (!r.timestamp.empty()) {
        label += QStringLiteral(" · %1").arg(QString::fromStdString(r.timestamp.substr(0, 19)));
      }
      history_combo_->addItem(label, run_idx);
      if (run_idx == prev_selected) restore_combo_idx = history_combo_->count() - 1;
    }
    if (history_combo_->count() > 0) {
      const int target_combo = restore_combo_idx >= 0 ? restore_combo_idx : 0;
      history_combo_->setCurrentIndex(target_combo);
      prompt_model_.select_run(history_combo_->itemData(target_combo).toInt());
    } else {
      prompt_model_.select_run(-1);
    }
  }
  refresh_past_run_comparison();
  refresh_prompt_diff();
}

void WorkbenchWidget::refresh_past_run_comparison() {
  if (!past_thumb_label_ || !past_meta_label_ || !past_pos_view_ || !past_neg_view_) return;
  if (prev_run_btn_ && history_combo_) {
    prev_run_btn_->setEnabled(history_combo_->currentIndex() > 0);
  }
  if (next_run_btn_ && history_combo_) {
    next_run_btn_->setEnabled(history_combo_->currentIndex() >= 0 &&
                              history_combo_->currentIndex() + 1 < history_combo_->count());
  }

  const PastPromptRun* run = prompt_model_.selected_run();
  if (!run) {
    past_thumb_label_->setPixmap(QPixmap());
    past_thumb_label_->setText(QStringLiteral("No past run\nloaded"));
    past_meta_label_->setText(QStringLiteral(
        "<i>Open <code>generation/output/workflows/experiments/log.jsonl</code> to compare past "
        "prompts, sampler settings, verdicts, and thumbnails beside your manual draft.</i>"));
    past_pos_view_->clear();
    past_neg_view_->clear();
    return;
  }

  bool loaded_thumb = false;
  if (!run->thumbnail_path.empty()) {
    QPixmap px(QString::fromStdString(run->thumbnail_path));
    if (!px.isNull()) {
      past_thumb_label_->setText(QString());
      past_thumb_label_->setPixmap(
          px.scaled(past_thumb_label_->size(), Qt::KeepAspectRatio, Qt::SmoothTransformation));
      loaded_thumb = true;
    }
  }
  if (!loaded_thumb) {
    past_thumb_label_->setPixmap(QPixmap());
    const QString out_name = run->outputs.empty()
                                 ? QStringLiteral("none")
                                 : QString::fromStdString(run->outputs.front());
    past_thumb_label_->setText(QStringLiteral("No local PNG\n%1").arg(out_name));
  }

  const QColor accent_col = ui::theme_color(past_meta_label_, QStringLiteral("accent"));
  const QColor muted_col = ui::theme_color(past_meta_label_, QStringLiteral("text_secondary"));
  const QColor ok_col = ui::theme_color(past_meta_label_, QStringLiteral("ok"));
  const QColor warn_col = ui::theme_color(past_meta_label_, QStringLiteral("warn"));
  const QColor err_col = ui::theme_color(past_meta_label_, QStringLiteral("error"));

  QColor verdict_col = accent_col;
  if (run->verdict.find("reject") != std::string::npos) {
    verdict_col = err_col;
  } else if (run->verdict.find("breakthrough") != std::string::npos ||
             run->verdict == "accepted" || run->verdict == "keep") {
    verdict_col = ok_col;
  } else if (run->verdict == "parked" || run->verdict == "superseded") {
    verdict_col = warn_col;
  }

  const QString sampler_line = QStringLiteral("%1 · %2 steps · CFG %3%4")
                                   .arg(run->sampler.empty() ? QStringLiteral("—")
                                                             : QString::fromStdString(run->sampler))
                                   .arg(run->steps)
                                   .arg(run->cfg, 0, 'f', 1)
                                   .arg(run->scheduler.empty()
                                            ? QString()
                                            : QStringLiteral(" · ") +
                                                  QString::fromStdString(run->scheduler));
  const QString seed_txt =
      run->seed.empty() ? QStringLiteral("—") : QString::fromStdString(run->seed);
  const QString verdict_txt =
      run->verdict.empty() ? QStringLiteral("unrated") : QString::fromStdString(run->verdict);

  QString meta_html;
  meta_html += QStringLiteral("<div><b>Workflow:</b> %1</div>")
                   .arg(html_escaped(run->workflow_path.empty() ? run->id : run->workflow_path));
  if (!run->backbone.empty()) {
    meta_html += QStringLiteral("<div><b>Backbone:</b> %1</div>").arg(html_escaped(run->backbone));
  }
  meta_html += QStringLiteral("<div><b>Sampler:</b> %1 &nbsp;|&nbsp; <b>Seed:</b> %2</div>")
                   .arg(sampler_line.toHtmlEscaped(), seed_txt.toHtmlEscaped());
  meta_html +=
      QStringLiteral("<div><b>Verdict:</b> <b style='color:%1;'>%2</b>")
          .arg(verdict_col.name(), verdict_txt.toHtmlEscaped());
  if (run->runtime_s > 0.0 || run->peak_vram_mib > 0) {
    meta_html += QStringLiteral(" &nbsp;<span style='color:%1;'>(%2s · %3 MiB)</span>")
                     .arg(muted_col.name())
                     .arg(run->runtime_s, 0, 'f', 2)
                     .arg(run->peak_vram_mib);
  }
  meta_html += QStringLiteral("</div>");
  if (!run->changes.empty()) {
    meta_html += QStringLiteral("<div style='margin-top:4px;'><b>Changes:</b> %1</div>")
                     .arg(html_escaped(run->changes));
  }
  if (!run->wins.empty()) {
    meta_html += QStringLiteral("<div><b style='color:%1;'>Wins:</b> %2</div>")
                     .arg(ok_col.name(), html_escaped(run->wins));
  }
  if (!run->gaps.empty()) {
    meta_html += QStringLiteral("<div><b style='color:%1;'>Gaps:</b> %2</div>")
                     .arg(err_col.name(), html_escaped(run->gaps));
  }
  past_meta_label_->setText(meta_html);

  past_pos_view_->setPlainText(QString::fromStdString(run->positive_prompt));
  past_neg_view_->setPlainText(QString::fromStdString(run->negative_prompt));
}

void WorkbenchWidget::refresh_prompt_diff() {
  if (!diff_summary_label_ || !diff_view_) return;
  const PastPromptRun* run = prompt_model_.selected_run();
  if (!run) {
    diff_summary_label_->setText(
        QStringLiteral("Select a past run to view token-level added/removed diff."));
    diff_view_->clear();
    return;
  }

  const PromptTokenDiff pos_diff = prompt_model_.diff_positive_against_selected();
  const PromptTokenDiff neg_diff = prompt_model_.diff_negative_against_selected();
  diff_summary_label_->setText(
      QStringLiteral("Positive: +%1 added / -%2 removed / =%3 kept   |   Negative: +%4 / -%5")
          .arg(pos_diff.added.size())
          .arg(pos_diff.removed.size())
          .arg(pos_diff.unchanged.size())
          .arg(neg_diff.added.size())
          .arg(neg_diff.removed.size()));

  const QColor ok_col = ui::theme_color(diff_view_, QStringLiteral("ok"));
  const QColor err_col = ui::theme_color(diff_view_, QStringLiteral("error"));
  const QColor muted_col = ui::theme_color(diff_view_, QStringLiteral("text_secondary"));

  QString html;
  html += render_diff_section_html(QStringLiteral("Positive Prompt Diff"), pos_diff, ok_col,
                                   err_col, muted_col);
  html += QStringLiteral("<hr/>");
  html += render_diff_section_html(QStringLiteral("Negative Prompt Diff"), neg_diff, ok_col,
                                   err_col, muted_col);
  diff_view_->setHtml(html);
}

void WorkbenchWidget::on_load_prompt_history_clicked() {
  const QString start_dir =
      repo_root_.empty()
          ? QString()
          : QString::fromStdString((std::filesystem::path(repo_root_) / "generation" / "output" /
                                    "workflows" / "experiments")
                                       .string());
  const QString path = QFileDialog::getOpenFileName(
      this, QStringLiteral("Open Experiments Run Log (log.jsonl)"), start_dir,
      QStringLiteral("JSON Lines (*.jsonl);;All Files (*)"));
  if (!path.isEmpty()) load_prompt_history_file(path);
}

void WorkbenchWidget::on_copy_past_prompts_clicked() {
  if (!prompt_model_.copy_selected_to_draft(true, true)) {
    set_status(QStringLiteral("Select a past run first"), true);
    return;
  }
  set_manual_prompts(QString::fromStdString(prompt_model_.positive_draft()),
                     QString::fromStdString(prompt_model_.negative_draft()));
  set_status(QStringLiteral("Copied selected past run prompts into manual draft"));
}

WorkbenchScreen::WorkbenchScreen(QWidget* parent) : widget_(new WorkbenchWidget(parent)) {}

rp::dashboard::ScreenDescriptor WorkbenchScreen::descriptor() const {
  return {
      "workbench",
      "Graph Builder",
      "Creation & Pipeline",
      "ML-model & solver node editor validated against L0 rp-component@1 with L2 dry-run & export",
  };
}

QWidget* WorkbenchScreen::widget() { return widget_; }

void WorkbenchScreen::attach(const rp::dashboard::ScreenContext& ctx) {
  if (ctx.set_status) widget_->set_status_callback(ctx.set_status);
  if (ctx.api) widget_->set_api_client(ctx.api);
  widget_->set_workspace_roots(ctx.repo_root, ctx.data_root);
}

void WorkbenchScreen::on_activated(const rp::dashboard::NavigationRequest& request) {
  const auto it = request.params.find("tab");
  if (it != request.params.end()) {
    if (it->second == "prompt" || it->second == "manual") {
      widget_->show_prompt_workbench();
    } else if (it->second == "graph") {
      widget_->show_graph_builder();
    }
  }
}

std::vector<rp::dashboard::ScreenCommand> WorkbenchScreen::commands() {
  return {
      {"workbench.prompt", "Graph Builder: Open Prompt Workbench (Manual)", "Graph Builder", "",
       "prompt manual hand-written diff history", [this]() { widget_->show_prompt_workbench(); }},
      {"workbench.graph", "Graph Builder: Open Node Graph", "Graph Builder", "",
       "graph node canvas", [this]() { widget_->show_graph_builder(); }},
      {"workbench.mode.ml", "Graph Builder: ML Model mode", "Graph Builder", "",
       "ml model layer dag", [this]() { widget_->set_mode(WorkbenchMode::MlModel, true); }},
      {"workbench.mode.solver", "Graph Builder: Solver mode", "Graph Builder", "",
       "solver optim alns cuts", [this]() { widget_->set_mode(WorkbenchMode::Solver, true); }},
      {"workbench.run", "Graph Builder: Run graph (dry-run)", "Graph Builder", "",
       "run dry launch l2", [this]() { widget_->run_graph(); }},
      {"workbench.undo", "Graph Builder: Undo", "Graph Builder", "Ctrl+Z",
       "undo history", [this]() { widget_->undo(); }},
      {"workbench.redo", "Graph Builder: Redo", "Graph Builder", "Ctrl+Shift+Z",
       "redo history", [this]() { widget_->redo(); }},
      {"workbench.group", "Graph Builder: Group selected nodes", "Graph Builder", "Ctrl+G",
       "group subgraph", [this]() { widget_->group_selected(); }},
      {"workbench.ungroup", "Graph Builder: Ungroup sub-graph", "Graph Builder", "Ctrl+Shift+G",
       "ungroup subgraph", [this]() { widget_->ungroup_selected(); }},
      {"workbench.validate", "Graph Builder: Validate L0 graph", "Graph Builder", "",
       "validate l0 spec", [this]() { widget_->validate_now(); }},
      {"workbench.layout", "Graph Builder: Auto-layout graph", "Graph Builder", "",
       "layout fit", [this]() { widget_->auto_layout_graph(); }},
  };
}

std::vector<rp::dashboard::ShortcutHint> WorkbenchScreen::shortcuts() const {
  return {
      {"Ctrl+Z / Ctrl+Shift+Z", "Undo / Redo graph edits", "Graph Builder"},
      {"Ctrl+C / Ctrl+V", "Copy / Paste selected nodes & internal edges", "Graph Builder"},
      {"Ctrl+G / Ctrl+Shift+G", "Group / Ungroup sub-graph", "Graph Builder"},
      {"Del", "Delete selected node(s), edge, or group", "Graph Builder"},
      {"Wheel", "Zoom canvas in or out", "Graph Builder"},
  };
}

void WorkbenchScreen::on_layout_reset() { widget_->reset_layout_state(); }

}  // namespace rp::dashboard::workbench
