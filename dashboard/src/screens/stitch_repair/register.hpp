#pragma once

#include <memory>

#include "core/screen.h"

class QWidget;

namespace rp::dashboard::stitch_repair {

std::unique_ptr<rp::dashboard::Screen> create_stitch_repair_screen(QWidget* parent = nullptr);

}  // namespace rp::dashboard::stitch_repair
