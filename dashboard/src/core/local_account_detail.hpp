// Internal helpers shared by the local_account*.cpp files.
#pragma once

#include <cstddef>
#include <string>

namespace rp::dashboard {
namespace detail_local_account {

inline void wipe(std::string& text) {
  volatile char* bytes = text.data();
  for (std::size_t i = 0; i < text.size(); ++i) bytes[i] = 0;
  text.clear();
}

}  // namespace detail_local_account
}  // namespace rp::dashboard
