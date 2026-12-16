#include "app/application_settings_dialog.hpp"
#include "app/main_window.hpp"

namespace rp::dashboard {

// Application Settings lives in application_settings_dialog.cpp and its page files; the window
// opens one at a time.
ApplicationSettingsDialog* MainWindow::open_application_settings() {
  if (!settings_) return nullptr;
  if (auto* open = findChild<ApplicationSettingsDialog*>(QString(), Qt::FindDirectChildrenOnly);
      open && open->isVisible()) {
    open->raise();
    open->activateWindow();
    return open;
  }
  auto* dialog = new ApplicationSettingsDialog(this, settings_);
  dialog->open();
  return dialog;
}

}  // namespace rp::dashboard
