#pragma once

// Who the dashboard is signed in as, for a header: "name · role" with a menu to switch
// account or log out. Self-contained: give it the client's AuthResolution and connect the
// two signals. It stays hidden while nobody is signed in, so before accounts exist the
// header looks as it always did.

#include <QPushButton>

#include "core/auth.hpp"

namespace rp::dashboard {

// A window property: it is closing for another account, not because the program ends.
inline constexpr const char* kAccountChangeProperty = "rp.accountChange";

class AccountBadge : public QPushButton {
  Q_OBJECT

 public:
  explicit AccountBadge(const AuthResolution& auth, QWidget* parent = nullptr);

 signals:
  void switch_requested();
  void logout_requested();
};

}  // namespace rp::dashboard
