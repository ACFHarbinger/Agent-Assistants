#include "register.hpp"
#include "provenance_join_screen.hpp"

namespace rp::dashboard::provenance_join {

std::unique_ptr<rp::dashboard::Screen> create_provenance_join_screen(QWidget* parent) {
  return std::make_unique<ProvenanceJoinScreen>(parent);
}

}  // namespace rp::dashboard::provenance_join
