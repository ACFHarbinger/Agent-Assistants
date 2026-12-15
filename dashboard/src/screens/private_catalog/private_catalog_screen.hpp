#pragma once

#include <QDeadlineTimer>
#include <QPointer>
#include <QWidget>

#include <functional>
#include <optional>
#include <string>

#include "core/screen.h"
#include "net/api_client.hpp"

class QCheckBox;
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
  // `key_file` is the path of catalog.key. The file is checked for size only.
  // Access off keeps the catalog locked. Access on opens it when the key is ready.
  void apply_local_access(bool access, const std::string& key_file,
                          std::function<void(bool)> on_change);
  void consider_auto_unlock();

 protected:
  void hideEvent(QHideEvent* event) override;
  void showEvent(QShowEvent* event) override;

 private:
  void unlock();
  // The art server has no catalog session. A normal launch starts the personal
  // catalog server instead, and only for the real catalog.key.
  bool start_catalog_server();
  bool uses_real_catalog_key() const;
  QString locked_label() const;
  void close_session(const QString& message);
  void fetch(const QString& route, const QJsonObject& body, ApiCallback callback);
  std::optional<ApiTarget> session_target() const;

  QPointer<ApiClient> api_;
  QPointer<ApiClient> pinned_;
  QByteArray lease_;
  QDeadlineTimer deadline_;
  QTimer* expiry_;
  QVBoxLayout* curator_layout_;
  QPushButton* unlock_;
  QPushButton* lock_;
  QCheckBox* access_box_ = nullptr;
  QLabel* status_;
  CatalogWorkspace* workspace_ = nullptr;
  bool local_gate_ = false;
  bool local_access_ = false;
  std::string key_path_;
  std::function<void(bool)> on_access_;
  QPointer<QProcess> catalog_serve_;
  bool starting_server_ = false;
};

class PrivateCatalogScreen : public Screen {
 public:
  explicit PrivateCatalogScreen(QWidget* parent = nullptr);
  ScreenDescriptor descriptor() const override;
  QWidget* widget() override { return widget_; }
  void attach(const ScreenContext& ctx) override { widget_->set_api(ctx.api); }
  void on_activated(const NavigationRequest& request) override;
  void on_deactivated() override { widget_->relock(); }
  void apply_local_access(bool access, const std::string& key_file,
                          std::function<void(bool)> on_change) {
    widget_->apply_local_access(access, key_file, std::move(on_change));
  }
 private:
  PrivateCatalogWidget* widget_;
};

}  // namespace rp::dashboard::private_catalog
