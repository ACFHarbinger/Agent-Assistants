#pragma once

#include <memory>

class QWidget;

namespace rp::dashboard {
class Screen;
}

namespace rp::dashboard::today {

std::unique_ptr<rp::dashboard::Screen> create_today_screen(QWidget* parent = nullptr);

}  // namespace rp::dashboard::today
