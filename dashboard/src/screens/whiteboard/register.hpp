#pragma once

#include <memory>

class QWidget;

namespace rp::dashboard {
class Screen;
}

namespace rp::dashboard::whiteboard {

// Creates the Whiteboard screen ("whiteboard"): spatial note cards and typed relations.
std::unique_ptr<rp::dashboard::Screen> create_whiteboard_screen(QWidget* parent = nullptr);

}  // namespace rp::dashboard::whiteboard
