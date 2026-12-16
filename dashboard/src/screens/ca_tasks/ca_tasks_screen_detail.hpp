// Helpers shared by the ca_tasks_screen*.cpp files.
#pragma once

#include "ca_tasks_screen.hpp"

#include <algorithm>

#include <QFrame>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QJsonObject>
#include <QSplitter>
#include <QVBoxLayout>

#include "net/api_client.hpp"

namespace rp::dashboard::ca_tasks {

namespace detail_ca_tasks_screen {

inline QString q(const std::string& s) { return QString::fromStdString(s); }

}  // namespace detail_ca_tasks_screen

}  // namespace rp::dashboard::ca_tasks
