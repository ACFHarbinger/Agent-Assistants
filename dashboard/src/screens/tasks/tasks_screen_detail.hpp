// Internal helpers shared by the tasks_screen*.cpp files.
#pragma once


#include <QButtonGroup>
#include <QCheckBox>
#include <QDialog>
#include <QFileInfo>
#include <QKeyEvent>
#include <QLabel>
#include <QMouseEvent>
#include <QPixmap>
#include <QRegularExpression>
#include <QScreen>
#include <QVBoxLayout>
#include <QClipboard>
#include <QFrame>
#include <QGroupBox>
#include <QGuiApplication>
#include <QHBoxLayout>
#include <QKeySequence>
#include <QLineEdit>
#include <QPlainTextEdit>
#include <QRadioButton>
#include <QSet>
#include <QShortcut>
#include <QTextBrowser>
#include <QTimer>
#include <QUrl>

#include <algorithm>
#include <set>

#include "core/json/json_lite.hpp"

#include "task_image_loader.hpp"
#include "tasks_screen.hpp"

#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wunused-function"
#pragma GCC diagnostic ignored "-Wunused-variable"

namespace rp::dashboard::tasks {


namespace detail_tasks_screen {

inline rp::dashboard::NavigationRequest parse_local_nav_uri(const std::string& raw) {
  rp::dashboard::NavigationRequest req;
  std::string s = raw;
  if (s.rfind("#/", 0) == 0) s.erase(0, 2);
  else if (!s.empty() && s[0] == '/') s.erase(0, 1);
  const size_t qpos = s.find('?');
  req.screen_id = (qpos == std::string::npos) ? s : s.substr(0, qpos);
  if (qpos != std::string::npos) {
    const std::string qs = s.substr(qpos + 1);
    size_t start = 0;
    while (start <= qs.size()) {
      size_t amp = qs.find('&', start);
      const std::string part =
          (amp == std::string::npos) ? qs.substr(start) : qs.substr(start, amp - start);
      if (!part.empty()) {
        size_t eq = part.find('=');
        if (eq == std::string::npos) {
          req.params[part] = "";
        } else {
          req.params[part.substr(0, eq)] = part.substr(eq + 1);
        }
      }
      if (amp == std::string::npos) break;
      start = amp + 1;
    }
  }
  return req;
}

// Embedded images: a markdown line that is only ``![label](path)`` renders as an image card
// instead of inside the note text. Double-click opens it full screen; double-click or Esc closes.
struct NotePart {
  bool image = false;
  QString text;   // markdown, or the image path
  QString label;  // image alt text
};

inline std::vector<NotePart> split_note_images(const QString& markdown) {
  static const QRegularExpression img_line(R"(^\s*!\[([^\]]*)\]\(([^)\s]+)\)\s*$)");
  std::vector<NotePart> parts;
  QStringList text;
  auto flush = [&] {
    const QString joined = text.join('\n');
    if (!joined.trimmed().isEmpty()) parts.push_back({false, joined, {}});
    text.clear();
  };
  for (const QString& line : markdown.split('\n')) {
    const auto m = img_line.match(line);
    if (m.hasMatch()) {
      flush();
      QString path = m.captured(2);
      if (path.startsWith("file://")) path = QUrl(path).toLocalFile();
      parts.push_back({true, path, m.captured(1)});
    } else {
      text << line;
    }
  }
  flush();
  return parts;
}

// The loader of every full-screen view. It is apart from the cards' loader, so a reload of the
// task list behind a view does not drop its image, and it outlives the views: destroying a loader
// waits for its running decode, which would hold the UI thread when a view is closed early.
inline TaskImageLoader* fullscreen_images() {
  static QPointer<TaskImageLoader> images;
  if (!images) images = new TaskImageLoader(QCoreApplication::instance());
  return images;
}

class FullscreenImage : public QLabel {
 public:
  explicit FullscreenImage(const QString& path) {
    setAttribute(Qt::WA_DeleteOnClose);
    setWindowFlag(Qt::Window);
    setAlignment(Qt::AlignCenter);
    setStyleSheet("background: black; color: white;");
    setText(QStringLiteral("Loading image…"));
    const QSize screen =
        QGuiApplication::primaryScreen() ? QGuiApplication::primaryScreen()->size() : QSize(1920, 1080);
    fullscreen_images()->request(path, screen, this, [this, screen](const QImage& image) {
      if (image.isNull()) {
        setText(QStringLiteral("This image could not be read."));
      } else {
        // The loader never enlarges; a picture smaller than the screen is scaled up to fit it here.
        setPixmap(QPixmap::fromImage(image).scaled(screen, Qt::KeepAspectRatio, Qt::SmoothTransformation));
      }
    });
  }

 protected:
  void mouseDoubleClickEvent(QMouseEvent*) override { close(); }
  void keyPressEvent(QKeyEvent* e) override {
    if (e->key() == Qt::Key_Escape) close();
    else QLabel::keyPressEvent(e);
  }
};

// A scaled copy of one image file, filled in when the loader has decoded it. Only the scaled
// copy is kept; full screen decodes the file again.
class TaskImage : public QLabel {
 public:
  TaskImage(const QString& path, const QString& label, const QSize& bound, TaskImageLoader* images,
            QWidget* parent)
      : QLabel(parent), path_(path) {
    setText(QStringLiteral("Loading image…"));
    setProperty("image_path", path);
    images->request(path, bound, this, [this, label](const QImage& image) {
      if (image.isNull()) {
        setWordWrap(true);
        setText(QStringLiteral("Missing image: %1").arg(label.isEmpty() ? path_ : label));
        setObjectName("mutedLabel");
        return;
      }
      setPixmap(QPixmap::fromImage(image));
      setToolTip(QStringLiteral("%1 (double-click for full screen)").arg(label));
      setCursor(Qt::PointingHandCursor);
      loaded_ = true;
    });
  }

 protected:
  void mouseDoubleClickEvent(QMouseEvent*) override {
    if (!loaded_) return;
    auto* view = new FullscreenImage(path_);
    view->showFullScreen();
  }

 private:
  QString path_;
  bool loaded_ = false;
};

// Note images are capped by width only.
inline constexpr int kNoteImageWidth = 760;
inline const QSize kNoteImageBound(kNoteImageWidth, 1 << 16);
// Attachment thumbnails on a task card sit in a fixed box, so cards do not move as they load.
inline const QSize kThumbBound(240, 160);
inline constexpr int kThumbsPerCard = 8;

inline bool is_image_file(const QString& name) {
  static const QSet<QString> kSuffixes = {"png", "jpg", "jpeg", "webp", "gif", "bmp"};
  return kSuffixes.contains(QFileInfo(name).suffix().toLower());
}

}  // namespace detail_tasks_screen
using namespace detail_tasks_screen;

}  // namespace rp::dashboard::tasks

#pragma GCC diagnostic pop
