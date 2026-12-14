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

// Signs in, runs the window in the application's event loop, and repeats for as long as the
// window asks for another account. Returns the exit code.
int run_account_app(const AccountApp& app, SettingsStore& settings, TokenStore& tokens);

// Unsaved review drafts, review positions and saved search presets are work, not cache: when
// an account leaves they are set aside under its name, out of every screen's sight, and
// brought back the next time it signs in here.
void set_aside_account_work(const std::string& name);
void bring_back_account_work(const std::string& name);

// Removes what one account leaves behind under the data root: cached pixmaps, the browser
// pane's cookies and storage, and the remembered screen with its filters and sorts.
void clear_account_state(const std::filesystem::path& data_root);

}  // namespace rp::dashboard
