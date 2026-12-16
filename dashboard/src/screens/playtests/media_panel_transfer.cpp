#include "media_panel.hpp"

#include <QDesktopServices>
#include <QDoubleSpinBox>
#include <QDragEnterEvent>
#include <QDropEvent>
#include <QFile>
#include <QFileDialog>
#include <QFileInfo>
#include <QHBoxLayout>
#include <QIcon>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QMessageBox>
#include <QMimeData>
#include <QPainter>
#include <QNetworkReply>
#include <QPointer>
#include <QProgressBar>
#include <QPushButton>
#include <QSplitter>
#include <QStackedWidget>
#include <QUrl>
#include <QVBoxLayout>

#ifdef RP_PLAYTESTS_HAS_MULTIMEDIA
#include <QAudioOutput>
#include <QMediaPlayer>
#include <QVideoWidget>
#endif

#include "net/api_client.hpp"
#include "qt_json.hpp"

namespace rp::dashboard::playtests {

// Videos are streamed to a file in temp_ chunk by chunk (never a whole-file
// QByteArray) and played once complete: QMediaPlayer cannot send the bearer
// header, and the token must never go into a URL, so it plays the local copy.
void MediaPanel::load_video(const MediaItem& item) {
  if (!temp_.isValid()) {
    message_->setText(tr("No temporary directory available for video."));
    return;
  }
  const int token = view_token_;
  const QString ext = QFileInfo(QString::fromStdString(item.filename)).suffix().toLower();
  const QString path = temp_.filePath(QStringLiteral("%1-%2.%3")
                                          .arg(QString::fromStdString(item.id), QString::number(token),
                                               ext.isEmpty() ? QStringLiteral("mp4") : ext));
  auto* file = new QFile(path);
  if (!file->open(QIODevice::WriteOnly)) {
    delete file;
    message_->setText(tr("Cannot write the temporary video file."));
    return;
  }
  current_file_ = path;
  progress_->setValue(0);
  progress_->setVisible(true);
  cancel_btn_->setVisible(true);
  QPointer<MediaPanel> self(this);
  const QString fname = QString::fromStdString(item.filename);
  download_ = api_->get_to_device(
      QString::fromStdString(media_path(sid_, item.id)), file,
      [self, token, fname](qint64 got, qint64 total) {
        if (!self || token != self->view_token_) return;
        if (total > 0) self->progress_->setValue(static_cast<int>(got * 100 / total));
        self->message_->setText(tr("Downloading %1 (%2)...").arg(fname, QString::fromStdString(format_bytes(got))));
      },
      [self, token, path](const ApiResponse& r) {
        if (!self || token != self->view_token_) {
          QFile::remove(path);  // cancelled or superseded
          return;
        }
        self->download_.clear();
        self->progress_->setVisible(false);
        self->cancel_btn_->setVisible(false);
        if (!r.ok) {
          QFile::remove(path);
          self->current_file_.clear();
          self->message_->setText(error_text(r));
          return;
        }
        self->open_btn_->setVisible(true);
        emit self->video_ready(path);
      });
}

void MediaPanel::play_local_video(const QString& path) {
#ifdef RP_PLAYTESTS_HAS_MULTIMEDIA
  ensure_player();
  player_->setSource(QUrl::fromLocalFile(path));
  stack_->setCurrentWidget(video_);
  play_btn_->setEnabled(true);
  player_->play();
#else
  message_->setText(
      tr("Video playback needs QtMultimedia, which this build does not "
         "include. Use \"Open with system viewer\" to watch it."));
  QDesktopServices::openUrl(QUrl::fromLocalFile(path));
#endif
}

void MediaPanel::dragEnterEvent(QDragEnterEvent* e) {
  if (e->mimeData()->hasUrls()) e->acceptProposedAction();
}

void MediaPanel::dropEvent(QDropEvent* e) {
  QStringList paths;
  for (const QUrl& u : e->mimeData()->urls()) {
    if (u.isLocalFile()) paths << u.toLocalFile();
  }
  if (!paths.isEmpty()) {
    e->acceptProposedAction();
    upload_files(paths);
  }
}

int MediaPanel::upload_files(const QStringList& paths) {
  if (!api_ || sid_.empty()) {
    set_status(tr("Select or create a session before adding media."), true);
    return 0;
  }
  int accepted = 0;
  QStringList problems;
  for (const QString& path : paths) {
    const QFileInfo info(path);
    QFile f(path);
    if (!info.isFile() || !f.open(QIODevice::ReadOnly)) {
      problems << tr("%1: cannot read file").arg(info.fileName());
      continue;
    }
    const QByteArray head = f.read(16);
    f.close();
    const auto check = check_upload(info.fileName().toStdString(), info.size(),
                                    head.toStdString());
    if (!check.ok) {
      problems << QStringLiteral("%1: %2").arg(info.fileName(), QString::fromStdString(check.error));
      continue;
    }
    upload_queue_ << path;
    ++accepted;
  }
  if (!problems.isEmpty()) set_status(tr("Skipped - %1").arg(problems.join("; ")), true);
  if (accepted > 0 && !uploading_) start_next_upload();
  return accepted;
}

void MediaPanel::start_next_upload() {
  if (upload_queue_.isEmpty()) {
    uploading_ = false;
    if (upload_changed_) {
      upload_changed_ = false;
      emit session_changed();
    }
    return;
  }
  uploading_ = true;
  const QString path = upload_queue_.takeFirst();
  const QFileInfo info(path);
  auto* file = new QFile(path);
  if (!file->open(QIODevice::ReadOnly)) {
    delete file;
    set_status(tr("Cannot read %1").arg(info.fileName()), true);
    start_next_upload();
    return;
  }
  set_status(tr("Uploading %1 (%2 queued)...").arg(info.fileName(), QString::number(upload_queue_.size())));
  QPointer<MediaPanel> self(this);
  const QString fname = info.fileName();
  api_->post_device(
      QString::fromStdString(media_path(sid_, "")), file,
      {{"X-File-Name", QByteArray::fromStdString(percent_encode(fname.toStdString()))}},
      [self, fname](const ApiResponse& r) {
        if (!self) return;
        if (r.ok) {
          self->upload_changed_ = true;
          self->set_status(tr("Uploaded %1.").arg(fname));
        } else {
          self->set_status(tr("%1: %2").arg(fname, error_text(r)), true);
        }
        self->start_next_upload();
      });
}

}  // namespace rp::dashboard::playtests
