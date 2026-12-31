#pragma once

#include <memory>

#include "core/screen.h"

class QWidget;

namespace rp::dashboard::stitch_lineage {

std::unique_ptr<rp::dashboard::Screen> create_stitch_lineage_screen(QWidget* parent = nullptr);

}  // namespace rp::dashboard::stitch_lineage
