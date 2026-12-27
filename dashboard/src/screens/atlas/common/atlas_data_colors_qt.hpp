#pragma once

// The Atlas's data colours for Qt code: a QColor to paint with, a QString for a stylesheet.

#include <QColor>
#include <QString>

#include "screens/atlas/common/atlas_data_colors.hpp"

namespace rp::dashboard::atlas {

inline QColor data_qcolor(DataColor c) { return QColor(c.r, c.g, c.b, c.a); }

inline QString data_qhex(DataColor c) { return QString::fromStdString(data_hex(c)); }

}  // namespace rp::dashboard::atlas
