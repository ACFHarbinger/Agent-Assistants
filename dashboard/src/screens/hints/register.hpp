#pragma once

#include <memory>

#include "core/screen.h"

class QWidget;

namespace rp::dashboard::hints {

std::unique_ptr<rp::dashboard::Screen> create_hints_screen(QWidget* parent = nullptr);

}  // namespace rp::dashboard::hints
