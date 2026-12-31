#pragma once

#include <memory>

#include "core/screen.h"

class QWidget;

namespace rp::dashboard::practice_drills {

std::unique_ptr<rp::dashboard::Screen> create_practice_drills_screen(QWidget* parent = nullptr);

}  // namespace rp::dashboard::practice_drills
