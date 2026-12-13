#pragma once

// Qt-free port of Second-Mind `frontend/src/taskbar/overflow.ts`.
// Used when a strip of surfaces (nav, status pills, taskbar) overflows.

namespace rp::dashboard {

struct OverflowEdges {
  bool before = false;
  bool after = false;
};

OverflowEdges overflow_edges(double offset, double scroll_size, double client_size);
double scroll_step(double item_size, double view_size);
double next_scroll_offset(double offset, double scroll_size, double client_size, int direction,
                          double step);

}  // namespace rp::dashboard
