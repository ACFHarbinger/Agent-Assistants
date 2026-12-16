#pragma once

// Screen registration entry point for Figure Lab (VIZ-STUDIO).

#include <memory>

#include "core/screen.h"

class QWidget;

namespace rp::dashboard::figure_lab {

std::unique_ptr<rp::dashboard::Screen> create_figure_lab_screen(QWidget* parent = nullptr);

}  // namespace rp::dashboard::figure_lab
