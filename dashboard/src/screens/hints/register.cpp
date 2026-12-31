#include "register.hpp"

#include "hints_screen.hpp"

namespace rp::dashboard::hints {

std::unique_ptr<rp::dashboard::Screen> create_hints_screen(QWidget* parent) {
  return std::make_unique<HintsScreen>(parent);
}

}  // namespace rp::dashboard::hints
