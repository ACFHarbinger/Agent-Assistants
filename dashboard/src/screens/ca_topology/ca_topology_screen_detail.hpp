// Helpers shared by the ca_topology_screen*.cpp files.
#pragma once

#include "ca_topology_screen.hpp"

#include <QContextMenuEvent>
#include <QDateTime>
#include <QFrame>
#include <QHeaderView>
#include <QHBoxLayout>
#include <QKeyEvent>
#include <QMouseEvent>
#include <QSignalBlocker>
#include <QSplitter>
#include <QVBoxLayout>
#include <QWheelEvent>

#include <algorithm>
#include <memory>
#include <utility>
#include <vector>

#include "net/api_client.hpp"

namespace rp::dashboard::ca_topology {

namespace detail_ca_topology_screen {

inline constexpr int kItemPickKind = Qt::UserRole;

inline constexpr int kItemPickId = Qt::UserRole + 1;

inline QString q(const std::string& s) { return QString::fromStdString(s); }

}  // namespace detail_ca_topology_screen

}  // namespace rp::dashboard::ca_topology
