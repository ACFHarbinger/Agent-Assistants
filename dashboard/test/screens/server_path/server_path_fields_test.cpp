// Every server path field in the Agents screens has a browse button that asks the server.
#include <QAction>
#include <QApplication>
#include <QDialog>

#include <cstdio>
#include <cstdlib>
#include <string>

#include "screens/ca_ops/ca_ops_screen.hpp"
#include "screens/ca_orchestrate/ca_orchestrate_screen.hpp"
#include "screens/ca_settings/ca_settings_screen.hpp"
#include "screens/ca_terminals/ca_terminals_screen.hpp"

namespace {

void check(bool ok, const char* what) {
  if (ok) return;
  std::fprintf(stderr, "FAIL: %s\n", what);
  std::exit(1);
}

class CountingServer : public rp::dashboard::ca_overview_ops::CaTransport {
 public:
  int roots_asked = 0;
  void send(const std::string&, const std::string& path, const std::string&,
            rp::dashboard::ca_overview_ops::CaReplyFn done) override {
    if (path == "/fs/roots") {
      ++roots_asked;
      return done({200, R"({"roots": []})", ""});
    }
    done({404, R"({"error": "not found"})", ""});
  }
};

void press_all(QWidget& screen, CountingServer& server, int expected, const char* name) {
  const auto actions = screen.findChildren<QAction*>("serverBrowse");
  if (actions.size() != expected) std::fprintf(stderr, "%s: %d fields\n", name, static_cast<int>(actions.size()));
  check(actions.size() == expected, name);
  for (QAction* action : actions) {
    const int before = server.roots_asked;
    action->trigger();
    check(server.roots_asked == before + 1, "the picker asked the screen's own server");
    for (QDialog* dialog : screen.findChildren<QDialog*>("serverPathDialog")) delete dialog;
  }
}

}  // namespace

int main(int argc, char** argv) {
  QApplication app(argc, argv);
  CountingServer server;
  rp::dashboard::ca_overview_ops::CaOpsWidget ops(nullptr, &server);
  press_all(ops, server, 1, "ca_ops");
  rp::dashboard::ca_settings::CaSettingsWidget settings(nullptr, &server);
  press_all(settings, server, 1, "ca_settings");
  rp::dashboard::ca_orchestrate::CaOrchestrateWidget orchestrate(nullptr, &server, &server);
  press_all(orchestrate, server, 2, "ca_orchestrate");
  rp::dashboard::ca_terminals::CaTerminalsWidget terminals(nullptr, &server);
  press_all(terminals, server, 1, "ca_terminals");  // not the workspace: shells start on this computer
  std::puts("server_path_fields_test: PASS");
  return 0;
}
