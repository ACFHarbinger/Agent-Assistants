#pragma once

#include <memory>

class QWidget;

namespace rp::dashboard {
class Screen;
}

namespace rp::dashboard::agents {

std::unique_ptr<rp::dashboard::Screen> create_ca_graph_screen(QWidget* parent);

}  // namespace rp::dashboard::agents
