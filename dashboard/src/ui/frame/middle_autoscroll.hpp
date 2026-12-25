#pragma once

// Middle-button autoscroll for ordinary scroll areas. A second middle click,
// Escape, or a click with another button stops it. Text fields keep the
// middle button for paste, and views that already pan with it are left alone.

class QApplication;

namespace rp::dashboard::common {

void install_middle_autoscroll(QApplication& app);

}  // namespace rp::dashboard::common
