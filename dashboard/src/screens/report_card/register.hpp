#pragma once

#include <memory>

#include "core/screen.h"

class QWidget;

namespace rp::dashboard::report_card {

std::unique_ptr<rp::dashboard::Screen> create_report_card_screen(QWidget* parent = nullptr);

}  // namespace rp::dashboard::report_card
