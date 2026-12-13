#include "screens/whiteboard/whiteboard_canvas.hpp"

#include <QBrush>
#include <QColor>
#include <QDragEnterEvent>
#include <QDropEvent>
#include <QFont>
#include <QGraphicsPathItem>
#include <QGraphicsScene>
#include <QGraphicsSceneMouseEvent>
#include <QKeyEvent>
#include <QMimeData>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QPen>
#include <QWheelEvent>

#include <cmath>

namespace rp::dashboard::whiteboard {

NoteCardItem* item_at_pos(WhiteboardCanvas* canvas, const QPoint& view_pos);

namespace {

const char* kMime = "application/x-agent-assistants-card";

QColor kind_color(RelationKind kind) {
  switch (kind) {
    case RelationKind::Related:
      return QColor("#8a8a8a");
    case RelationKind::Concerns:
      return QColor("#1a1a1a");
    case RelationKind::MightUnblock:
      return QColor("#2f6fed");
  }
  return QColor("#8a8a8a");
}

Qt::PenStyle kind_dash(RelationKind kind) {
  return kind == RelationKind::Related ? Qt::DotLine : Qt::SolidLine;
}

qreal kind_width(RelationKind kind) { return kind == RelationKind::Related ? 1.4 : 2.2; }

QPainterPath arrow_path(const QPointF& a, const QPointF& b) {
  QPainterPath path(a);
  const double dx = std::max(40.0, std::abs(b.x() - a.x()) * 0.45);
  path.cubicTo(QPointF(a.x() + dx, a.y()), QPointF(b.x() - dx, b.y()), b);
  return path;
}

QPointF card_right(const NoteCard& card) {
  return QPointF(card.x + card.w, card.y + card.h / 2.0);
}

QPointF card_left(const NoteCard& card) { return QPointF(card.x, card.y + card.h / 2.0); }

}  // namespace

NoteCardItem::NoteCardItem(WhiteboardCanvas* canvas, NoteCard card)
    : canvas_(canvas), card_(std::move(card)) {
  setFlags(ItemIsMovable | ItemIsSelectable | ItemSendsGeometryChanges);
  setZValue(2);
  setPos(card_.x, card_.y);
  setCursor(Qt::OpenHandCursor);
}

void NoteCardItem::set_card(const NoteCard& card) {
  card_ = card;
  setPos(card_.x, card_.y);
  update();
}

QRectF NoteCardItem::boundingRect() const { return QRectF(0, 0, card_.w, card_.h); }

void NoteCardItem::paint(QPainter* painter, const QStyleOptionGraphicsItem*, QWidget*) {
  const QRectF box = boundingRect().adjusted(0.5, 0.5, -0.5, -0.5);
  painter->setRenderHint(QPainter::Antialiasing, true);
  painter->setBrush(QColor("#fffdf8"));
  painter->setPen(QPen(QColor("#3a3a3a"), isSelected() ? 2.0 : 1.0));
  painter->drawRoundedRect(box, 8, 8);

  QFont title_font = painter->font();
  title_font.setBold(true);
  title_font.setPointSizeF(10);
  painter->setFont(title_font);
  painter->setPen(QColor("#1a1a1a"));
  const QRectF title_rect(10, 8, card_.w - 20, 22);
  painter->drawText(title_rect, Qt::AlignLeft | Qt::AlignVCenter | Qt::TextSingleLine,
                    QString::fromStdString(card_.title));

  qreal badge_x = card_.w - 10;
  auto draw_badge = [&](const QString& text, qreal y) {
    QFont badge = painter->font();
    badge.setBold(false);
    badge.setPointSizeF(8);
    painter->setFont(badge);
    const QFontMetrics fm(badge);
    const int w = fm.horizontalAdvance(text) + 10;
    badge_x -= w;
    const QRectF badge_rect(badge_x, y, w, 16);
    painter->setBrush(QColor(0, 0, 0, 20));
    painter->setPen(Qt::NoPen);
    painter->drawRoundedRect(badge_rect, 4, 4);
    painter->setPen(QColor("#333"));
    painter->drawText(badge_rect, Qt::AlignCenter, text);
    badge_x -= 4;
  };
  if (!card_.supertag.empty()) {
    draw_badge(QStringLiteral("#") + QString::fromStdString(card_.supertag), 8);
  }
  if (!card_.anchor.empty()) {
    draw_badge(QStringLiteral("^") + QString::fromStdString(card_.anchor), 8);
  }

  if (!card_.preview.empty()) {
    QFont preview = painter->font();
    preview.setBold(false);
    preview.setPointSizeF(8.5);
    painter->setFont(preview);
    painter->setPen(QColor(0, 0, 0, 180));
    painter->drawText(QRectF(10, 34, card_.w - 20, card_.h - 42),
                      Qt::AlignLeft | Qt::AlignTop | Qt::TextWordWrap,
                      QString::fromStdString(card_.preview));
  }
}

void NoteCardItem::mouseDoubleClickEvent(QGraphicsSceneMouseEvent* event) {
  if (canvas_) emit canvas_->card_open_requested(QString::fromStdString(card_.id));
  QGraphicsObject::mouseDoubleClickEvent(event);
}

QVariant NoteCardItem::itemChange(GraphicsItemChange change, const QVariant& value) {
  if (change == ItemPositionHasChanged && canvas_) {
    card_.x = pos().x();
    card_.y = pos().y();
    canvas_->notify_card_moved(QString::fromStdString(card_.id), card_.x, card_.y);
  }
  return QGraphicsObject::itemChange(change, value);
}

WhiteboardCanvas::WhiteboardCanvas(QWidget* parent) : QGraphicsView(parent) {
  scene_ = new QGraphicsScene(this);
  setScene(scene_);
  setRenderHint(QPainter::Antialiasing, true);
  setDragMode(QGraphicsView::RubberBandDrag);
  setAcceptDrops(true);
  setBackgroundBrush(QColor("#f4f1ea"));
  scene_->setSceneRect(-4000, -4000, 8000, 8000);
  connect(scene_, &QGraphicsScene::selectionChanged, this, [this] { on_selection_changed(); });
}

void WhiteboardCanvas::set_canvas(BoardCanvas* model) {
  model_ = model;
  rebuild();
}

NoteCardItem* WhiteboardCanvas::card_item(const QString& shape_id) const {
  return card_items_.value(shape_id, nullptr);
}

void WhiteboardCanvas::rebuild() {
  rebuilding_ = true;
  scene_->clear();
  card_items_.clear();
  arrow_items_.clear();
  preview_ = nullptr;
  if (!model_) {
    rebuilding_ = false;
    return;
  }
  for (const auto& card : model_->cards()) {
    auto* item = new NoteCardItem(this, card);
    scene_->addItem(item);
    card_items_.insert(QString::fromStdString(card.id), item);
  }
  update_arrows();
  rebuilding_ = false;
}

void WhiteboardCanvas::update_arrows() {
  for (auto* item : arrow_items_) scene_->removeItem(item);
  qDeleteAll(arrow_items_);
  arrow_items_.clear();
  if (!model_) return;
  for (const auto& arrow : model_->arrows()) {
    const NoteCard* from = model_->find_card(arrow.from_shape);
    const NoteCard* to = model_->find_card(arrow.to_shape);
    if (!from || !to) continue;
    auto* path_item = scene_->addPath(arrow_path(card_right(*from), card_left(*to)),
                                      QPen(kind_color(arrow.kind), kind_width(arrow.kind),
                                           kind_dash(arrow.kind)));
    path_item->setZValue(1);
    path_item->setData(0, QString::fromStdString(arrow.id));
    path_item->setToolTip(QString::fromStdString(relation_label(arrow.kind)));
    arrow_items_.insert(QString::fromStdString(arrow.id), path_item);
  }
}

void WhiteboardCanvas::fit_all() {
  if (card_items_.isEmpty()) return;
  QRectF bounds;
  for (auto* item : card_items_) bounds = bounds.united(item->sceneBoundingRect());
  fitInView(bounds.adjusted(-40, -40, 40, 40), Qt::KeepAspectRatio);
}

void WhiteboardCanvas::on_selection_changed() {
  if (rebuilding_) return;
  selected_id_.clear();
  for (auto it = card_items_.cbegin(); it != card_items_.cend(); ++it) {
    if (it.value()->isSelected()) {
      selected_id_ = it.key();
      break;
    }
  }
}

void WhiteboardCanvas::wheelEvent(QWheelEvent* event) {
  const double factor = event->angleDelta().y() > 0 ? 1.1 : 0.9;
  scale(factor, factor);
  event->accept();
}

void WhiteboardCanvas::keyPressEvent(QKeyEvent* event) {
  if (event->key() == Qt::Key_Delete || event->key() == Qt::Key_Backspace) {
    if (!selected_id_.isEmpty()) emit card_deleted(selected_id_);
    event->accept();
    return;
  }
  QGraphicsView::keyPressEvent(event);
}

void WhiteboardCanvas::mousePressEvent(QMouseEvent* event) {
  if (event->button() == Qt::RightButton) {
    auto* item = item_at_pos(this, event->pos());
    if (item) {
      wiring_ = true;
      wire_from_ = QString::fromStdString(item->card().id);
      preview_ = scene_->addPath(QPainterPath(), QPen(QColor("#2f6fed"), 1.6, Qt::DashLine));
      preview_->setZValue(3);
      event->accept();
      return;
    }
  }
  QGraphicsView::mousePressEvent(event);
}

void WhiteboardCanvas::mouseMoveEvent(QMouseEvent* event) {
  if (wiring_ && preview_) {
    NoteCardItem* from = card_item(wire_from_);
    if (from) {
      const QPointF a = card_right(from->card());
      preview_->setPath(arrow_path(a, mapToScene(event->pos())));
    }
    event->accept();
    return;
  }
  QGraphicsView::mouseMoveEvent(event);
  if (model_) update_arrows();
}

void WhiteboardCanvas::mouseReleaseEvent(QMouseEvent* event) {
  if (wiring_) {
    auto* item = item_at_pos(this, event->pos());
    if (item && QString::fromStdString(item->card().id) != wire_from_) {
      emit arrow_requested(wire_from_, QString::fromStdString(item->card().id));
    }
    if (preview_) {
      scene_->removeItem(preview_);
      delete preview_;
      preview_ = nullptr;
    }
    wiring_ = false;
    wire_from_.clear();
    event->accept();
    return;
  }
  QGraphicsView::mouseReleaseEvent(event);
}

void WhiteboardCanvas::dragEnterEvent(QDragEnterEvent* event) {
  if (event->mimeData()->hasFormat(kMime)) event->acceptProposedAction();
}

void WhiteboardCanvas::dragMoveEvent(QDragMoveEvent* event) {
  if (event->mimeData()->hasFormat(kMime)) event->acceptProposedAction();
}

void WhiteboardCanvas::notify_card_moved(const QString& shape_id, double x, double y) {
  if (rebuilding_) return;
  emit card_moved(shape_id, x, y);
}

NoteCardItem* item_at_pos(WhiteboardCanvas* canvas, const QPoint& view_pos) {
  QGraphicsItem* raw = canvas->itemAt(view_pos);
  while (raw) {
    if (auto* card = dynamic_cast<NoteCardItem*>(raw)) return card;
    raw = raw->parentItem();
  }
  return nullptr;
}

void WhiteboardCanvas::dropEvent(QDropEvent* event) {
  if (!event->mimeData()->hasFormat(kMime)) return;
  emit card_dropped(event->mimeData()->data(kMime), mapToScene(event->position().toPoint()));
  event->acceptProposedAction();
}

}  // namespace rp::dashboard::whiteboard
