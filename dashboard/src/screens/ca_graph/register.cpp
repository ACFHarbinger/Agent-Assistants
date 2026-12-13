#include "register.hpp"

#include "ca_graph_screen.hpp"

namespace rp::dashboard::agents {

std::unique_ptr<rp::dashboard::Screen> create_ca_graph_screen(QWidget* parent) {
  return std::make_unique<CaGraphScreen>(parent);
}

}  // namespace rp::dashboard::agents
