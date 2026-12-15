#pragma once

// Account screen shown before the main window. Local accounts only: pick one
// or create one, with an optional password. Styled after Image-Toolkit's
// login window (title, name, password, Create Account, Sign in). There is no
// guest vault and no server.

#include <QDialog>

#include "core/local_account.hpp"

class QComboBox;
class QLabel;
class QLineEdit;
class QPushButton;

namespace rp::dashboard {

class SettingsStore;

class LocalLoginWindow : public QDialog {
  Q_OBJECT

 public:
  LocalLoginWindow(LocalAccountStore& accounts, SettingsStore& settings, QWidget* parent = nullptr);

  const LocalAccount& account() const { return account_; }

 private:
  void apply_style();
  void toggle_theme();
  void sign_in();
  void create_account();
  void finish(const LocalAccount& account);
  void set_status(const QString& text);

  LocalAccountStore& accounts_;
  SettingsStore& settings_;
  LocalAccount account_;
  bool light_ = false;
  QLabel* title_ = nullptr;
  QComboBox* name_ = nullptr;
  QLineEdit* password_ = nullptr;
  QLabel* status_ = nullptr;
  QPushButton* create_ = nullptr;
  QPushButton* sign_in_ = nullptr;
};

}  // namespace rp::dashboard
