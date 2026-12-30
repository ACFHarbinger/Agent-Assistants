#include "register.hpp"

#include "daily_sketch_screen.hpp"

namespace rp::dashboard::daily_sketch {

std::unique_ptr<rp::dashboard::Screen> create_daily_sketch_screen(QWidget* parent) {
  return std::make_unique<DailySketchScreen>(parent);
}

}  // namespace rp::dashboard::daily_sketch
