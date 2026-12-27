#pragma once

// The Atlas pictures of screen_capture (--atlas): see screen_capture_atlas.cpp.

#include <QString>
#include <QStringList>

#include <functional>
#include <memory>

class QTimer;
class QWidget;

namespace rp::dashboard {
class MainWindow;
namespace atlas_shell {
class AtlasWidget;
}
}  // namespace rp::dashboard

namespace rp::dashboard::capture {

class AtlasPictures {
 public:
  // Saves a picture of a widget under a name, at the look the window has now.
  using Shot = std::function<void(QWidget* what, const QString& name)>;

  // `quiet` returns once no request of the window is out. `project` is the capture's own empty
  // project folder: one made-up source file is written there, for the source dialog to show.
  AtlasPictures(MainWindow& window, Shot shot, std::function<void()> quiet, QString project);
  ~AtlasPictures();

  // Fills the Atlas from the fixtures, once. False, with the reason, when one is missing.
  bool load(QString* why);
  // The pictures that need no selection. For every look before `selected` is called for any:
  // the Atlas cannot take a selection back.
  void unselected();
  // `unblock` is the capture's timer that closes dialogs nobody asked for; it is held while a
  // modal dialog of the Atlas is open on purpose.
  void selected(QTimer& unblock);
  // Dialogs that did not open, so that a missing picture is not read as "nothing changed".
  const QStringList& missing() const { return missing_; }

 private:
  struct Ids;

  atlas_shell::AtlasWidget* atlas() const;
  void plain();
  void take(const char* name, QWidget* what = nullptr);

  MainWindow& window_;
  Shot shot_;
  std::function<void()> quiet_;
  QString project_;
  std::unique_ptr<Ids> ids_;
  QStringList missing_;
  bool loaded_ = false;
};

}  // namespace rp::dashboard::capture
