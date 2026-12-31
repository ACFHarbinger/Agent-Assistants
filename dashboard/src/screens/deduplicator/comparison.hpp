#pragma once

#include <QImage>
#include <QWidget>

class QComboBox;
class QLabel;
class QLineEdit;
class QStackedWidget;
class QTimer;

namespace rp::dashboard::inspect {
class InspectCanvasWidget;
}

namespace rp::dashboard::deduplicator {
struct Hint;
struct Pair;

class Comparison final : public QWidget {
 public:
  explicit Comparison(QWidget* parent);
  void display(const Pair* pair);
  void display_hint(const Hint* hint);

 private:
  void resizeEvent(QResizeEvent* event) override;
  void fit();
  void changeMode();
  QStackedWidget* stack_ = nullptr;
  QComboBox* mode_ = nullptr;
  QLabel* heading_ = nullptr;
  QLabel* view_[2]{};
  QLabel* details_[2]{};
  QLineEdit* hashes_[2]{};
  QImage photos_[2];
  inspect::InspectCanvasWidget* canvas_ = nullptr;
  QTimer* timer_ = nullptr;
};
}  // namespace rp::dashboard::deduplicator
