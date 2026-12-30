#pragma once

#include <memory>

#include "core/screen.h"

class QWidget;

namespace rp::dashboard::lore_editor {

std::unique_ptr<rp::dashboard::Screen> create_lore_editor_screen(QWidget* parent = nullptr);

}  // namespace rp::dashboard::lore_editor
