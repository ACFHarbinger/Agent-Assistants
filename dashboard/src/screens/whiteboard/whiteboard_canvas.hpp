#pragma once

// QGraphicsView canvas: note cards and typed relation arrows.

#include <QGraphicsObject>
#include <QGraphicsView>
#include <QMap>
#include <QString>

#include "screens/whiteboard/whiteboard_core.hpp"

class QGraphicsPathItem;
class QGraphicsScene;

namespace rp::dashboard::whiteboard {

class NoteCardItem;

class WhiteboardCanvas : public QGraphicsView {
  Q_OBJECT

 public:
  explicit WhiteboardCanvas(QWidget* parent = nullptr);

  void set_canvas(BoardCanvas* model);
  void rebuild();
  void fit_all();
  QByteArray render_png() const;
  QByteArray render_svg() const;

  QString selected_card_id() const { return selected_id_; }
  int card_items() const { return card_items_.size(); }
  int arrow_items() const { return arrow_items_.size(); }
  NoteCardItem* card_item(const QString& shape_id) const;

 signals:
  void card_moved(const QString& shape_id, double x, double y);
  void card_open_requested(const QString& shape_id);
  void card_dropped(const QByteArray& payload, QPointF scene_pos);
  void arrow_requested(const QString& from_shape, const QString& to_shape);
  void arrow_deleted(const QString& arrow_id);
  void card_deleted(const QString& shape_id);

 protected:
  void wheelEvent(QWheelEvent* event) override;
  void keyPressEvent(QKeyEvent* event) override;
  void mousePressEvent(QMouseEvent* event) override;
  void mouseMoveEvent(QMouseEvent* event) override;
  void mouseReleaseEvent(QMouseEvent* event) override;
  void dragEnterEvent(QDragEnterEvent* event) override;
  void dragMoveEvent(QDragMoveEvent* event) override;
  void dropEvent(QDropEvent* event) override;

 private:
  void update_arrows();
  void on_selection_changed();
  void notify_card_moved(const QString& shape_id, double x, double y);

  friend class NoteCardItem;

  QGraphicsScene* scene_ = nullptr;
  BoardCanvas* model_ = nullptr;
  QMap<QString, NoteCardItem*> card_items_;
  QMap<QString, QGraphicsPathItem*> arrow_items_;
  QString selected_id_;
  bool rebuilding_ = false;
  bool wiring_ = false;
  QString wire_from_;
  QGraphicsPathItem* preview_ = nullptr;
};

class NoteCardItem : public QGraphicsObject {
 public:
  NoteCardItem(WhiteboardCanvas* canvas, NoteCard card);

  const NoteCard& card() const { return card_; }
  void set_card(const NoteCard& card);
  QRectF boundingRect() const override;
  void paint(QPainter* painter, const QStyleOptionGraphicsItem* option, QWidget* widget) override;

 protected:
  void mouseDoubleClickEvent(QGraphicsSceneMouseEvent* event) override;
  QVariant itemChange(GraphicsItemChange change, const QVariant& value) override;

 private:
  WhiteboardCanvas* canvas_ = nullptr;
  NoteCard card_;
};

}  // namespace rp::dashboard::whiteboard
