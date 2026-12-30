#include "register.hpp"

#include "bot_arena_screen.hpp"

namespace rp::dashboard::bot_arena {

std::unique_ptr<rp::dashboard::Screen> create_bot_arena_screen(QWidget* parent) {
  return std::make_unique<BotArenaScreen>(parent);
}

}  // namespace rp::dashboard::bot_arena
