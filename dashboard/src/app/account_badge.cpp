#include "app/account_badge.hpp"

#include <QAction>
#include <QMenu>

namespace rp::dashboard {

AccountBadge::AccountBadge(const AuthResolution& auth, QWidget* parent) : QPushButton(parent) {
  setObjectName(QStringLiteral("accountBadge"));
  const bool signed_in = auth.accounts_initialized && !auth.role.empty();
  setVisible(signed_in);  // an explicit hide survives being added to a layout
  if (!signed_in) return;

  const QString name = QString::fromStdString(auth.account_name);
  const QString role = QString::fromStdString(auth.role);
  setText(name + QStringLiteral(" · ") + role);
  setAccessibleName(tr("Signed in as %1, %2").arg(name, role));

  const bool partner = auth.role != "overseer";
  const QString limit = tr("Bus questions, answers, tasks and the project board need an overseer.");
  setToolTip(partner ? accessibleName() + QStringLiteral(". ") + limit : accessibleName());

  auto* menu = new QMenu(this);
  menu->addAction(accessibleName())->setEnabled(false);
  if (partner) menu->addAction(limit)->setEnabled(false);
  menu->addSeparator();
  QAction* switch_action = menu->addAction(tr("Switch account…"));
  switch_action->setObjectName(QStringLiteral("accountSwitch"));
  connect(switch_action, &QAction::triggered, this, &AccountBadge::switch_requested);
  QAction* logout_action = menu->addAction(tr("Log out"));
  logout_action->setObjectName(QStringLiteral("accountLogout"));
  connect(logout_action, &QAction::triggered, this, &AccountBadge::logout_requested);
  setMenu(menu);
}

}  // namespace rp::dashboard
