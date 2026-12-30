#include "register.hpp"

#include "time_log_screen.hpp"

namespace rp::dashboard::time_log {

std::unique_ptr<rp::dashboard::Screen> create_time_log_screen(QWidget* parent) {
  return std::make_unique<TimeLogScreen>(parent);
}

}  // namespace rp::dashboard::time_log
