#pragma once

#include <QImage>
#include <QWidget>

#include "review_model.hpp"
#include "net/api_link.hpp"

class QLabel;
class QComboBox;
class QPushButton;
class QTimer;

namespace rp::dashboard::review {

// Figure Lab CPU renders. Both revisions use the very same orthographic projection.
struct ModelPair {
  QImage first, second;
  QString status;
};
ModelPair preview_models(const QByteArray& first, const QByteArray& second, int px, int angle);
QImage model_state_thumbnail(const QString& state, int px);
QImage model_thumbnail(const QByteArray& bytes, int px);
bool is_supported_model_extension(const QString& name);
bool is_known_model_extension(const QString& name);

class ModelPreview final : public QWidget {
 public:
  explicit ModelPreview(QWidget* parent);
  void open(ApiLink& api, const GridItem& item, const std::vector<GridItem>& items);
  void clear();

 private:
  void load_other();
  void render();
  void display();
  ApiLink* api_ = nullptr;
  unsigned generation_ = 0;
  unsigned render_id_ = 0;
  QByteArray first_, second_;
  ModelPair images_;
  QComboBox *other_, *angle_;
  QPushButton* blink_;
  QTimer* timer_;
  QLabel *frame_, *status_;
  bool alternate_ = false;
};
}  // namespace rp::dashboard::review
