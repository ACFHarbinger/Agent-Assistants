// Helpers shared by the ca_board_screen*.cpp files.
#pragma once

#include "ca_board_screen.hpp"

#include <QDate>
#include <QDateTime>
#include <QFrame>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QJsonObject>
#include <QLineEdit>
#include <QSignalBlocker>
#include <QVBoxLayout>

#include "core/settings_store.hpp"
#include "net/api_client.hpp"

namespace rp::dashboard::ca_board {

namespace detail_ca_board_screen {

inline QString q(const std::string& s) { return QString::fromStdString(s); }

}  // namespace detail_ca_board_screen

}  // namespace rp::dashboard::ca_board
