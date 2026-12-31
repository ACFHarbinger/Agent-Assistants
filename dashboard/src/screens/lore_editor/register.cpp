#include "register.hpp"

#include "lore_editor_screen.hpp"

namespace rp::dashboard::lore_editor {

std::unique_ptr<rp::dashboard::Screen> create_lore_editor_screen(QWidget* parent) {
  return std::make_unique<LoreEditorScreen>(parent);
}

}  // namespace rp::dashboard::lore_editor
