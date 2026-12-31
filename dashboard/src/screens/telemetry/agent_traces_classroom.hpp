#pragma once

// Qt Classroom view for Agent Traces: rooms as bands, one desk per agent, sprite
// slot loaded from dashboard/assets/classroom keyed by agent and state.

#include <QFrame>
#include <QLabel>
#include <QPixmap>
#include <QProgressBar>
#include <QScrollArea>
#include <QWidget>

#include <cstdint>
#include <string>
#include <vector>

#include "agent_traces_classroom_model.hpp"

namespace rp::dashboard::telemetry {

class ClassroomDeskWidget : public QFrame {
  Q_OBJECT

 public:
  explicit ClassroomDeskWidget(const ClassroomDesk& desk, QWidget* parent = nullptr);

  const ClassroomDesk& desk() const { return desk_; }
  QLabel* speech_label() const { return speech_; }
  QLabel* sprite_label() const { return sprite_; }
  QProgressBar* fill_bar() const { return fill_bar_; }
  QLabel* flag_badge() const { return flag_badge_; }

 private:
  ClassroomDesk desk_;
  QLabel* speech_ = nullptr;
  QLabel* sprite_ = nullptr;
  QProgressBar* fill_bar_ = nullptr;
  QLabel* flag_badge_ = nullptr;
};

class ClassroomView : public QScrollArea {
  Q_OBJECT

 public:
  explicit ClassroomView(QWidget* parent = nullptr);

  void set_rooms(const std::vector<ClassroomRoom>& rooms);
  const std::vector<ClassroomRoom>& rooms() const { return rooms_; }
  int desk_count() const { return desk_count_; }
  ClassroomDeskWidget* desk_for(const std::string& agent) const;

 signals:
  void desk_activated(const QString& agent, const QString& session_id);

 private:
  void rebuild();

  QWidget* body_ = nullptr;
  std::vector<ClassroomRoom> rooms_;
  int desk_count_ = 0;
};

QString classroom_sprite_dir();
QPixmap load_classroom_sprite(const QWidget* theme_source, const std::string& agent,
                              ClassroomSpriteState state);

}  // namespace rp::dashboard::telemetry
