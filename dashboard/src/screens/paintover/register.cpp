#include "register.hpp"

#include "paintover_screen.hpp"

namespace rp::dashboard::paintover {

std::unique_ptr<rp::dashboard::Screen> create_paintover_screen(QWidget* parent) {
  return std::make_unique<PaintoverScreen>(parent);
}

}  // namespace rp::dashboard::paintover
