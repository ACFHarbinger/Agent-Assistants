#include "app/main_window.hpp"

#include <QColor>
#include <QGuiApplication>
#include <QIcon>
#include <QKeySequence>
#include <QLinearGradient>
#include <QPainter>
#include <QPen>
#include <QPixmap>
#include <QPolygonF>
#include <QRect>
#include <QScreen>
#include <QShortcut>
#include <QSignalBlocker>

#include <algorithm>
#include <utility>

#include "app/account_badge.hpp"
#include "app/launcher_server_control.hpp"
#include "core/theme.hpp"
#include "ui/frame/layout_store.hpp"
#include "screens/ca_settings/ca_settings_screen.hpp"
#include "screens/private_catalog/private_catalog_screen.hpp"

namespace rp::dashboard {

namespace {

QPixmap paint_app_icon_pixmap(int sz) {
  QPixmap pm(sz, sz);
  pm.fill(Qt::transparent);
  QPainter p(&pm);
  p.setRenderHint(QPainter::Antialiasing, true);
  const qreal s = static_cast<qreal>(sz) / 64.0;
  p.scale(s, s);

  QLinearGradient bg(0, 0, 64, 64);
  bg.setColorAt(0.0, QColor("#2a1712"));
  bg.setColorAt(1.0, QColor("#140d0a"));
  p.setBrush(bg);
  p.setPen(QPen(QColor("#d15648"), 2.5));
  p.drawRoundedRect(QRectF(3, 3, 58, 58), 14, 14);

  p.setBrush(QColor("#221711"));
  p.setPen(QPen(QColor("#f0e2d0"), 2.0));
  p.drawRoundedRect(QRectF(11, 13, 26, 38), 4, 4);

  QLinearGradient accent(15, 18, 54, 43);
  accent.setColorAt(0.0, QColor("#e36d5e"));
  accent.setColorAt(1.0, QColor("#b83b2e"));
  p.setBrush(accent);
  p.setPen(Qt::NoPen);
  p.drawRoundedRect(QRectF(15, 18, 18, 14), 2, 2);

  p.setPen(QPen(QColor("#f0e2d0"), 2.2, Qt::SolidLine, Qt::RoundCap));
  p.drawLine(QPointF(15, 38), QPointF(33, 38));
  p.setPen(QPen(QColor("#9e8777"), 2.2, Qt::SolidLine, Qt::RoundCap));
  p.drawLine(QPointF(15, 44), QPointF(27, 44));

  p.setBrush(accent);
  p.setPen(QPen(QColor("#f0e2d0"), 1.8, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
  QPolygonF tri;
  tri << QPointF(41, 21) << QPointF(54, 32) << QPointF(41, 43);
  p.drawPolygon(tri);

  return pm;
}

}  // namespace

QIcon MainWindow::make_app_icon() {
  QIcon icon;
  icon.addPixmap(paint_app_icon_pixmap(64));
  icon.addPixmap(paint_app_icon_pixmap(128));
  return icon;
}

void MainWindow::set_local_operator(LocalAccountStore* store, const LocalAccount& who) {
  local_accounts_ = store;
  local_operator_ = who;
  setProperty("catalogOperator", QString::fromStdString(who.name));
  has_local_operator_ = store != nullptr && !who.id.empty();
  delete account_watcher_;
  account_watcher_ = nullptr;
  if (!has_local_operator_) return;
  setWindowTitle(QString("Dashboard — %1").arg(QString::fromStdString(who.name)));
  // A second instance may add a collaborator or revoke a live grant. The
  // account file is replaced atomically, so watch the containing directory.
  account_watcher_ = new QFileSystemWatcher(this);
  account_watcher_->addPath(QString::fromStdString((store->data_root() / "dashboard").string()));
  connect(account_watcher_, &QFileSystemWatcher::directoryChanged, this, &MainWindow::refresh_local_access);
  refresh_local_access();
}

void MainWindow::refresh_local_access() {
  *local_accounts_ = LocalAccountStore(local_accounts_->data_root());
  const auto* current = local_accounts_->find(local_operator_.id);
  local_operator_.catalog_access = !local_accounts_->broken() && current && current->catalog_access;
  auto existing = screens_.find("private_catalog");
  if (existing != screens_.end()) wire_catalog_screen(existing->second.get());
  existing = screens_.find("ca-settings");
  if (existing != screens_.end()) wire_account_settings(existing->second.get());
}

bool MainWindow::may_use_private_routes() const {
  return !api_ || !api_->auth().accounts_initialized || api_->auth().role == "overseer";
}

void MainWindow::wire_account_settings(Screen* screen) {
  auto* preferences = dynamic_cast<ca_settings::CaSettingsScreen*>(screen);
  if (!preferences) return;
  auto* tab = qobject_cast<ca_settings::DashboardTab*>(preferences->settings_widget()->tab("dashboard"));
  if (!tab) return;
  tab->set_catalog_accounts(may_use_private_routes() ? local_accounts_ : nullptr, local_operator_.id,
                            [this](bool enabled) {
    local_operator_.catalog_access = enabled;
    auto existing = screens_.find("private_catalog");
    if (existing != screens_.end()) wire_catalog_screen(existing->second.get());
  });
}

void MainWindow::wire_catalog_screen(Screen* screen) {
  auto* catalog = dynamic_cast<private_catalog::PrivateCatalogScreen*>(screen);
  if (!catalog || !has_local_operator_) return;
  const bool allowed = local_operator_.catalog_access && may_use_private_routes();
  catalog->apply_local_access(allowed, allowed ? catalog_key_path().string() : std::string{});
}

MainWindow::MainWindow(ApiClient* api,
                       SettingsStore* settings,
                       ServerLauncher* launcher,
                       std::string data_root,
                       std::string repo_root,
                       std::optional<NavigationRequest> initial_nav,
                       std::string screen_data_root,
                       std::string account_layout_ini,
                       QWidget* parent)
    : QMainWindow(parent),
      api_(api),
      settings_(settings),
      launcher_(launcher),
      data_root_(std::move(data_root)),
      screen_data_root_(std::move(screen_data_root)),
      repo_root_(std::move(repo_root)) {
  setWindowTitle("Dashboard (Native)");
  setWindowIcon(make_app_icon());
  if (!account_layout_ini.empty()) {
    common::LayoutStore::set_backing_file(QString::fromStdString(account_layout_ini));
  } else if (!data_root_.empty()) {
    common::LayoutStore::set_backing_file(common::LayoutStore::backing_file_for_data_root(data_root_));
  }
  build_ui();

  // Register lazy factories for all native screens so first paint only
  // instantiates the active screen (< 1 s startup target).
  server_control_ = std::make_shared<LauncherServerControl>(launcher_);
  register_default_screens();

  // The profile owns theme and text size. The layout file holds the
  // studio's accent and density and is separate for each local operator.
  ThemeOptions initial_opts = ui::ThemeStudioWidget::load_saved_options();
  if (settings_) {
    initial_opts.theme_id = normalize_theme_id(settings_->value("ui.theme"));
    initial_opts.font_scale = QString::fromStdString(settings_->value("ui.font_scale")).toDouble();
  }
  apply_theme_options(initial_opts, false);

  auto* next_q_sc = new QShortcut(QKeySequence(QStringLiteral("Ctrl+Shift+Q")), this);
  QObject::connect(next_q_sc, &QShortcut::activated, this,
                   [this]() { open_next_waiting_question(); });
  auto* inspector_sc = new QShortcut(QKeySequence(QStringLiteral("Ctrl+Shift+I")), this);
  QObject::connect(inspector_sc, &QShortcut::activated, this, [this]() {
    if (inspector_drawer_) inspector_drawer_->toggle_expanded();
  });

  restore_window_geometry();
  const bool start_sidebar_collapsed =
      settings_ ? settings_->get_bool("ui.sidebar_collapsed", false) : false;
  apply_sidebar_collapsed(start_sidebar_collapsed, false);

  if (settings_) {
    // Preferences changed elsewhere (Settings > Dashboard, reload, account switch) apply live.
    // Nothing is written back: a reset key has to stay unset.
    const int subscription = settings_->subscribe([this](const std::string& key,
                                                         const std::string& value) {
      if (key == "ui.theme" && normalize_theme_id(value) != current_theme_) {
        apply_theme(value, false);
      } else if (key == "ui.font_scale") {
        set_font_scale(QString::fromStdString(value).toDouble(), false);
      } else if (key == "ui.sidebar_collapsed" && (value == "true") != sidebar_collapsed_) {
        apply_sidebar_collapsed(value == "true", false);
      } else if (key == "ui.task_tray_collapsed" && task_tray_) {
        const QSignalBlocker block(task_tray_);  // collapsed_changed persists
        task_tray_->set_collapsed(value == "true");
      }
    });
    QObject::connect(this, &QObject::destroyed,
                     [store = settings_, subscription] { store->unsubscribe(subscription); });
  }

  health_timer_ = new QTimer(this);
  health_timer_->setInterval(2000);
  QObject::connect(health_timer_, &QTimer::timeout, this, [this]() { check_control_health(); });

  status_bar_timer_ = new QTimer(this);
  status_bar_timer_->setInterval(5000);
  QObject::connect(status_bar_timer_, &QTimer::timeout, this, [this]() { refresh_status_bar(); });
  status_bar_timer_->start();

  if (launcher_) {
    QObject::connect(launcher_, &ServerLauncher::status_changed, this,
                     [this](const QString& msg) {
                       footer_status_->setText(msg);
                       if (offline_banner_ && !offline_banner_->isHidden() &&
                           offline_banner_label_ && banner_mode_ != BannerMode::PortBusy) {
                         offline_banner_label_->setText(msg);
                       }
                     });
    QObject::connect(launcher_, &ServerLauncher::port_busy, this, [this](const QString& msg) {
      control_online_ = false;
      reactivated_online_ = false;
      health_pill_->setText("Control: port busy");
      update_offline_banner(BannerMode::PortBusy, msg);
      footer_status_->setText(msg);
      health_timer_->start(2000);
    });
    QObject::connect(launcher_, &ServerLauncher::server_crashed, this, [this](const QString& msg) {
      control_online_ = false;
      reactivated_online_ = false;
      health_pill_->setText("Control: crashed");
      update_offline_banner(BannerMode::Crashed, msg);
      footer_status_->setText(msg);
      health_timer_->start(2000);
    });
    QObject::connect(launcher_, &ServerLauncher::server_error, this, [this](const QString& msg) {
      control_online_ = false;
      reactivated_online_ = false;
      if (banner_mode_ != BannerMode::Crashed && banner_mode_ != BannerMode::PortBusy) {
        health_pill_->setText("Control: offline");
        update_offline_banner(BannerMode::Offline, msg);
      }
      footer_status_->setText(msg);
      health_timer_->start(2000);
    });
    QObject::connect(launcher_, &ServerLauncher::server_ready, this, [this](bool) {
      check_control_health();
    });
  }

  if (initial_nav.has_value()) {
    if (!navigate_to(*initial_nav)) {
      navigate_to("overview");
    }
  } else {
    const auto saved_route = common::LayoutStore::load_last_route();
    bool navigated = false;
    if (saved_route.has_value()) {
      navigated = navigate_to(*saved_route);
    }
    if (!navigated) {
      const std::string initial_screen =
          settings_ ? settings_->get_string("ui.last_screen", "overview") : "overview";
      if (!navigate_to(initial_screen)) {
        navigate_to("overview");
      }
    }
  }
}

void MainWindow::reset_layout() {
  common::LayoutStore::clear_all();
  if (settings_) {
    settings_->set_string("ui.last_screen", "overview");
    settings_->set_bool("ui.sidebar_collapsed", false);
    settings_->set_bool("window.has_pos", false);
    settings_->set_bool("window.maximized", false);
    settings_->set_int("window.width", 1360);
    settings_->set_int("window.height", 860);
    settings_->save();
  }

  if (isMaximized()) {
    showNormal();
  }
  resize(1360, 860);
  apply_sidebar_collapsed(false, false);
  if (main_splitter_) {
    main_splitter_->setSizes({240, 1120});
  }
  if (nav_filter_) {
    nav_filter_->clear();
  }
  for (auto& kv : screens_) {
    if (kv.second) {
      kv.second->on_layout_reset();
    }
  }
  if (footer_status_) {
    footer_status_->setText("Reset window layout, splitters, and screen filters to defaults.");
  }
}

void MainWindow::save_layout_state() {
  save_window_geometry();
}

void MainWindow::restore_window_geometry() {
  if (common::LayoutStore::restore_window(this)) {
    return;
  }
  const int w = std::max(800, settings_ ? settings_->get_int("window.width", 1360) : 1360);
  const int h = std::max(600, settings_ ? settings_->get_int("window.height", 860) : 860);
  resize(w, h);

  if (settings_ && settings_->get_bool("window.has_pos", false)) {
    int x = settings_->get_int("window.x", 80);
    int y = settings_->get_int("window.y", 60);
    const QRect candidate(x, y, w, h);
    bool on_any_screen = false;
    for (QScreen* scr : QGuiApplication::screens()) {
      if (scr && scr->availableGeometry().intersects(candidate)) {
        on_any_screen = true;
        break;
      }
    }
    if (!on_any_screen) {
      if (QScreen* primary = QGuiApplication::primaryScreen()) {
        const QRect avail = primary->availableGeometry();
        x = std::clamp(x, avail.left(), std::max(avail.left(), avail.right() - w));
        y = std::clamp(y, avail.top(), std::max(avail.top(), avail.bottom() - h));
      }
    }
    move(x, y);
  }

  if (settings_ && settings_->get_bool("window.maximized", false)) {
    setWindowState(windowState() | Qt::WindowMaximized);
  }
}

void MainWindow::save_window_geometry() {
  common::LayoutStore::save_window(this);
  if (main_splitter_) {
    common::LayoutStore::save_splitter("window", "main", main_splitter_);
  }
  if (!settings_) return;
  const bool maximized = isMaximized();
  const QRect g = maximized && normalGeometry().isValid() ? normalGeometry() : geometry();
  settings_->set_int("window.width", std::max(800, g.width()));
  settings_->set_int("window.height", std::max(600, g.height()));
  settings_->set_int("window.x", g.x());
  settings_->set_int("window.y", g.y());
  settings_->set_bool("window.has_pos", true);
  settings_->set_bool("window.maximized", maximized);
  settings_->save();
}

void MainWindow::paintEvent(QPaintEvent* event) {
  QMainWindow::paintEvent(event);
  if (!first_painted_) {
    first_painted_ = true;
    emit first_painted();
  }
}

void MainWindow::closeEvent(QCloseEvent* event) {
  for (auto& kv : screens_) {
    if (!kv.second->can_close()) {
      event->ignore();
      return;
    }
  }
  if (health_timer_) {
    health_timer_->stop();
  }
  if (status_bar_timer_) {
    status_bar_timer_->stop();
  }
  if (toast_timer_) {
    toast_timer_->stop();
  }
  save_window_geometry();
  // A window closing for another account leaves the server it started running.
  if (launcher_ && !property(kAccountChangeProperty).toBool()) {
    launcher_->stop_if_owned();
  }
  event->accept();
}

}  // namespace rp::dashboard
