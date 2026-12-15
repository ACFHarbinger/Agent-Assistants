// Internal helpers shared by the tasks_screen*.cpp files.
#pragma once


#include <QButtonGroup>
#include <QCheckBox>
#include <QDialog>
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

class FullscreenImage : public QLabel {
 public:
  explicit FullscreenImage(const QPixmap& pm) {
    setAttribute(Qt::WA_DeleteOnClose);
    setWindowFlag(Qt::Window);
    setAlignment(Qt::AlignCenter);
    setStyleSheet("background: black;");
    const QSize screen = QGuiApplication::primaryScreen() ? QGuiApplication::primaryScreen()->size() : pm.size();
    setPixmap(pm.scaled(screen, Qt::KeepAspectRatio, Qt::SmoothTransformation));
  }

 protected:
  void mouseDoubleClickEvent(QMouseEvent*) override { close(); }
  void keyPressEvent(QKeyEvent* e) override {
    if (e->key() == Qt::Key_Escape) close();
    else QLabel::keyPressEvent(e);
  }
};

class NoteImage : public QLabel {
 public:
  NoteImage(const QString& path, const QString& label, QWidget* parent) : QLabel(parent), full_(path) {
    if (full_.isNull()) {
      setText(QStringLiteral("Missing image: %1").arg(label.isEmpty() ? path : label));
      setObjectName("mutedLabel");
      return;
    }
    const int w = std::min(full_.width(), 760);
    setPixmap(full_.scaledToWidth(w, Qt::SmoothTransformation));
    setToolTip(QStringLiteral("%1 (double-click for full screen)").arg(label));
    setCursor(Qt::PointingHandCursor);
  }

 protected:
  void mouseDoubleClickEvent(QMouseEvent*) override {
    if (full_.isNull()) return;
    auto* view = new FullscreenImage(full_);
    view->showFullScreen();
  }

 private:
  QPixmap full_;
};

}  // namespace detail_tasks_screen
using namespace detail_tasks_screen;

}  // namespace rp::dashboard::tasks

#pragma GCC diagnostic pop
