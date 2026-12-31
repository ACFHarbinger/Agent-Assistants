#include "register.hpp"

#include "practice_drills_screen.hpp"

namespace rp::dashboard::practice_drills {

std::unique_ptr<rp::dashboard::Screen> create_practice_drills_screen(QWidget* parent) {
  return std::make_unique<PracticeDrillsScreen>(parent);
}

}  // namespace rp::dashboard::practice_drills
