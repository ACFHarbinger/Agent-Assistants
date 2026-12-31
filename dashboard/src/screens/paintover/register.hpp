#pragma once

#include <memory>

#include "core/screen.h"

class QWidget;

namespace rp::dashboard::paintover {

std::unique_ptr<rp::dashboard::Screen> create_paintover_screen(QWidget* parent = nullptr);

}  // namespace rp::dashboard::paintover
