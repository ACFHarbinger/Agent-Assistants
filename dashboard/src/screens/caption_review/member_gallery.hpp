#pragma once

#include <QCache>
#include <QHash>
#include <QIcon>
#include <QImage>
#include <QPersistentModelIndex>
#include <QQueue>
#include <QStringList>
#include <QThreadPool>
#include <QWidget>

#include <functional>

#include "net/api_link.hpp"

class QDialog;
class QListWidget;
class QToolButton;

namespace rp::dashboard::caption_review {

class MemberGallery final : public QWidget {
  Q_OBJECT

 public:
  explicit MemberGallery(QWidget* parent = nullptr);

  void set_api_client(ApiClient* client);
  void clear_cache();
  void show_group(const QString& bundle, const QStringList& files);
  void load_lead(const QString& bundle, const QString& file, QListWidget* list, int row);

 signals:
  void member_selected(const QString& file);
  void override_requested(const QString& file);

 private:
  void pump_thumbnails();
  void inspect(int row);
  void request(const QString& path, bool thumbnail,
               std::function<void(const QImage&, const QString&)> done);

  ApiLink api_{this};
  QString bundle_;
  QStringList files_;
  QToolButton* expand_;
  QListWidget* grid_;
  QPointer<QDialog> viewer_;
  QCache<QString, QIcon> cache_{24 * 1024};  // KiB
  struct Target {
    QPointer<QListWidget> list;
    QPersistentModelIndex index;
  };
  QHash<QString, QList<Target>> waiting_;
  QQueue<QString> queue_;
  int active_ = 0;
  unsigned generation_ = 0;
  QThreadPool decoders_;
};

}  // namespace rp::dashboard::caption_review
