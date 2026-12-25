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
#include <QStyle>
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
#include "task_image_window.hpp"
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
// instead of inside the note text. Open the source file on demand.
struct NotePart {
  bool image = false;
  QString text;   // markdown, or the image path
  QString label;  // image alt text
};

inline std::vector<NotePart> split_note_images(const QString& markdown) {
  // Local attachment paths and decoded file URLs can contain spaces.
  static const QRegularExpression img_line(R"(^\s*!\[([^\]]*)\]\(([^)]+)\)\s*$)");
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
      QString path = m.captured(2).trimmed();
      if (path.startsWith('<') && path.endsWith('>')) path = path.mid(1, path.size() - 2);
      if (path.startsWith("file://")) path = QUrl(path).toLocalFile();
      parts.push_back({true, path, m.captured(1)});
    } else {
      text << line;
    }
  }
  flush();
  return parts;
}

// A card keeps only a scaled preview. The window requests the original.
class TaskImage : public QLabel {
 public:
  TaskImage(const QString& path, const QString& label, const QSize& bound, TaskImageLoader* images,
            QWidget* parent)
      : QLabel(parent), path_(path), label_(label), bound_(bound), images_(images) {
    setTextFormat(Qt::PlainText);
    setText(QStringLiteral("Loading image…"));
    setProperty("image_path", path);
    // A hidden list still asks at once, so tests that never show the widget
    // keep their decode order. A visible list waits until the card is near
    // the viewport, otherwise opening Tasks decodes every attachment.
    if (!tasks_list_is_visible(parent)) start_load();
  }

  bool waiting() const { return !started_; }

  void start_load() {
    if (started_ || !images_) return;
    started_ = true;
    const QString label = label_;
    images_->request(path_, bound_, this, [this, label](const QImage& image) {
      if (image.isNull()) {
        setWordWrap(true);
        setText(QStringLiteral("Missing image: %1").arg(label.isEmpty() ? path_ : label));
        setObjectName("mutedLabel");
        return;
      }
      setPixmap(QPixmap::fromImage(image));
      setToolTip(tr("Double-click or press Enter to inspect the original image"));
      setAccessibleName(label.isEmpty() ? QFileInfo(path_).fileName() : label);
      setFocusPolicy(Qt::StrongFocus);
      setCursor(Qt::PointingHandCursor);
      loaded_ = true;
    });
  }

 protected:
  void mouseDoubleClickEvent(QMouseEvent* event) override {
    if (!loaded_ || event->button() != Qt::LeftButton) return;
    const QRect shown = QStyle::alignedRect(layoutDirection(), alignment(),
                                            pixmap().deviceIndependentSize().toSize(), contentsRect());
    if (shown.isEmpty()) return;
    const QPointF point = event->position() - shown.topLeft();
    open(shown.contains(event->pos()) ? QPointF(point.x() / shown.width(), point.y() / shown.height())
                                      : QPointF(0.5, 0.5));
  }

  void keyPressEvent(QKeyEvent* event) override {
    if (loaded_ && (event->key() == Qt::Key_Return || event->key() == Qt::Key_Enter ||
                    event->key() == Qt::Key_Space)) {
      open({0.5, 0.5});
      return;
    }
    QLabel::keyPressEvent(event);
  }

 private:
  void open(QPointF interest) {
    auto* view = new TaskImageWindow(path_, label_, interest, window());
    view->show();
  }

  static bool tasks_list_is_visible(QWidget* parent) {
    for (QWidget* walk = parent; walk; walk = walk->parentWidget()) {
      if (walk->objectName() == QLatin1String("tasksWidget")) return walk->isVisible();
    }
    return false;
  }

  QString path_;
  QString label_;
  QSize bound_;
  TaskImageLoader* images_ = nullptr;
  bool started_ = false;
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
