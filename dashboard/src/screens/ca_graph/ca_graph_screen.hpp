#pragma once

// Qt 6 "Graph" screen (id "ca-graph"): the Second-Mind knowledge graph.
// Left: notes (plain or semantic search). Right: neighbourhood drawn with
// MemoryGraphView (same radial layout as ca-memory). Routes: GET
// /ca/knowledge/notes, /ca/knowledge/search, /ca/knowledge/search/semantic,
// /ca/knowledge/graph.

#include <QComboBox>
#include <QLabel>
#include <QLineEdit>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QSpinBox>
#include <QTreeWidget>
#include <QWidget>

#include <vector>

#include "ca_graph_core.hpp"
#include "core/screen.h"
#include "net/api_link.hpp"
#include "screens/ca_memory/memory_graph_view.hpp"
#include "ui/frame/screen_status_strip.hpp"

namespace rp::dashboard::agents {

class CaGraphWidget : public QWidget {
  Q_OBJECT

 public:
  explicit CaGraphWidget(QWidget* parent = nullptr);

  void set_api(rp::dashboard::ApiClient* api);
  void refresh();
  void select_note(const QString& note_id);
  void load_graph();

  void show_results(const std::vector<knowledge::Note>& results);
  void show_graph(const knowledge::Graph& graph);
  void show_error(const QString& text);

  knowledge::SearchMode search_mode() const;
  const std::vector<knowledge::Note>& results() const { return results_; }
  QString current_id() const { return current_id_; }

  QLineEdit* search_edit() const { return search_edit_; }
  QComboBox* mode_box() const { return mode_box_; }
  QTreeWidget* result_tree() const { return result_tree_; }
  QLabel* detail_title() const { return detail_title_; }
  QPlainTextEdit* detail_body() const { return detail_body_; }
  QSpinBox* depth_spin() const { return depth_spin_; }
  QLabel* graph_summary() const { return graph_summary_; }
  MemoryGraphView* graph_view() const { return graph_view_; }
  rp::dashboard::common::ScreenStatusStrip* status_strip() const { return status_strip_; }

 private:
  void build_ui();
  void show_detail(const knowledge::Note* found);
  const knowledge::Note* find(const QString& note_id) const;
  bool online();

  rp::dashboard::ApiLink link_;
  bool api_set_ = false;
  std::vector<knowledge::Note> results_;
  std::vector<knowledge::Note> graph_nodes_;
  QString current_id_;
  int search_serial_ = 0;
  int note_serial_ = 0;
  int graph_serial_ = 0;

  rp::dashboard::common::ScreenStatusStrip* status_strip_ = nullptr;
  QLineEdit* search_edit_ = nullptr;
  QComboBox* mode_box_ = nullptr;
  QPushButton* search_btn_ = nullptr;
  QLabel* result_count_ = nullptr;
  QTreeWidget* result_tree_ = nullptr;
  QLabel* detail_title_ = nullptr;
  QTreeWidget* detail_fields_ = nullptr;
  QPlainTextEdit* detail_body_ = nullptr;
  QSpinBox* depth_spin_ = nullptr;
  QPushButton* graph_reload_btn_ = nullptr;
  QLabel* graph_summary_ = nullptr;
  MemoryGraphView* graph_view_ = nullptr;
};

class CaGraphScreen : public rp::dashboard::Screen {
 public:
  explicit CaGraphScreen(QWidget* parent);

  rp::dashboard::ScreenDescriptor descriptor() const override;
  QWidget* widget() override { return widget_; }
  void attach(const rp::dashboard::ScreenContext& ctx) override;
  void on_activated(const rp::dashboard::NavigationRequest& request) override;
  std::vector<rp::dashboard::ScreenCommand> commands() override;

  CaGraphWidget* graph_widget() const { return widget_; }

 private:
  CaGraphWidget* widget_ = nullptr;
};

}  // namespace rp::dashboard::agents
