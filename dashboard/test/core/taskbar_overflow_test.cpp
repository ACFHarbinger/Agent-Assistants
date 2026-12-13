#include <cmath>
#include <iostream>
#include <string>

#include "core/taskbar_overflow.hpp"

using namespace rp::dashboard;

namespace {

int g_checks = 0;
int g_failures = 0;

void check(bool cond, const std::string& label) {
  ++g_checks;
  if (!cond) {
    std::cerr << "FAIL: " << label << "\n";
    ++g_failures;
  }
}

}  // namespace

int main() {
  auto none = overflow_edges(0, 400, 400);
  check(!none.before && !none.after, "no overflow when tabs fit");
  auto empty = overflow_edges(0, 0, 0);
  check(!empty.before && !empty.after, "empty strip has no overflow");

  auto start = overflow_edges(0, 2000, 400);
  check(!start.before && start.after, "hidden after at start");
  auto mid = overflow_edges(800, 2000, 400);
  check(mid.before && mid.after, "hidden both sides when scrolled");
  auto end = overflow_edges(1600, 2000, 400);
  check(end.before && !end.after, "hidden before at end");

  check(scroll_step(96, 400) == 96, "step is item size");
  check(scroll_step(0, 400) == 240, "step falls back to 60% of view");
  check(next_scroll_offset(0, 2000, 400, 1, 96) == 96, "scroll forward by a tab");
  check(next_scroll_offset(1550, 2000, 400, 1, 96) == 1600, "clamp to max");
  check(next_scroll_offset(20, 2000, 400, -1, 96) == 0, "clamp to zero");

  if (g_failures != 0) {
    std::cerr << g_failures << " of " << g_checks << " checks failed\n";
    return 1;
  }
  std::cout << g_checks << " checks passed\n";
  return 0;
}
