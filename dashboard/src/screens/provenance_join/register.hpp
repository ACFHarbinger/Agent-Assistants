#pragma once

#include <memory>

class QWidget;

namespace rp::dashboard {
class Screen;
}

namespace rp::dashboard::provenance_join {

std::unique_ptr<rp::dashboard::Screen> create_provenance_join_screen(QWidget* parent = nullptr);

}  // namespace rp::dashboard::provenance_join
