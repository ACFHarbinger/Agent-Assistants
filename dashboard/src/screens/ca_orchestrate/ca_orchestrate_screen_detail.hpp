// Helpers shared by the ca_orchestrate_screen*.cpp files.
#pragma once

#include "screens/ca_orchestrate/ca_orchestrate_screen.hpp"

#include <QDateTime>
#include <QFrame>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QScrollArea>
#include <QVBoxLayout>

#include <algorithm>
#include <utility>

#include "screens/ca_orchestrate/ca_orchestrate_dialogs.hpp"
#include "screens/ca_overview/ca_api_transport.hpp"
#include "screens/ca_overview/ca_tone.hpp"
#include "screens/ca_overview/ca_widgets.hpp"
#include "screens/ca_tasks/ca_widgets.hpp"
#include "screens/ca_terminals/terminal_grid_model.hpp"
#include "screens/server_path/server_path_dialog.hpp"
#include "ui/frame/layout_store.hpp"

namespace rp::dashboard::ca_orchestrate {

namespace detail_ca_orchestrate_screen {

namespace ov = ca_overview_ops;

inline constexpr const char* kRolesKey = "ca_orchestrate/roles";

inline constexpr const char* kWorkDirKey = "ca_orchestrate/work_dir";

inline constexpr const char* kMcpKey = "ca_orchestrate/mcp_config";

inline QString pill_tone(Tone tone) {
  switch (tone) {
    case Tone::kOk:
      return QStringLiteral("ok");
    case Tone::kWarn:
      return QStringLiteral("warn");
    case Tone::kError:
      return QStringLiteral("error");
    default:
      return QStringLiteral("muted");
  }
}

// The same failure text everywhere, with control's own message for a plain 4xx/5xx.
inline std::string failure(const CaReply& reply, const std::string& what) {
  if (reply.status <= 0 || reply.status == 403 || ov::is_not_available(reply)) {
    return ov::describe_failure(reply, what);
  }
  const std::string server = ov::error_text(reply.body);
  return server.empty() ? ov::describe_failure(reply, what) : what + ": " + server;
}

inline Tone failure_tone(const CaReply& reply) { return ov::is_not_available(reply) ? Tone::kMuted : Tone::kError; }

}  // namespace detail_ca_orchestrate_screen

}  // namespace rp::dashboard::ca_orchestrate
