#pragma once

#include <QDeadlineTimer>
#include <QPointer>
#include <QWidget>

#include <string>

#include "core/screen.h"
#include "net/api_client.hpp"

class QHideEvent;
class QLabel;
class QProcess;
class QPushButton;
class QShowEvent;
class QTimer;
class QVBoxLayout;

namespace rp::dashboard::private_catalog {

class CatalogWorkspace;

class PrivateCatalogWidget : public QWidget {
 public:
  explicit PrivateCatalogWidget(QWidget* parent = nullptr);
  ~PrivateCatalogWidget() override;
  void set_api(ApiClient* api);
  void relock();
  // Grants are edited in Settings. Explicit launchers check their own key.
  void apply_local_access(bool access, const std::string& key_file);
  void consider_auto_unlock();

 protected:
  void hideEvent(QHideEvent* event) override;
  void showEvent(QShowEvent* event) override;

 private:
  void unlock();
  void open_session(ApiTarget target);
  virtual QProcess* make_catalog_server() const;
  void start_catalog_server();
  void stop_catalog_server();
  QString locked_label() const;
  void close_session(const QString& message);
  void fetch(const QString& route, const QJsonObject& body, ApiCallback callback);

  QPointer<ApiClient> api_;
  QPointer<ApiClient> pinned_;
  QByteArray lease_;
  QDeadlineTimer deadline_;
  QTimer* expiry_;
  QVBoxLayout* curator_layout_;
  QPushButton* unlock_;
  QPushButton* lock_;
  QLabel* status_;
  CatalogWorkspace* workspace_ = nullptr;
  bool local_gate_ = false;
  bool local_access_ = false;
  std::string key_path_;
  QPointer<QProcess> catalog_serve_;
  bool manually_locked_ = false;
};

class PrivateCatalogScreen : public Screen {
 public:
  explicit PrivateCatalogScreen(QWidget* parent = nullptr);
  ScreenDescriptor descriptor() const override;
  QWidget* widget() override { return widget_; }
  void attach(const ScreenContext& ctx) override { widget_->set_api(ctx.api); }
  void on_activated(const NavigationRequest& request) override;
  void on_deactivated() override { widget_->relock(); }
  void apply_local_access(bool access, const std::string& key_file) {
    widget_->apply_local_access(access, key_file);
  }
 private:
  PrivateCatalogWidget* widget_;
};

}  // namespace rp::dashboard::private_catalog
