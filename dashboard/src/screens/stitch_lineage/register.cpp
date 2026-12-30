#include "register.hpp"

#include "stitch_lineage_screen.hpp"

namespace rp::dashboard::stitch_lineage {

std::unique_ptr<rp::dashboard::Screen> create_stitch_lineage_screen(QWidget* parent) {
  return std::make_unique<StitchLineageScreen>(parent);
}

}  // namespace rp::dashboard::stitch_lineage
