#pragma once

#include <memory>

class QWidget;

namespace rp::dashboard {
class Screen;
}

namespace rp::dashboard::ballots {

std::unique_ptr<rp::dashboard::Screen> create_ballot_hub_screen(QWidget* parent = nullptr);

}  // namespace rp::dashboard::ballots
