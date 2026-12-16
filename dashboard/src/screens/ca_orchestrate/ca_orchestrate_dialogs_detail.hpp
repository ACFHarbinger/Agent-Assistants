// Helpers shared by the ca_orchestrate_dialogs*.cpp files.
#pragma once

#include "screens/ca_orchestrate/ca_orchestrate_dialogs.hpp"

#include <QFontDatabase>
#include <QFrame>
#include <QHBoxLayout>
#include <QKeyEvent>
#include <QScrollArea>

#include "screens/ca_overview/ca_tone.hpp"
#include "screens/ca_overview/ca_widgets.hpp"
#include "screens/ca_tasks/ca_widgets.hpp"

namespace rp::dashboard::ca_orchestrate {

namespace detail_ca_orchestrate_dialogs {

inline QPushButton* button(QWidget* parent, const QString& text, const char* name) {
  auto* b = new QPushButton(text, parent);
  b->setObjectName(name);
  return b;
}

}  // namespace detail_ca_orchestrate_dialogs

}  // namespace rp::dashboard::ca_orchestrate
