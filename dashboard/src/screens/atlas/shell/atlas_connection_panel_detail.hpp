// Internal helpers shared by the atlas_connection_panel*.cpp files.
#pragma once

#include "screens/atlas/shell/atlas_connection_panel.hpp"

#include <QCheckBox>
#include <QComboBox>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QVBoxLayout>

#include <algorithm>
#include <utility>
#include <vector>

namespace rp::dashboard::atlas_shell {

namespace detail_atlas_connection_panel {

using rp::dashboard::atlas_graph::EdgeStatus;
using rp::dashboard::atlas_graph::PathEdgeEvidence;
using rp::dashboard::atlas_graph::PathFindOptions;
using rp::dashboard::atlas_graph::PathFindResult;
using rp::dashboard::atlas_graph::edge_status_label;
using rp::dashboard::atlas_graph::find_shortest_paths;
using rp::dashboard::atlas_graph::graph_node_display;
using rp::dashboard::atlas_graph::parse_connect_query;

struct NodeChoice {
  QString id;
  QString display;
};

inline std::vector<NodeChoice> sorted_graph_choices(const AtlasIndex* idx) {
  std::vector<NodeChoice> choices;
  if (!idx) return choices;
  choices.reserve(idx->graph_nodes.size());
  for (const auto& n : idx->graph_nodes) {
    choices.push_back(
        {QString::fromStdString(n.id), QString::fromStdString(graph_node_display(*idx, n.id))});
  }
  std::sort(choices.begin(), choices.end(), [](const NodeChoice& a, const NodeChoice& b) {
    const int cmp = a.display.compare(b.display, Qt::CaseInsensitive);
    if (cmp != 0) return cmp < 0;
    return a.id < b.id;
  });
  return choices;
}

inline QString style_arrow_symbol(const std::string& style) {
  if (style == "bidirectional") return QStringLiteral("↔");
  if (style == "undirected") return QStringLiteral("—");
  if (style == "dashed") return QStringLiteral("⇢");
  return QStringLiteral("→");
}

inline QString status_pill_style(EdgeStatus status) {
  switch (status) {
    case EdgeStatus::Decided:
      return QStringLiteral(
          "QLabel { background: #18362a; color: #8ae6c1; border: 1px solid #35755a; "
          "border-radius: 9px; padding: 1px 7px; font-size: 10px; font-weight: bold; }");
    case EdgeStatus::Inferred:
      return QStringLiteral(
          "QLabel { background: #3b2613; color: #f7ba74; border: 1px dashed #a86b2d; "
          "border-radius: 9px; padding: 1px 7px; font-size: 10px; font-weight: bold; }");
    case EdgeStatus::Open:
      return QStringLiteral(
          "QLabel { background: #3d1d18; color: #f5a08c; border: 1px dashed #a84f3e; "
          "border-radius: 9px; padding: 1px 7px; font-size: 10px; font-weight: bold; }");
  }
  return {};
}

inline QString clean_quote(const std::string& raw) {
  QString q = QString::fromStdString(raw);
  q.replace(QStringLiteral("\\n"), QStringLiteral(" "));
  q.replace(QLatin1Char('\n'), QLatin1Char(' '));
  return q.simplified();
}

inline void select_combo_by_id(QComboBox* combo, const QString& id) {
  if (!combo) return;
  if (id.isEmpty()) {
    combo->setCurrentIndex(0);
    return;
  }
  const int idx = combo->findData(id);
  combo->setCurrentIndex(idx >= 0 ? idx : 0);
}

inline QString combo_style() {
  return QStringLiteral(
      "QComboBox { background: @surface_alt; color: @text; border: 1px solid @border; "
      "border-radius: @radius_sm; padding: @space_xxs @space_md; min-height: 22px; }"
      "QComboBox:hover { border-color: @border; }"
      "QComboBox::drop-down { border: none; width: 18px; }"
      "QComboBox QAbstractItemView { background: @surface; color: @text; "
      "selection-background-color: @surface; selection-color: @accent; }");
}

}  // namespace detail_atlas_connection_panel

}  // namespace rp::dashboard::atlas_shell
