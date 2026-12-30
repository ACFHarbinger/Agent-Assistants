#pragma once

#include <memory>

#include "core/screen.h"

class QWidget;

namespace rp::dashboard::daily_sketch {

std::unique_ptr<rp::dashboard::Screen> create_daily_sketch_screen(QWidget* parent = nullptr);

}  // namespace rp::dashboard::daily_sketch
