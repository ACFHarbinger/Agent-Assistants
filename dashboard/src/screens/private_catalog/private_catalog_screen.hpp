#pragma once

#include <QDeadlineTimer>
#include <QPointer>
#include <QWidget>

#include "core/screen.h"
#include "net/api_client.hpp"

class QLabel;
class QPushButton;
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

 protected:
  void hideEvent(QHideEvent* event) override;

 private:
  void unlock();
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
};

class PrivateCatalogScreen : public Screen {
 public:
  explicit PrivateCatalogScreen(QWidget* parent = nullptr);
  ScreenDescriptor descriptor() const override;
  QWidget* widget() override { return widget_; }
  void attach(const ScreenContext& ctx) override { widget_->set_api(ctx.api); }
  void on_deactivated() override { widget_->relock(); }
 private:
  PrivateCatalogWidget* widget_;
};

}  // namespace rp::dashboard::private_catalog
