#include "register.hpp"

#include "stage_cursor_screen.hpp"

namespace rp::dashboard::stage_cursor {

std::unique_ptr<rp::dashboard::Screen> create_stage_cursor_screen(QWidget* parent) {
  return std::make_unique<StageCursorScreen>(parent);
}

}  // namespace rp::dashboard::stage_cursor
