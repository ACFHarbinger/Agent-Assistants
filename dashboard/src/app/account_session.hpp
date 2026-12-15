#pragma once

// Signing in, switching account and logging out. The dashboard builds its window only once
// it knows who is using it, and builds a new one after a switch, so nothing of the previous
// account (screens, requests, caches, copied headers) is carried over.

#include <QMainWindow>
#include <QString>

#include <filesystem>
#include <functional>
#include <memory>
#include <string>

#include "core/settings_store.hpp"
#include "net/api_client.hpp"
#include "net/token_store.hpp"

namespace rp::dashboard {

struct AccountApp {
  std::filesystem::path data_root;
  std::string control_url;
  // Already bound by the machine chooser. Empty for control-only clients.
  std::string local_profile;
  // False for one-shot runs (--smoke-exit): never wait for a person.
  bool interactive = true;
  // The server was just launched: give it a moment before asking it anything.
  bool expect_server = false;
  // Offered in the chooser while the server does not answer; empty for no offer.
  std::function<void()> start_server;
  // Builds and shows the window for the signed-in client. Called again after a switch,
  // a log out or a rejected token.
  std::function<std::unique_ptr<QMainWindow>(ApiClient&)> make_window;
};

// True when this data root is known to use accounts, so the server is started and asked before
// any window is shown. CA_DASHBOARD_TOKEN alone is no such sign: without accounts the
// dashboard behaves as before, whether or not it is set. Reads LayoutStore's backing file.
bool accounts_expected(const AuthResolution& auth, const SettingsStore& settings);

// Signs in, runs the window in the application's event loop, and repeats for as long as the
// window asks for another account. Returns the exit code.
int run_account_app(const AccountApp& app, SettingsStore& settings, TokenStore& tokens);

// Unsaved review drafts, review positions, saved searches and views, and what a person had
// open are work, not cache. run_account_app sets them aside under the account's name when it
// leaves, out of every screen's sight, and brings them back the next time it signs in here.
// What QSettings holds is shared by every data root of the OS user; the rest is per data root,
// and each has its own record of whose it is.

// Removes what one account leaves behind under the data root: cached pixmaps, the browser
// pane's cookies and storage, and the remembered screen with its filters and sorts.
void clear_account_state(const std::filesystem::path& data_root);

}  // namespace rp::dashboard
