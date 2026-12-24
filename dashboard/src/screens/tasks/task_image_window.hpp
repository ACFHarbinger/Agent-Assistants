#pragma once

#include <QPointF>
#include <QWidget>

namespace rp::dashboard::tasks {
class TaskImageLoader;

namespace detail_tasks_screen {

TaskImageLoader* viewer_images();

// Each window keeps its own framing and the full source image. Task cards can
// be rebuilt or filtered while the window is open.
class TaskImageWindow final : public QWidget {
 public:
  TaskImageWindow(const QString& path, const QString& label, QPointF interest,
                  QWidget* parent = nullptr);
};

}  // namespace detail_tasks_screen
}  // namespace rp::dashboard::tasks
