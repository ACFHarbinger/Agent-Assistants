#pragma once

#include <memory>

#include "core/screen.h"

class QWidget;

namespace rp::dashboard::bot_arena {

std::unique_ptr<rp::dashboard::Screen> create_bot_arena_screen(QWidget* parent = nullptr);

}  // namespace rp::dashboard::bot_arena
