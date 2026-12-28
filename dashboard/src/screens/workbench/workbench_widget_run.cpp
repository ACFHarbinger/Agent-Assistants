#include "screens/workbench/workbench_widget.hpp"

#include <QCheckBox>
#include <QComboBox>
#include <QDoubleSpinBox>
#include <QFile>
#include <QFileDialog>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QPlainTextEdit>
#include <QPointer>
#include <QPushButton>
#include <QSaveFile>
#include <QScrollArea>
#include <QSignalBlocker>
#include <QSpinBox>
#include <QSplitter>
#include <QTabWidget>
#include <QTimer>
#include <QVBoxLayout>

#include <algorithm>
#include <cmath>
#include <limits>
#include <set>

#include "screens/workbench/workbench_canvas.hpp"

#include "net/api_client.hpp"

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
  if (palette_search_) palette_search_->clear();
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
}

std::vector<rp::dashboard::ScreenCommand> WorkbenchScreen::commands() {
  return {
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
