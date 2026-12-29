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
#include "ui/theme/theme_metrics.hpp"

#include "workbench_widget_detail.hpp"

namespace rp::dashboard::workbench {

void WorkbenchWidget::rebuild_palette() {
  palette_list_->clear();
  const QString filter = palette_search_->text().trimmed().toLower();
  for (const auto& c : catalog_.components) {
    const bool matches_mode = (graph_.mode == WorkbenchMode::MlModel) ? is_graph_kind(c.kind)
                                                                      : is_solver_kind(c.kind);
    if (!matches_mode) continue;
    const QString label = QString::fromStdString(c.name + " [" + kind_to_string(c.kind) + "]");
    if (!filter.isEmpty() && !label.toLower().contains(filter) &&
        !QString::fromStdString(c.id).toLower().contains(filter)) {
      continue;
    }
    auto* item = new QListWidgetItem(label, palette_list_);
    item->setData(Qt::UserRole, QString::fromStdString(c.id));
    item->setToolTip(QString::fromStdString(c.factory + "\n" + c.description));
  }
}

void WorkbenchWidget::rebuild_inspector() {
  auto* form = qobject_cast<QFormLayout*>(param_container_->layout());
  if (!form) {
    if (QLayout* old_layout = param_container_->layout()) {
      while (old_layout->count() > 0) {
        QLayoutItem* child = old_layout->takeAt(0);
        if (!child) break;
        delete child->widget();
        delete child;
      }
      delete old_layout;
    }
    form = new QFormLayout(param_container_);
    ui::theme_gaps(param_container_, form, "space_sm", {"space_sm"});
  } else {
    // QFormLayout::takeAt(0) on an empty form prints "Invalid index 0".
    // removeRow(0) drops the label and field together while rows remain.
    while (form->rowCount() > 0) form->removeRow(0);
  }

  GraphNode* node = graph_.find_node_mut(selected_node_id_);
  if (!node) {
    node_header_label_->setText(QStringLiteral("Select a node to edit L0 parameters"));
    return;
  }
  const ComponentSpec* spec = catalog_.find(node->component_id);
  if (!spec) {
    node_header_label_->setText(
        QString::fromStdString("Unknown component: " + node->component_id));
    return;
  }

  node_header_label_->setText(QString::fromStdString(
      node->label + " (" + node->id + " · " + kind_to_string(spec->kind) + ")\n" + spec->factory));

  auto* lbl_edit = new QLineEdit(QString::fromStdString(node->label), param_container_);
  const std::string nid = node->id;
  connect(lbl_edit, &QLineEdit::editingFinished, this, [this, nid, lbl_edit]() {
    if (auto* n = graph_.find_node_mut(nid)) {
      const std::string next = lbl_edit->text().toStdString();
      if (n->label != next) {
        push_undo_snapshot("Rename node");
        n->label = next;
        canvas_->rebuild();
        canvas_->select_node(nid);
      }
    }
  });
  form->addRow(QStringLiteral("Label"), lbl_edit);

  for (const auto& p : spec->params) {
    const JsonValue cur = node->params.count(p.name)
                              ? node->params[p.name]
                              : p.default_value.value_or(JsonValue::make_null());
    const std::string pname = p.name;

    if (p.type == ParamType::Int) {
      auto* spin = new QSpinBox(param_container_);
      spin->setMinimum(p.low.has_value() ? static_cast<int>(*p.low)
                                         : std::numeric_limits<int>::min());
      spin->setMaximum(p.high.has_value() ? static_cast<int>(*p.high)
                                          : std::numeric_limits<int>::max());
      if (p.step.has_value()) spin->setSingleStep(std::max(1, static_cast<int>(*p.step)));
      spin->setValue(static_cast<int>(cur.as_number(p.low.value_or(0.0))));
      connect(spin, QOverload<int>::of(&QSpinBox::valueChanged), this, [this, nid, pname](int v) {
        if (auto* n = graph_.find_node_mut(nid)) {
          push_undo_snapshot("Edit param " + pname);
          n->params[pname] = JsonValue::make_int(v);
          refresh_validation_and_preview();
        }
      });
      form->addRow(QString::fromStdString(p.name), spin);
    } else if (p.type == ParamType::Float) {
      auto* spin = new QDoubleSpinBox(param_container_);
      spin->setDecimals(6);
      spin->setMinimum(p.low.value_or(-1e9));
      spin->setMaximum(p.high.value_or(1e9));
      if (p.step.has_value()) spin->setSingleStep(*p.step);
      spin->setValue(cur.as_number(p.low.value_or(0.0)));
      connect(spin, QOverload<double>::of(&QDoubleSpinBox::valueChanged), this,
              [this, nid, pname](double v) {
                if (auto* n = graph_.find_node_mut(nid)) {
                  push_undo_snapshot("Edit param " + pname);
                  n->params[pname] = JsonValue::make_double(v);
                  refresh_validation_and_preview();
                }
              });
      form->addRow(QString::fromStdString(p.name), spin);
    } else if (p.type == ParamType::Bool) {
      auto* cb = new QCheckBox(param_container_);
      cb->setChecked(cur.is_bool() ? cur.bool_val : false);
      connect(cb, &QCheckBox::toggled, this, [this, nid, pname](bool v) {
        if (auto* n = graph_.find_node_mut(nid)) {
          push_undo_snapshot("Edit param " + pname);
          n->params[pname] = JsonValue::make_bool(v);
          refresh_validation_and_preview();
        }
      });
      form->addRow(QString::fromStdString(p.name), cb);
    } else if (p.type == ParamType::Categorical) {
      auto* combo = new QComboBox(param_container_);
      int cur_idx = 0;
      for (std::size_t i = 0; i < p.choices.size(); ++i) {
        const std::string txt =
            p.choices[i].is_string() ? p.choices[i].str_val : dump_json(p.choices[i], 0);
        combo->addItem(QString::fromStdString(txt));
        if (cur.is_string() && p.choices[i].is_string() && cur.str_val == p.choices[i].str_val) {
          cur_idx = static_cast<int>(i);
        }
      }
      combo->setCurrentIndex(cur_idx);
      connect(combo, QOverload<int>::of(&QComboBox::currentIndexChanged), this,
              [this, nid, pname, choices = p.choices](int idx) {
                if (idx < 0 || static_cast<std::size_t>(idx) >= choices.size()) return;
                if (auto* n = graph_.find_node_mut(nid)) {
                  push_undo_snapshot("Edit param " + pname);
                  n->params[pname] = choices[static_cast<std::size_t>(idx)];
                  refresh_validation_and_preview();
                }
              });
      form->addRow(QString::fromStdString(p.name), combo);
    } else {
      auto* edit = new QLineEdit(QString::fromStdString(cur.is_string() ? cur.str_val : ""),
                                 param_container_);
      connect(edit, &QLineEdit::editingFinished, this, [this, nid, pname, edit]() {
        if (auto* n = graph_.find_node_mut(nid)) {
          push_undo_snapshot("Edit param " + pname);
          n->params[pname] = JsonValue::make_string(edit->text().toStdString());
          refresh_validation_and_preview();
        }
      });
      form->addRow(QString::fromStdString(p.name), edit);
    }
  }
}

void WorkbenchWidget::refresh_validation_and_preview() {
  issues_ = validate_graph(graph_, catalog_);
  issues_list_->clear();
  int err_count = 0;
  for (const auto& iss : issues_) {
    const bool is_err = (iss.severity == IssueSeverity::Error);
    if (is_err) ++err_count;
    QString text = QStringLiteral("[%1] %2: %3")
                       .arg(is_err ? QStringLiteral("ERROR") : QStringLiteral("WARN"),
                            QString::fromStdString(iss.path), QString::fromStdString(iss.message));
    if (!iss.hint.empty()) {
      text += QStringLiteral("\n  Hint: %1").arg(QString::fromStdString(iss.hint));
    }
    auto* item = new QListWidgetItem(text, issues_list_);
    item->setData(Qt::UserRole, QString::fromStdString(iss.node_id));
    item->setForeground(is_err ? QColor("#e06c75") : QColor("#e5c07b"));
  }
  right_tabs_->setTabText(1, QStringLiteral("Issues (%1)").arg(issues_.size()));
  export_btn_->setEnabled(err_count == 0);
  if (run_btn_) run_btn_->setEnabled(err_count == 0);

  ExportOptions opts;
  opts.run_name = run_name_edit_->text().trimmed().toStdString();
  auto exp = export_l2_config(graph_, catalog_, opts);
  if (exp.ok) {
    export_preview_->setPlainText(QString::fromStdString(exp.json_text));
  } else {
    export_preview_->setPlainText(
        QStringLiteral("// Export blocked: resolve %1 L0 validation error(s) first.")
            .arg(err_count));
  }
}

const std::vector<ValidationIssue>& WorkbenchWidget::validate_now() {
  refresh_validation_and_preview();
  const bool errs = has_errors(issues_);
  set_status(errs ? QStringLiteral("Validation failed (%1 issue(s))").arg(issues_.size())
                  : QStringLiteral("L0 validation OK (%1 warning(s))").arg(issues_.size()),
             errs);
  return issues_;
}

std::string WorkbenchWidget::add_component_node(const std::string& component_id) {
  const ComponentSpec* spec = catalog_.find(component_id);
  if (!spec) {
    set_status(QStringLiteral("Unknown component '%1'").arg(QString::fromStdString(component_id)),
               true);
    return "";
  }
  push_undo_snapshot("Add " + spec->name);
  const std::string id = graph_.next_node_id();
  const double offset = static_cast<double>(graph_.nodes.size()) * 32.0;
  graph_.nodes.push_back(make_node_from_spec(*spec, id, 60.0 + offset, 60.0 + offset));
  selected_node_id_ = id;
  canvas_->rebuild();
  canvas_->select_node(id);
  rebuild_inspector();
  refresh_validation_and_preview();
  set_status(QStringLiteral("Added node %1 (%2)")
                 .arg(QString::fromStdString(id), QString::fromStdString(spec->name)));
  return id;
}

bool WorkbenchWidget::connect_nodes(const std::string& from_node, const std::string& from_port,
                                    const std::string& to_node, const std::string& to_port,
                                    QString* error) {
  const GraphNode* fn = graph_.find_node(from_node);
  const GraphNode* tn = graph_.find_node(to_node);
  if (!fn || !tn) {
    if (error) *error = QStringLiteral("Cannot connect: unknown node");
    return false;
  }
  const ComponentSpec* fs = catalog_.find(fn->component_id);
  const ComponentSpec* ts = catalog_.find(tn->component_id);
  if (!fs || !ts) {
    if (error) *error = QStringLiteral("Cannot connect: unknown component spec");
    return false;
  }

  GraphEdge edge;
  edge.id = graph_.next_edge_id();
  edge.from_node = from_node;
  edge.to_node = to_node;
  if (graph_.mode == WorkbenchMode::MlModel) {
    edge.from_port = from_port;
    edge.to_port = to_port;
  } else {
    edge.role = default_solver_role(ts->kind);
  }

  WorkbenchGraph trial = graph_;
  trial.edges.push_back(edge);
  auto trial_issues = validate_graph(trial, catalog_);
  for (const auto& iss : trial_issues) {
    if (iss.severity == IssueSeverity::Error &&
        (iss.edge_id == edge.id || iss.message.find("cycle") != std::string::npos)) {
      if (error) {
        *error = QString::fromStdString(iss.message + (iss.hint.empty() ? "" : " — " + iss.hint));
      }
      return false;
    }
  }

  push_undo_snapshot("Connect " + from_node + " -> " + to_node);
  graph_.edges.push_back(std::move(edge));
  canvas_->rebuild();
  refresh_validation_and_preview();
  set_status(QStringLiteral("Connected %1 -> %2")
                 .arg(QString::fromStdString(from_node), QString::fromStdString(to_node)));
  return true;
}

void WorkbenchWidget::delete_selected() {
  auto nids = canvas_->selected_node_ids();
  if (!nids.empty()) {
    push_undo_snapshot("Delete nodes");
    std::set<std::string> del_set(nids.begin(), nids.end());
    graph_.nodes.erase(
        std::remove_if(graph_.nodes.begin(), graph_.nodes.end(),
                       [&](const GraphNode& n) { return del_set.count(n.id) > 0; }),
        graph_.nodes.end());
    graph_.edges.erase(
        std::remove_if(graph_.edges.begin(), graph_.edges.end(),
                       [&](const GraphEdge& e) {
                         return del_set.count(e.from_node) > 0 || del_set.count(e.to_node) > 0;
                       }),
        graph_.edges.end());
    prune_empty_groups(graph_);
    selected_node_id_.clear();
    canvas_->rebuild();
    rebuild_inspector();
    refresh_validation_and_preview();
    set_status(QStringLiteral("Deleted %1 node(s)").arg(nids.size()));
    return;
  }
  const std::string eid = canvas_->selected_edge_id();
  if (!eid.empty()) {
    push_undo_snapshot("Delete edge");
    graph_.edges.erase(
        std::remove_if(graph_.edges.begin(), graph_.edges.end(),
                       [&](const GraphEdge& e) { return e.id == eid; }),
        graph_.edges.end());
    canvas_->rebuild();
    refresh_validation_and_preview();
    set_status(QStringLiteral("Deleted edge %1").arg(QString::fromStdString(eid)));
    return;
  }
  const std::string gid = canvas_->selected_group_id();
  if (!gid.empty()) {
    ungroup_selected();
  }
}

bool WorkbenchWidget::is_dry_run_default() const {
  return dry_run_cb_ ? dry_run_cb_->isChecked() : true;
}

void WorkbenchWidget::set_dry_run(bool dry_run) {
  if (dry_run_cb_) dry_run_cb_->setChecked(dry_run);
}

bool WorkbenchWidget::run_graph(QString* error) {
  const bool dry_run = is_dry_run_default();
  ExportOptions opts;
  opts.run_name = run_name_edit_->text().trimmed().toStdString();
  auto payload = build_l2_launch_payload(graph_, catalog_, opts, dry_run, /*gpu=*/false);
  refresh_validation_and_preview();
  if (!payload.ok) {
    const QString msg = QStringLiteral("Cannot run: fix L0 validation errors first");
    if (error) *error = msg;
    set_status(msg, true);
    return false;
  }

  active_log_lines_.clear();
  run_log_view_->clear();
  right_tabs_->setCurrentWidget(run_log_view_);

  // Set all nodes to Queued immediately for crisp visual feedback.
  apply_run_status("queued", {});

  if (api_ != nullptr) {
    QJsonParseError jerr{};
    const QJsonDocument doc =
        QJsonDocument::fromJson(QByteArray::fromStdString(payload.json_text), &jerr);
    if (jerr.error != QJsonParseError::NoError || !doc.isObject()) {
      const QString msg = QStringLiteral("Internal JSON error building L2 launch payload");
      if (error) *error = msg;
      set_status(msg, true);
      return false;
    }
    // Stop stays off until this submit's run id is known. Clear any previous id
    // so a Stop during submit cannot target the old run.
    active_run_id_.clear();
    if (poll_timer_) poll_timer_->stop();
    if (stop_btn_) stop_btn_->setEnabled(false);
    set_status(dry_run ? QStringLiteral("Submitting dry-run to /workbench/runs…")
                       : QStringLiteral("Submitting run to /workbench/runs…"));
    if (poll_timer_) poll_timer_->stop();
    active_run_id_.clear();
    setProperty("workbenchLaunchPending", true);
    setProperty("workbenchStopAfterLaunch", false);
    QPointer<WorkbenchWidget> guard(this);
    api_->post_json(QStringLiteral("/workbench/runs"), doc.object(),
                    [guard](const rp::dashboard::ApiResponse& resp) {
                      if (!guard) return;
                      const bool stop_after =
                          guard->property("workbenchStopAfterLaunch").toBool();
                      guard->setProperty("workbenchLaunchPending", false);
                      guard->setProperty("workbenchStopAfterLaunch", false);
                      if (!resp.ok || !resp.json.isObject()) {
                        guard->apply_run_status("failed", {});
                        guard->run_log_view_->appendPlainText(
                            QStringLiteral("Launch failed: %1").arg(resp.error));
                        guard->set_status(QStringLiteral("Launch failed: %1").arg(resp.error),
                                          true);
                        if (guard->stop_btn_) guard->stop_btn_->setEnabled(false);
                        return;
                      }
                      const QJsonObject obj = resp.json.object();
                      const QJsonObject run_obj =
                          obj.contains("run") ? obj.value("run").toObject() : obj;
                      guard->active_run_id_ = run_obj.value("id").toString();
                      const std::string st =
                          run_obj.value("status").toString(QStringLiteral("queued")).toStdString();
                      guard->run_log_view_->appendPlainText(
                          QStringLiteral("Started run %1 (status=%2)")
                              .arg(guard->active_run_id_, QString::fromStdString(st)));
                      guard->apply_run_status(st, guard->active_log_lines_);
                      if (stop_after && !guard->active_run_id_.isEmpty()) {
                        guard->stop_run();
                        return;
                      }
                      if (!guard->active_run_id_.isEmpty() && !is_terminal_status(st)) {
                        guard->poll_timer_->start();
                        if (guard->stop_btn_) guard->stop_btn_->setEnabled(true);
                      } else if (guard->stop_btn_) {
                        guard->stop_btn_->setEnabled(false);
                      }
                    });
    return true;
  }

  // Offline / detached fallback: deterministic local dry-run stepping every node in topo order.
  if (!dry_run) {
    const QString msg =
        QStringLiteral("Control server not attached; enable Dry-Run or connect to the control server (default :8878)");
    if (error) *error = msg;
    apply_run_status("failed", {});
    set_status(msg, true);
    return false;
  }

  const auto order = topological_order(graph_);
  active_log_lines_.push_back("[workbench] offline dry-run validated against L0 rp-component@1");
  for (const auto& nid : order) {
    active_log_lines_.push_back("[node:" + nid + "] running");
    active_log_lines_.push_back("[node:" + nid + "] done");
  }
  apply_run_status("done", active_log_lines_);
  for (const auto& line : active_log_lines_) {
    run_log_view_->appendPlainText(QString::fromStdString(line));
  }
  set_status(QStringLiteral("Dry-run complete (%1 node(s) OK)").arg(order.size()));
  return true;
}

void WorkbenchWidget::stop_run() {
  poll_timer_->stop();
  if (stop_btn_) stop_btn_->setEnabled(false);
  if (api_ != nullptr && !active_run_id_.isEmpty()) {
    const QString path = QStringLiteral("/workbench/runs/%1/stop").arg(active_run_id_);
    QPointer<WorkbenchWidget> guard(this);
    api_->post_json(path, QJsonObject(), [guard](const rp::dashboard::ApiResponse&) {
      if (!guard) return;
      guard->apply_run_status("cancelled", guard->active_log_lines_);
      guard->set_status(QStringLiteral("Run stop requested"));
    });
    return;
  }
  if (api_ != nullptr && property("workbenchLaunchPending").toBool()) {
    // The launch POST has not stored a run id yet. Remember the stop so the
    // reply can post /workbench/runs/{id}/stop instead of leaving the server run.
    setProperty("workbenchStopAfterLaunch", true);
    apply_run_status("cancelled", active_log_lines_);
    set_status(QStringLiteral("Run cancelled"));
    return;
  }
  apply_run_status("cancelled", active_log_lines_);
  set_status(QStringLiteral("Run cancelled"));
}

}  // namespace rp::dashboard::workbench
