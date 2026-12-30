#include "register.hpp"

#include "stitch_repair_screen.hpp"

namespace rp::dashboard::stitch_repair {

std::unique_ptr<rp::dashboard::Screen> create_stitch_repair_screen(QWidget* parent) {
  return std::make_unique<StitchRepairScreen>(parent);
}

}  // namespace rp::dashboard::stitch_repair
