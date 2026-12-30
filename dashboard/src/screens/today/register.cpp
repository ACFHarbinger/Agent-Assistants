#include "register.hpp"
#include "today_screen.hpp"

namespace rp::dashboard::today {

std::unique_ptr<rp::dashboard::Screen> create_today_screen(QWidget* parent) {
  return std::make_unique<TodayScreen>(parent);
}

}  // namespace rp::dashboard::today
