#include "core/taskbar_overflow.hpp"

#include <algorithm>
#include <cmath>

namespace rp::dashboard {

OverflowEdges overflow_edges(double offset, double scroll_size, double client_size) {
  if (client_size <= 0 || scroll_size <= client_size + 1) {
    return OverflowEdges{false, false};
  }
  const double max = scroll_size - client_size;
  return OverflowEdges{offset > 1, offset < max - 1};
}

double scroll_step(double item_size, double view_size) {
  if (item_size > 1) return item_size;
  if (view_size > 1) return std::max(48.0, std::round(view_size * 0.6));
  return 120;
}

double next_scroll_offset(double offset, double scroll_size, double client_size, int direction,
                          double step) {
  const double max = std::max(0.0, scroll_size - client_size);
  const double next = offset + static_cast<double>(direction) * std::max(step, 1.0);
  return std::min(max, std::max(0.0, next));
}

}  // namespace rp::dashboard
