#include "register.hpp"

#include "whiteboard_screen.hpp"

namespace rp::dashboard::whiteboard {

std::unique_ptr<rp::dashboard::Screen> create_whiteboard_screen(QWidget* parent) {
  return std::make_unique<WhiteboardScreen>(parent);
}

}  // namespace rp::dashboard::whiteboard
