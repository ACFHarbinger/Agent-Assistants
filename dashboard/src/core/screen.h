#pragma once

// Shared Screen interface for the native C++/Qt 6 Rogue Play Dashboard (#216).
// Kept Qt-header-free (forward-declares QWidget) so Qt-free `dashboard/src/core/`
// libraries and ctest unit tests can include it without Qt6 headers.
//
// Other lanes (#217 Extract player, #218 Extract side + Stitch, #219 Review)
// implement `rp::dashboard::Screen` in their own files and register with MainWindow.

#include <functional>
#include <map>
#include <memory>
#include <string>
#include <vector>

class QWidget;

namespace rp::dashboard {

class ApiClient;
class SettingsStore;

struct ScreenDescriptor {
  std::string id;       // Stable route id, e.g. "extract", "stitch", "review"
  std::string label;    // Display name in left nav and header
  std::string group;    // Nav group, e.g. "Dataset & Models", "Art Review"
  std::string summary;  // Short description shown in the header bar
};

struct ScreenCommand {
  std::string id;        // Stable command id, e.g. "blind.reveal"
  std::string label;     // Display label in Ctrl+K command palette
  std::string category;  // Optional group label (defaults to screen label)
  std::string shortcut;  // Optional shortcut badge shown on the right, e.g. "F2"
  std::string keywords;  // Optional extra search terms (space-separated)
  std::function<void()> invoke;
};

struct ShortcutHint {
  std::string keys;         // Key chord label, e.g. "Ctrl+K", "k", "Shift+←"
  std::string description;  // Short human description of what the key does
  std::string category;     // Optional sub-group within the screen, e.g. "Player"
  std::string id{};         // Optional rebind id, e.g. "review.keep"
};

struct NavigationRequest {
  std::string screen_id;
  std::map<std::string, std::string> params;  // Query params, e.g. {"inputs", "<run>:0,2"}
};

struct ScreenContext {
  ApiClient* api = nullptr;          // Loopback control API client (null in Qt-free tests)
  SettingsStore* settings = nullptr; // Persistent local dashboard settings
  std::string data_root;             // Resolved $ROGUE_PLAY_DATA (default ~/RoguePlay-Data)
  std::string ca_data_root;          // The dashboard's own root (CA_HOME, else $ROGUE_PLAY_DATA/ca)
  std::string repo_root;             // Host project checkout for artwork, workflow files and workspace defaults
  std::function<void(const NavigationRequest&)> navigate;
  std::function<void(const std::string&)> set_status;
  bool allow_session_restore = true;  // False when session restore is Off or screen is out of scope
};

class Screen {
 public:
  virtual ~Screen() = default;

  virtual ScreenDescriptor descriptor() const = 0;

  // Returns the root QWidget for this screen. Owned by the Screen or its parent
  // QWidget; kept alive across tab switches so player/editor state never resets.
  virtual QWidget* widget() = 0;

  // Called once after the screen is registered with MainWindow.
  virtual void attach(const ScreenContext& ctx) { (void)ctx; }

  // Called whenever the user navigates to this screen (including deep links).
  virtual void on_activated(const NavigationRequest& request) { (void)request; }

  // Called before switching away; return false to stay (e.g. unsaved changes).
  virtual bool can_leave() { return true; }

  // Called when switching away to another screen (e.g. pause playback if desired).
  virtual void on_deactivated() {}

  // Called before MainWindow closes; return false to veto close.
  virtual bool can_close() { return true; }

  // Opt-in actions surfaced in the Ctrl+K command palette while this screen is active.
  virtual std::vector<ScreenCommand> commands() { return {}; }

  // Opt-in keyboard shortcuts surfaced in the F1 shortcut help overlay while this screen is active.
  virtual std::vector<ShortcutHint> shortcuts() const { return {}; }

  // Called when the user invokes Reset Layout (--reset-layout or Ctrl+K palette)
  // so materialized screens can reset splitters, filters, and sort choices live (#258).
  virtual void on_layout_reset() {}

  // Optional custom session state hooks for screens with structured state beyond
  // generic Qt widget serialization.
  virtual bool uses_custom_session_state() const { return false; }
  virtual std::string save_session_state() const { return {}; }
  virtual void restore_session_state(const std::string& state) { (void)state; }
};

using ScreenFactory = std::function<std::unique_ptr<Screen>(QWidget* parent)>;

}  // namespace rp::dashboard
