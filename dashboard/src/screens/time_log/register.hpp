#pragma once

#include <memory>

#include "core/screen.h"

class QWidget;

namespace rp::dashboard::time_log {

std::unique_ptr<rp::dashboard::Screen> create_time_log_screen(QWidget* parent = nullptr);

}  // namespace rp::dashboard::time_log
