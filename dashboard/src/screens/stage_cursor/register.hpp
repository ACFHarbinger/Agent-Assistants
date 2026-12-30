#pragma once

#include <memory>

class QWidget;

namespace rp::dashboard {
class Screen;
}

namespace rp::dashboard::stage_cursor {

std::unique_ptr<rp::dashboard::Screen> create_stage_cursor_screen(QWidget* parent = nullptr);

}  // namespace rp::dashboard::stage_cursor
