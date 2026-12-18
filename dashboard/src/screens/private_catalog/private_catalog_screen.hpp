#pragma once

#include <QPointer>
#include <QWidget>

#include <string>

#include "core/screen.h"
#include "net/api_client.hpp"

class QLabel;
class QProcess;
class QShowEvent;
class QVBoxLayout;

namespace rp::dashboard::private_catalog {

class CatalogWorkspace;

class PrivateCatalogWidget : public QWidget {
 public:
  explicit PrivateCatalogWidget(QWidget* parent = nullptr);
  ~PrivateCatalogWidget() override;
  void set_api(ApiClient* api);
  // Ends the open session (closing a pilot it started) when the target changes or the widget goes away.
  void end_session();
  // Grants are edited in Settings. Explicit launchers check their own key.
  void apply_local_access(bool access, const std::string& key_file);
  // Opens the catalog once when the screen is shown and nothing is open yet.
  void consider_auto_unlock();

 protected:
  void showEvent(QShowEvent* event) override;

 private:
  void open_catalog();
  void open_session(ApiTarget target);
  virtual QProcess* make_catalog_server() const;
  void start_catalog_server();
  void stop_catalog_server();
  QString closed_label() const;
  void show_read_only();
  void close_session(const QString& message);
  void fetch(const QString& route, const QJsonObject& body, ApiCallback callback);

  QPointer<ApiClient> api_;
  QPointer<ApiClient> pinned_;
  QByteArray lease_;
  QVBoxLayout* curator_layout_;
  QLabel* status_;
  CatalogWorkspace* workspace_ = nullptr;
  bool local_gate_ = false;
  bool local_access_ = false;
  std::string key_path_;
  QPointer<QProcess> catalog_serve_;
};

class PrivateCatalogScreen : public Screen {
 public:
  explicit PrivateCatalogScreen(QWidget* parent = nullptr);
  ScreenDescriptor descriptor() const override;
  QWidget* widget() override { return widget_; }
  void attach(const ScreenContext& ctx) override { widget_->set_api(ctx.api); }
  void on_activated(const NavigationRequest& request) override;
  void apply_local_access(bool access, const std::string& key_file) {
    widget_->apply_local_access(access, key_file);
  }
 private:
  PrivateCatalogWidget* widget_;
};

}  // namespace rp::dashboard::private_catalog
