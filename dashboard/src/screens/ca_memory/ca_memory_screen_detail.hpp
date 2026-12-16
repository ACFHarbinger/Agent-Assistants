// Helpers shared by the ca_memory_screen*.cpp files.
#pragma once

#include "ca_memory_screen.hpp"

#include <QFrame>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QMessageBox>
#include <QSplitter>
#include <QVBoxLayout>

#include <cstdlib>

#include "net/api_client.hpp"

namespace rp::dashboard::agents {

namespace detail_ca_memory_screen {

inline QString qs(const std::string& text) { return QString::fromStdString(text); }

}  // namespace detail_ca_memory_screen

}  // namespace rp::dashboard::agents
