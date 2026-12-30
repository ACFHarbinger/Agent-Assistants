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

WorkbenchWidget::WorkbenchWidget(QWidget* parent)
    : QWidget(parent), catalog_(make_starter_catalog()) {
  poll_timer_ = new QTimer(this);
  poll_timer_->setInterval(500);
  connect(poll_timer_, &QTimer::timeout, this, &WorkbenchWidget::poll_active_run);

  build_ui();
  load_starter_graph(WorkbenchMode::MlModel);
}

void WorkbenchWidget::set_status_callback(std::function<void(const std::string&)> cb) {
  status_cb_ = std::move(cb);
}

void WorkbenchWidget::set_api_client(rp::dashboard::ApiClient* api) { api_ = api; }

void WorkbenchWidget::build_ui() {
  auto* root = new QVBoxLayout(this);
  ui::theme_gaps(this, root, "space_xs", {"space_sm"});

  workspace_tabs_ = new QTabWidget(this);
  graph_builder_page_ = new QWidget(workspace_tabs_);
  auto* graph_root = new QVBoxLayout(graph_builder_page_);
  ui::theme_gaps(graph_builder_page_, graph_root, "space_sm", {"space_sm"});

  // Top toolbar row 1: Mode, Run name, File I/O, Run/Stop.
  auto* bar = new QHBoxLayout();
  ui::theme_gaps(graph_builder_page_, bar, "space_sm");

  auto* mode_lbl = new QLabel(QStringLiteral("Mode:"), graph_builder_page_);
  mode_combo_ = new QComboBox(graph_builder_page_);
  mode_combo_->addItem(QStringLiteral("ML Model (DAG)"), static_cast<int>(WorkbenchMode::MlModel));
  mode_combo_->addItem(QStringLiteral("Solver (Composition)"),
                       static_cast<int>(WorkbenchMode::Solver));
  connect(mode_combo_, QOverload<int>::of(&QComboBox::currentIndexChanged), this,
          &WorkbenchWidget::on_mode_combo_changed);

  auto* run_lbl = new QLabel(QStringLiteral("Run name:"), graph_builder_page_);
  run_name_edit_ = new QLineEdit(graph_builder_page_);
  run_name_edit_->setMaximumWidth(180);
  run_name_edit_->setPlaceholderText(QStringLiteral("workbench_run"));
  connect(run_name_edit_, &QLineEdit::textChanged, this, [this](const QString& txt) {
    graph_.name = txt.trimmed().toStdString();
    refresh_validation_and_preview();
  });

  auto* catalog_btn = new QPushButton(QStringLiteral("Catalog…"), graph_builder_page_);
  catalog_btn->setToolTip(QStringLiteral("Load L0 rp-component-catalog@1 JSON"));
  connect(catalog_btn, &QPushButton::clicked, this, &WorkbenchWidget::on_load_catalog_clicked);

  auto* open_btn = new QPushButton(QStringLiteral("Open…"), graph_builder_page_);
  connect(open_btn, &QPushButton::clicked, this, &WorkbenchWidget::on_open_graph_clicked);

  auto* save_btn = new QPushButton(QStringLiteral("Save…"), graph_builder_page_);
  connect(save_btn, &QPushButton::clicked, this, &WorkbenchWidget::on_save_graph_clicked);

  auto* starter_btn = new QPushButton(QStringLiteral("Starter"), graph_builder_page_);
  starter_btn->setToolTip(QStringLiteral("Load starter example graph for the active mode"));
  connect(starter_btn, &QPushButton::clicked, this, [this]() { load_starter_graph(graph_.mode); });

  dry_run_cb_ = new QCheckBox(QStringLiteral("Dry-Run"), graph_builder_page_);
  dry_run_cb_->setChecked(true);
  dry_run_cb_->setToolTip(QStringLiteral("Run dry-run by default (no GPU, no side effects)"));

  run_btn_ = new QPushButton(QStringLiteral("Run Graph"), graph_builder_page_);
  connect(run_btn_, &QPushButton::clicked, this, [this]() { run_graph(); });

  stop_btn_ = new QPushButton(QStringLiteral("Stop"), graph_builder_page_);
  stop_btn_->setEnabled(false);
  connect(stop_btn_, &QPushButton::clicked, this, &WorkbenchWidget::stop_run);

  export_btn_ = new QPushButton(QStringLiteral("Export L2…"), graph_builder_page_);
  connect(export_btn_, &QPushButton::clicked, this, &WorkbenchWidget::on_export_l2_clicked);

  bar->addWidget(mode_lbl);
  bar->addWidget(mode_combo_);
  bar->addWidget(run_lbl);
  bar->addWidget(run_name_edit_);
  ui::theme_add_space(graph_builder_page_, bar, "space_xs");
  bar->addWidget(catalog_btn);
  bar->addWidget(open_btn);
  bar->addWidget(save_btn);
  bar->addWidget(starter_btn);
  bar->addStretch(1);
  bar->addWidget(dry_run_cb_);
  bar->addWidget(run_btn_);
  bar->addWidget(stop_btn_);
  bar->addWidget(export_btn_);
  graph_root->addLayout(bar);

  // Toolbar row 2: Edit, History, Grouping, Layout.
  auto* edit_bar = new QHBoxLayout();
  ui::theme_gaps(graph_builder_page_, edit_bar, "space_sm");

  undo_btn_ = new QPushButton(QStringLiteral("Undo"), graph_builder_page_);
  undo_btn_->setToolTip(QStringLiteral("Undo (Ctrl+Z)"));
  connect(undo_btn_, &QPushButton::clicked, this, [this]() { undo(); });

  redo_btn_ = new QPushButton(QStringLiteral("Redo"), graph_builder_page_);
  redo_btn_->setToolTip(QStringLiteral("Redo (Ctrl+Shift+Z)"));
  connect(redo_btn_, &QPushButton::clicked, this, [this]() { redo(); });

  auto* copy_btn = new QPushButton(QStringLiteral("Copy"), graph_builder_page_);
  copy_btn->setToolTip(QStringLiteral("Copy selected nodes & internal edges (Ctrl+C)"));
  connect(copy_btn, &QPushButton::clicked, this, [this]() { copy_selected(); });

  auto* paste_btn = new QPushButton(QStringLiteral("Paste"), graph_builder_page_);
  paste_btn->setToolTip(QStringLiteral("Paste clipboard (Ctrl+V)"));
  connect(paste_btn, &QPushButton::clicked, this, [this]() { paste_from_clipboard(); });

  auto* grp_btn = new QPushButton(QStringLiteral("Group"), graph_builder_page_);
  grp_btn->setToolTip(QStringLiteral("Group selected nodes into a sub-graph (Ctrl+G)"));
  connect(grp_btn, &QPushButton::clicked, this, [this]() { group_selected(); });

  auto* ungrp_btn = new QPushButton(QStringLiteral("Ungroup"), graph_builder_page_);
  ungrp_btn->setToolTip(QStringLiteral("Ungroup selected sub-graph (Ctrl+Shift+G)"));
  connect(ungrp_btn, &QPushButton::clicked, this, [this]() { ungroup_selected(); });

  auto* del_btn = new QPushButton(QStringLiteral("Delete"), graph_builder_page_);
  connect(del_btn, &QPushButton::clicked, this, &WorkbenchWidget::delete_selected);

  auto* layout_btn = new QPushButton(QStringLiteral("Auto-Layout"), graph_builder_page_);
  connect(layout_btn, &QPushButton::clicked, this, &WorkbenchWidget::auto_layout_graph);

  auto* fit_btn = new QPushButton(QStringLiteral("Fit"), graph_builder_page_);
  connect(fit_btn, &QPushButton::clicked, this, &WorkbenchWidget::fit_canvas);

  auto* validate_btn = new QPushButton(QStringLiteral("Validate L0"), graph_builder_page_);
  connect(validate_btn, &QPushButton::clicked, this, [this]() { validate_now(); });

  edit_bar->addWidget(undo_btn_);
  edit_bar->addWidget(redo_btn_);
  ui::theme_add_space(graph_builder_page_, edit_bar, "space_sm");
  edit_bar->addWidget(copy_btn);
  edit_bar->addWidget(paste_btn);
  edit_bar->addWidget(grp_btn);
  edit_bar->addWidget(ungrp_btn);
  edit_bar->addWidget(del_btn);
  ui::theme_add_space(graph_builder_page_, edit_bar, "space_sm");
  edit_bar->addWidget(layout_btn);
  edit_bar->addWidget(fit_btn);
  edit_bar->addStretch(1);
  edit_bar->addWidget(validate_btn);
  graph_root->addLayout(edit_bar);

  // Main 3-pane splitter: Component Palette | Node Canvas | Inspector / Issues / Export / Run Log.
  main_splitter_ = new QSplitter(Qt::Horizontal, graph_builder_page_);

  // Left: L0 Component Palette.
  auto* left_pane = new QWidget(main_splitter_);
  auto* left_lay = new QVBoxLayout(left_pane);
  ui::theme_gaps(left_pane, left_lay, "space_xs", {"0"});
  auto* pal_title = new QLabel(QStringLiteral("L0 Components"), left_pane);
  palette_search_ = new QLineEdit(left_pane);
  palette_search_->setPlaceholderText(QStringLiteral("Filter components…"));
  connect(palette_search_, &QLineEdit::textChanged, this, [this]() { rebuild_palette(); });

  palette_list_ = new QListWidget(left_pane);
  connect(palette_list_, &QListWidget::itemDoubleClicked, this, [this](QListWidgetItem* item) {
    if (!item) return;
    add_component_node(item->data(Qt::UserRole).toString().toStdString());
  });

  auto* add_btn = new QPushButton(QStringLiteral("+ Add Selected Node"), left_pane);
  connect(add_btn, &QPushButton::clicked, this, [this]() {
    auto* item = palette_list_->currentItem();
    if (!item) return;
    add_component_node(item->data(Qt::UserRole).toString().toStdString());
  });

  left_lay->addWidget(pal_title);
  left_lay->addWidget(palette_search_);
  left_lay->addWidget(palette_list_, 1);
  left_lay->addWidget(add_btn);

  // Center: Node Canvas.
  canvas_ = new WorkbenchCanvas(main_splitter_);
  connect(canvas_, &WorkbenchCanvas::node_selected, this, [this](const QString& nid) {
    selected_node_id_ = nid.toStdString();
    rebuild_inspector();
  });
  connect(canvas_, &WorkbenchCanvas::node_drag_started, this, [this]() {
    drag_snapshot_armed_ = true;
  });
  connect(canvas_, &WorkbenchCanvas::node_moved, this,
          [this](const QString& nid, double x, double y) {
            if (drag_snapshot_armed_) {
              push_undo_snapshot("Move node");
              drag_snapshot_armed_ = false;
            }
            if (auto* n = graph_.find_node_mut(nid.toStdString())) {
              n->x = x;
              n->y = y;
            }
          });
  connect(canvas_, &WorkbenchCanvas::edge_requested, this,
          [this](const QString& fn, const QString& fp, const QString& tn, const QString& tp) {
            QString err;
            if (!connect_nodes(fn.toStdString(), fp.toStdString(), tn.toStdString(),
                               tp.toStdString(), &err)) {
              set_status(err, true);
            }
          });
  connect(canvas_, &WorkbenchCanvas::delete_requested, this, &WorkbenchWidget::delete_selected);
  connect(canvas_, &WorkbenchCanvas::copy_requested, this, [this]() { copy_selected(); });
  connect(canvas_, &WorkbenchCanvas::paste_requested, this, [this]() { paste_from_clipboard(); });
  connect(canvas_, &WorkbenchCanvas::undo_requested, this, [this]() { undo(); });
  connect(canvas_, &WorkbenchCanvas::redo_requested, this, [this]() { redo(); });
  connect(canvas_, &WorkbenchCanvas::group_requested, this, [this]() { group_selected(); });
  connect(canvas_, &WorkbenchCanvas::ungroup_requested, this, [this]() { ungroup_selected(); });

  // Right: Inspector / Issues / L2 Export / Run Log tabs.
  right_tabs_ = new QTabWidget(main_splitter_);

  auto* params_tab = new QWidget(right_tabs_);
  auto* params_lay = new QVBoxLayout(params_tab);
  ui::theme_gaps(params_tab, params_lay, nullptr, {"space_sm"});
  node_header_label_ = new QLabel(QStringLiteral("Select a node to edit L0 parameters"), params_tab);
  node_header_label_->setWordWrap(true);
  param_scroll_ = new QScrollArea(params_tab);
  param_scroll_->setWidgetResizable(true);
  param_container_ = new QWidget(param_scroll_);
  param_scroll_->setWidget(param_container_);
  params_lay->addWidget(node_header_label_);
  params_lay->addWidget(param_scroll_, 1);

  issues_list_ = new QListWidget(right_tabs_);
  issues_list_->setWordWrap(true);
  connect(issues_list_, &QListWidget::itemClicked, this, [this](QListWidgetItem* item) {
    if (!item) return;
    const QString nid = item->data(Qt::UserRole).toString();
    if (!nid.isEmpty()) canvas_->focus_node(nid.toStdString());
  });

  export_preview_ = new QPlainTextEdit(right_tabs_);
  export_preview_->setReadOnly(true);

  run_log_view_ = new QPlainTextEdit(right_tabs_);
  run_log_view_->setReadOnly(true);
  run_log_view_->setPlaceholderText(QStringLiteral("Click Run Graph to launch a dry-run…"));

  right_tabs_->addTab(params_tab, QStringLiteral("Params"));
  right_tabs_->addTab(issues_list_, QStringLiteral("Issues (0)"));
  right_tabs_->addTab(export_preview_, QStringLiteral("L2 Export"));
  right_tabs_->addTab(run_log_view_, QStringLiteral("Run Log"));

  main_splitter_->addWidget(left_pane);
  main_splitter_->addWidget(canvas_);
  main_splitter_->addWidget(right_tabs_);
  main_splitter_->setSizes({210, 620, 340});
  graph_root->addWidget(main_splitter_, 1);

  prompt_workbench_page_ = build_prompt_workbench_tab(workspace_tabs_);
  workspace_tabs_->addTab(graph_builder_page_, QStringLiteral("Graph Builder"));
  workspace_tabs_->addTab(prompt_workbench_page_, QStringLiteral("Prompt Workbench"));
  root->addWidget(workspace_tabs_, 1);

  status_label_ = new QLabel(QStringLiteral("Ready"), this);
  root->addWidget(status_label_);
  refresh_history_buttons();
}

void WorkbenchWidget::push_undo_snapshot(const std::string& label) {
  history_.push(graph_, label);
  refresh_history_buttons();
}

void WorkbenchWidget::refresh_history_buttons() {
  if (undo_btn_) undo_btn_->setEnabled(history_.can_undo());
  if (redo_btn_) redo_btn_->setEnabled(history_.can_redo());
}

bool WorkbenchWidget::undo() {
  if (!history_.undo(&graph_)) return false;
  selected_node_id_ = graph_.nodes.empty() ? "" : graph_.nodes.front().id;
  {
    const QSignalBlocker b1(mode_combo_);
    mode_combo_->setCurrentIndex(graph_.mode == WorkbenchMode::MlModel ? 0 : 1);
    const QSignalBlocker b2(run_name_edit_);
    run_name_edit_->setText(QString::fromStdString(graph_.name));
  }
  rebuild_palette();
  canvas_->set_graph(&graph_, &catalog_);
  if (!selected_node_id_.empty()) canvas_->select_node(selected_node_id_);
  rebuild_inspector();
  refresh_validation_and_preview();
  refresh_history_buttons();
  set_status(QStringLiteral("Undo applied"));
  return true;
}

bool WorkbenchWidget::redo() {
  if (!history_.redo(&graph_)) return false;
  selected_node_id_ = graph_.nodes.empty() ? "" : graph_.nodes.front().id;
  {
    const QSignalBlocker b1(mode_combo_);
    mode_combo_->setCurrentIndex(graph_.mode == WorkbenchMode::MlModel ? 0 : 1);
    const QSignalBlocker b2(run_name_edit_);
    run_name_edit_->setText(QString::fromStdString(graph_.name));
  }
  rebuild_palette();
  canvas_->set_graph(&graph_, &catalog_);
  if (!selected_node_id_.empty()) canvas_->select_node(selected_node_id_);
  rebuild_inspector();
  refresh_validation_and_preview();
  refresh_history_buttons();
  set_status(QStringLiteral("Redo applied"));
  return true;
}

void WorkbenchWidget::select_nodes(const std::vector<std::string>& node_ids) {
  canvas_->select_nodes(node_ids);
  selected_node_id_ = node_ids.empty() ? "" : node_ids.front();
  rebuild_inspector();
}

bool WorkbenchWidget::copy_selected() {
  auto nids = canvas_->selected_node_ids();
  if (nids.empty() && !selected_node_id_.empty()) nids.push_back(selected_node_id_);
  if (nids.empty()) {
    set_status(QStringLiteral("Select one or more nodes to copy"), true);
    return false;
  }
  clipboard_ = copy_selection(graph_, nids);
  set_status(QStringLiteral("Copied %1 node(s), %2 edge(s)")
                 .arg(clipboard_.nodes.size())
                 .arg(clipboard_.edges.size()));
  return !clipboard_.empty();
}

std::vector<std::string> WorkbenchWidget::paste_from_clipboard() {
  if (clipboard_.empty()) {
    set_status(QStringLiteral("Clipboard is empty"), true);
    return {};
  }
  if (clipboard_.mode != graph_.mode) {
    set_status(QStringLiteral("Cannot paste across different modes (ML Model vs Solver)"), true);
    return {};
  }
  push_undo_snapshot("Paste nodes");
  auto created = paste_clipboard(graph_, clipboard_, 36.0, 36.0);
  canvas_->rebuild();
  select_nodes(created);
  refresh_validation_and_preview();
  set_status(QStringLiteral("Pasted %1 node(s)").arg(created.size()));
  return created;
}

std::string WorkbenchWidget::group_selected(const std::string& label) {
  auto nids = canvas_->selected_node_ids();
  if (nids.empty() && !selected_node_id_.empty()) nids.push_back(selected_node_id_);
  if (nids.empty()) {
    set_status(QStringLiteral("Select one or more nodes to group into a sub-graph"), true);
    return "";
  }
  push_undo_snapshot("Group sub-graph");
  const std::string gid = create_group(graph_, nids, label);
  canvas_->rebuild();
  select_nodes(nids);
  refresh_validation_and_preview();
  set_status(QStringLiteral("Grouped %1 node(s) into %2")
                 .arg(nids.size())
                 .arg(QString::fromStdString(gid)));
  return gid;
}

bool WorkbenchWidget::ungroup_selected() {
  std::string gid = canvas_->selected_group_id();
  if (gid.empty()) {
    // Also allow ungrouping by selecting any member node.
    auto nids = canvas_->selected_node_ids();
    if (nids.empty() && !selected_node_id_.empty()) nids.push_back(selected_node_id_);
    for (const auto& nid : nids) {
      for (const auto& g : graph_.groups) {
        if (std::find(g.node_ids.begin(), g.node_ids.end(), nid) != g.node_ids.end()) {
          gid = g.id;
          break;
        }
      }
      if (!gid.empty()) break;
    }
  }
  if (gid.empty()) {
    set_status(QStringLiteral("Select a sub-graph group or member node to ungroup"), true);
    return false;
  }
  push_undo_snapshot("Ungroup sub-graph");
  const bool ok = ungroup(graph_, gid);
  canvas_->rebuild();
  refresh_validation_and_preview();
  if (ok) set_status(QStringLiteral("Ungrouped %1").arg(QString::fromStdString(gid)));
  return ok;
}

void WorkbenchWidget::set_mode(WorkbenchMode mode, bool load_starter) {
  if (load_starter) {
    load_starter_graph(mode);
    return;
  }
  push_undo_snapshot("Switch mode");
  graph_.mode = mode;
  {
    const QSignalBlocker block(mode_combo_);
    mode_combo_->setCurrentIndex(mode == WorkbenchMode::MlModel ? 0 : 1);
  }
  canvas_->clear_node_statuses();
  rebuild_palette();
  canvas_->set_graph(&graph_, &catalog_);
  rebuild_inspector();
  refresh_validation_and_preview();
}

void WorkbenchWidget::load_starter_graph(WorkbenchMode mode) {
  if (!graph_.nodes.empty()) push_undo_snapshot("Load starter");
  graph_ = (mode == WorkbenchMode::MlModel) ? make_ml_starter_graph(catalog_)
                                            : make_solver_starter_graph(catalog_);
  selected_node_id_ = graph_.nodes.empty() ? "" : graph_.nodes.front().id;
  {
    const QSignalBlocker b1(mode_combo_);
    mode_combo_->setCurrentIndex(mode == WorkbenchMode::MlModel ? 0 : 1);
    const QSignalBlocker b2(run_name_edit_);
    run_name_edit_->setText(QString::fromStdString(graph_.name));
  }
  canvas_->clear_node_statuses();
  rebuild_palette();
  canvas_->set_graph(&graph_, &catalog_);
  if (!selected_node_id_.empty()) canvas_->select_node(selected_node_id_);
  rebuild_inspector();
  refresh_validation_and_preview();
  set_status(QStringLiteral("Loaded %1 starter graph (%2 nodes)")
                 .arg(mode == WorkbenchMode::MlModel ? QStringLiteral("ML-Model") : QStringLiteral("Solver"),
                      QString::number(graph_.nodes.size())));
}

}  // namespace rp::dashboard::workbench
