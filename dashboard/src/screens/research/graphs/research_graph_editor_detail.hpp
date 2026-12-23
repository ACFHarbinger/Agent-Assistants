#pragma once

#include "screens/research/graphs/research_graph_editor.hpp"
#include <QAction>
#include <QApplication>
#include <QCheckBox>
#include <QComboBox>
#include <QCoreApplication>
#include <QDir>
#include <QDoubleSpinBox>
#include <QFile>
#include <QFileDialog>
#include <QFileInfo>
#include <QFontMetricsF>
#include <QFormLayout>
#include <QGraphicsItem>
#include <QGraphicsPathItem>
#include <QGraphicsScene>
#include <QGraphicsSceneMouseEvent>
#include <QGraphicsSimpleTextItem>
#include <QGraphicsView>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QLocale>
#include <QListWidget>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QPainter>
#include <QPainterPath>
#include <QPlainTextEdit>
#include <QRegularExpressionValidator>
#include <QSaveFile>
#include <QScrollArea>
#include <QSpinBox>
#include <QSplitter>
#include <QStyleOptionGraphicsItem>
#include <QTabWidget>
#include <QThread>
#include <QToolBar>
#include <QUrl>
#include <QVBoxLayout>
#include <QWheelEvent>
#include <algorithm>
#include <climits>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <set>
#include "core/server_config.hpp"
#include "ui/theme/theme_colors.hpp"

namespace rp::dashboard::research_graphs {

namespace detail_research_graph_editor {


constexpr int kObjectInfoTimeoutMs = 5000;
inline const QString kOfflineText = QStringLiteral("ComfyUI offline — no type info");

inline QString qs(const std::string& s) { return QString::fromStdString(s); }
inline std::string ss(const QString& s) { return s.toStdString(); }

// A node's category is data: the same colour in every theme. Names are written next to it, or in
// a shade of it that reads on the theme (ui::readable_on).
inline QColor category_color(NodeCategory c) {
  switch (c) {
    case NodeCategory::Loader: return QColor(0x4f, 0x7f, 0xbf);
    case NodeCategory::Conditioning: return QColor(0xc9, 0xa2, 0x27);
    case NodeCategory::Sampling: return QColor(0xc0, 0x50, 0x3a);
    case NodeCategory::LatentImage: return QColor(0x8a, 0x6c, 0xc8);
    case NodeCategory::Adapter: return QColor(0x3f, 0x9f, 0x8f);
    case NodeCategory::Output: return QColor(0x6a, 0xa8, 0x48);
    case NodeCategory::Other: return QColor(0x80, 0x80, 0x80);
  }
  return QColor(0x80, 0x80, 0x80);
}

// The category's wash behind a node's title, light enough for the title to read on it.
constexpr int kHeaderBandAlpha = 64;

inline const LayoutParams& layout_params() {
  static const LayoutParams p{};
  return p;
}

inline bool fits_int(const std::string& literal, long long* out) {
  try {
    size_t used = 0;
    const long long v = std::stoll(literal, &used);
    if (used != literal.size() || v < INT_MIN || v > INT_MAX) return false;
    *out = v;
    return true;
  } catch (...) {
    return false;
  }
}

inline int decimals_of(const std::string& literal) {
  const auto dot = literal.find('.');
  if (dot == std::string::npos || literal.find_first_of("eE") != std::string::npos) return 2;
  return std::clamp(static_cast<int>(literal.size() - dot - 1), 2, 10);
}

inline bool read_text_file(const QString& path, std::string* out, QString* error) {
  std::ifstream in(std::filesystem::path(path.toStdString()), std::ios::binary);
  if (!in) {
    if (error) *error = QStringLiteral("Cannot read %1").arg(path);
    return false;
  }
  out->assign(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>());
  return true;
}


}  // namespace detail_research_graph_editor
using namespace detail_research_graph_editor;

// ---------------------------------------------------------------------------
// Scene items
// ---------------------------------------------------------------------------
class GraphEdgeItem;

class GraphNodeItem : public QGraphicsItem {
 public:
  GraphNodeItem(const Workflow* wf, const ObjectInfo* info, const std::string& id, const NodeLayout& nl)
      : wf_(wf), info_(info), id_(id), w_(nl.width), h_(nl.height) {
    setFlags(ItemIsSelectable | ItemIsMovable | ItemSendsGeometryChanges);
    setPos(nl.x, nl.y);
    setZValue(1);
    const GraphNode* n = wf_->node(id_);
    if (n) setToolTip(qs("node " + n->id + "\n" + n->class_type + "\n" + category_name(n->category)));
  }

  QRectF boundingRect() const override { return QRectF(-6, -6, w_ + 12, h_ + 12); }

  const std::string& id() const { return id_; }
  void set_has_error(bool e) {
    if (e != has_error_) {
      has_error_ = e;
      update();
    }
  }
  void add_edge(GraphEdgeItem* e) { edges_.push_back(e); }

  // Port positions in item coordinates.
  QPointF input_port(const std::string& input) const {
    const GraphNode* n = wf_->node(id_);
    const auto& p = layout_params();
    int row = 0;
    if (n) {
      for (size_t i = 0; i < n->inputs.size(); ++i) {
        if (n->inputs[i].name == input) row = static_cast<int>(i);
      }
    }
    return {0, p.header_height + (row + 0.5) * p.row_height};
  }
  QPointF output_port(long long index) const {
    const auto& p = layout_params();
    const double y = p.header_height + (static_cast<double>(std::max(0LL, index)) + 0.5) * p.row_height;
    return {w_, std::min(y, h_ - 6)};
  }

  void paint(QPainter* painter, const QStyleOptionGraphicsItem*, QWidget* canvas) override {
    const GraphNode* n = wf_->node(id_);
    if (!n) return;
    const auto& p = layout_params();
    const QColor cat = category_color(n->category);
    const QColor surface = ui::theme_color(canvas, "surface");
    painter->setRenderHint(QPainter::Antialiasing, true);

    QPainterPath body;
    body.addRoundedRect(QRectF(0, 0, w_, h_), 7, 7);
    painter->fillPath(body, surface);
    // Header band.
    painter->save();
    painter->setClipPath(body);
    QColor band = cat;
    band.setAlpha(kHeaderBandAlpha);
    painter->fillRect(QRectF(0, 0, w_, p.header_height - 6), band);
    painter->fillRect(QRectF(0, 0, 5, h_), cat);
    painter->restore();

    const QColor error = ui::theme_color(canvas, "error");
    QPen border(isSelected() ? ui::theme_color(canvas, "focus_ring") : (has_error_ ? error : cat),
                isSelected() ? 2.6 : (has_error_ ? 2.2 : 1.3));
    painter->setPen(border);
    painter->drawPath(body);

    QFont f = painter->font();
    f.setPointSizeF(9.5);
    f.setBold(true);
    painter->setFont(f);
    painter->setPen(ui::theme_color(canvas, "text"));
    const QFontMetricsF fm(f);
    const QString title = qs("#" + n->id + "  " + n->label());
    painter->drawText(QPointF(12, 17), fm.elidedText(title, Qt::ElideRight, w_ - 20));
    f.setBold(false);
    f.setPointSizeF(8);
    painter->setFont(f);
    const QFontMetricsF fm2(f);
    painter->setPen(ui::theme_color(canvas, "text_secondary"));
    const std::string sub = n->title.empty() ? std::string(category_name(n->category))
                                             : n->class_type + "  ·  " + category_name(n->category);
    painter->drawText(QPointF(12, 32), fm2.elidedText(qs(sub), Qt::ElideRight, w_ - 20));

    // Input rows.
    for (size_t i = 0; i < n->inputs.size(); ++i) {
      const auto& in = n->inputs[i];
      const double y = p.header_height + static_cast<double>(i) * p.row_height;
      const double base = y + p.row_height * 0.72;
      if (in.is_link) {
        const GraphNode* src = wf_->node(in.link_node);
        const QColor pc = src ? category_color(src->category) : error;
        painter->setPen(Qt::NoPen);
        painter->setBrush(pc);
        painter->drawEllipse(QPointF(0, y + p.row_height / 2), 4, 4);
        painter->setPen(ui::theme_color(canvas, "text_secondary"));
        const QString t = qs(in.name + "  ← " + in.link_node + "[" + std::to_string(in.link_output) + "]");
        painter->drawText(QPointF(12, base), fm2.elidedText(t, Qt::ElideRight, w_ - 24));
      } else {
        painter->setPen(ui::theme_color(canvas, "muted"));
        const QString name = qs(in.name);
        const double nw = std::min(fm2.horizontalAdvance(name), (w_ - 24) * 0.5);
        painter->drawText(QPointF(12, base), fm2.elidedText(name, Qt::ElideRight, nw));
        painter->setPen(ui::theme_color(canvas, "text"));
        std::string val = in.display;
        std::replace(val.begin(), val.end(), '\n', ' ');
        const QString v = fm2.elidedText(qs(val), Qt::ElideRight, w_ - 30 - nw);
        painter->drawText(QPointF(w_ - 10 - fm2.horizontalAdvance(v), base), v);
      }
    }
    // Output ports.
    int outs = used_output_count(*wf_, id_);
    if (const ClassSpec* spec = info_ ? info_->find(n->class_type) : nullptr) {
      outs = std::max(outs, static_cast<int>(spec->outputs.size()));
    }
    painter->setPen(Qt::NoPen);
    painter->setBrush(cat.lighter(120));
    for (int k = 0; k < outs; ++k) {
      const QPointF pt = output_port(k);
      if (pt.y() > h_ - 6 && k > 0) break;
      painter->drawEllipse(pt, 4, 4);
    }
  }

 protected:
  QVariant itemChange(GraphicsItemChange change, const QVariant& value) override;

 private:
  const Workflow* wf_;
  const ObjectInfo* info_;
  std::string id_;
  double w_;
  double h_;
  bool has_error_ = false;
  std::vector<GraphEdgeItem*> edges_;
};

class GraphEdgeItem : public QGraphicsPathItem {
 public:
  GraphEdgeItem(GraphNodeItem* from, long long out_index, GraphNodeItem* to, std::string input, const QColor& color,
                const QString& label)
      : from_(from), to_(to), out_index_(out_index), input_(std::move(input)) {
    setZValue(0);
    QPen pen(QColor(color.red(), color.green(), color.blue(), 190), 1.8);
    pen.setCapStyle(Qt::RoundCap);
    setPen(pen);
    label_ = new QGraphicsSimpleTextItem(label, this);
    QFont f = label_->font();
    f.setPointSizeF(7.5);
    label_->setFont(f);
    adjust();
  }

  // The output's type is written on the canvas in the category's colour.
  void apply_theme(const QWidget* canvas) {
    label_->setBrush(ui::readable_on(canvas, pen().color(), ui::theme_color(canvas, "bg")));
  }

  void adjust() {
    const QPointF a = from_->mapToScene(from_->output_port(out_index_));
    const QPointF b = to_->mapToScene(to_->input_port(input_));
    const double dx = std::max(60.0, std::abs(b.x() - a.x()) * 0.5);
    QPainterPath path(a);
    path.cubicTo(a + QPointF(dx, 0), b - QPointF(dx, 0), b);
    setPath(path);
    label_->setPos(a + QPointF(7, -13));
  }

 private:
  GraphNodeItem* from_;
  GraphNodeItem* to_;
  long long out_index_;
  std::string input_;
  QGraphicsSimpleTextItem* label_ = nullptr;
};

inline QVariant GraphNodeItem::itemChange(GraphicsItemChange change, const QVariant& value) {
  if (change == ItemPositionHasChanged) {
    for (auto* e : edges_) e->adjust();
  }
  return QGraphicsItem::itemChange(change, value);
}

class GraphCanvasView : public QGraphicsView {
 public:
  explicit GraphCanvasView(QGraphicsScene* scene, QWidget* parent) : QGraphicsView(scene, parent) {
    setRenderHint(QPainter::Antialiasing, true);
    setDragMode(QGraphicsView::ScrollHandDrag);
    setTransformationAnchor(QGraphicsView::AnchorUnderMouse);
    setViewportUpdateMode(QGraphicsView::BoundingRectViewportUpdate);
    setObjectName(QStringLiteral("researchGraphView"));
    ui::follow_theme(this, QStringLiteral("graphTheme"), [this] { apply_theme(); });
    apply_theme();
  }

  // Nodes read the theme as they paint; the canvas and the edge labels hold their colours.
  void apply_theme() {
    setBackgroundBrush(ui::theme_color(this, "bg"));
    for (QGraphicsItem* item : scene()->items()) {
      if (auto* edge = dynamic_cast<GraphEdgeItem*>(item)) edge->apply_theme(this);
    }
  }

  void zoom_by(double factor) {
    const double current = transform().m11();
    const double next = std::clamp(current * factor, 0.08, 4.0);
    scale(next / current, next / current);
  }

 protected:
  void wheelEvent(QWheelEvent* event) override {
    const double steps = event->angleDelta().y() / 120.0;
    if (steps == 0) {
      QGraphicsView::wheelEvent(event);
      return;
    }
    zoom_by(std::pow(1.15, steps));
    event->accept();
  }
};


}  // namespace rp::dashboard::research_graphs
