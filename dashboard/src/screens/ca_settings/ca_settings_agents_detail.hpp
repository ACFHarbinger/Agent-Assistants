// Helpers shared by the ca_settings_agents*.cpp files.
#pragma once

#include <QFrame>
#include <QGridLayout>
#include <QSignalBlocker>

#include <algorithm>
#include <set>
#include <tuple>

#include "screens/ca_overview/ca_tone.hpp"
#include "screens/ca_settings/ca_settings_tabs.hpp"
#include "screens/ca_settings/ca_settings_widgets.hpp"

namespace rp::dashboard::ca_settings {

namespace detail_ca_settings_agents {

inline QLabel* bold(QWidget* parent, const QString& text) {
  auto* label = new QLabel(text, parent);
  QFont f = label->font();
  f.setBold(true);
  label->setFont(f);
  return label;
}

}  // namespace detail_ca_settings_agents

}  // namespace rp::dashboard::ca_settings
