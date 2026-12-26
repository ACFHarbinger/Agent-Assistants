// The Extract side panels must not hold up the window while ffmpeg runs, a page loads or files
// are written. A stand-in ffmpeg that takes 3 seconds makes any wait on the GUI thread plain.

#include "screens/extract/export/frame_picker_dialog.hpp"
#include "screens/extract/folder/folder_media_grid.hpp"
#include "screens/extract/image_cutter/image_cutter_panel.hpp"
#include "support/hold_jobs.hpp"
#include "support/isolated_settings.hpp"
#include "support/stall_meter.hpp"

#include <QApplication>
#include <QDir>
#include <QFile>
#include <QImage>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QPainter>
#include <QProgressBar>
#include <QPushButton>
#include <QTemporaryDir>

#include <fcntl.h>
#include <sys/ioctl.h>
#include <sys/stat.h>
#include <unistd.h>

#include <cstdio>
#include <memory>

using namespace rp::dashboard::extract;
using rp::dashboard::test::HoldJobs;
using rp::dashboard::test::StallMeter;

namespace {

constexpr qint64 kMaxStallMs = 1000;
int failures = 0;

void check(bool ok, const char* what) {
  std::printf("%s: %s\n", ok ? "ok" : "FAIL", what);
  if (!ok) ++failures;
}

void check_stall(StallMeter& meter, const char* what) {
  const auto gap = meter.longest_gap();
  std::printf("%s: %s (longest stall %lld ms)\n", gap < kMaxStallMs ? "ok" : "FAIL", what,
              static_cast<long long>(gap));
  if (gap >= kMaxStallMs) ++failures;
}

void write_file(const QString& path, const QByteArray& bytes) {
  QFile file(path);
  if (!file.open(QIODevice::WriteOnly) || file.write(bytes) != bytes.size())
    qFatal("cannot write %s", qPrintable(path));
}

// Leaves a half-written picture and notes each start in `log`, so a test can wait until ffmpeg
// is really running.
void install_slow_ffmpeg(const QDir& dir, const QString& log) {
  const QString program = dir.filePath("ffmpeg");
  write_file(program, "#!/bin/sh\nfor out; do :; done\n"
                      "case \"$out\" in *.jpg) echo half > \"$out\";; esac\n"
                      "echo start >> '" + log.toUtf8() + "'\nexec sleep 3\n");
  QFile::setPermissions(program, QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner);
  qputenv("PATH", dir.path().toUtf8() + ":" + qgetenv("PATH"));
}

int starts(const QString& log) {
  QFile file(log);
  return file.open(QIODevice::ReadOnly) ? int(file.readAll().count('\n')) : 0;
}

void frame_picker_does_not_wait_for_ffmpeg(const QString& log) {
  const int before = starts(log);
  auto picker = std::make_unique<FramePickerDialog>("clip.mp4", 10000, 24.0, 2000);
  StallMeter meter;
  check(meter.pump_until([&] { return starts(log) > before; }), "the first preview started");
  picker->set_frame_index(72);
  check(meter.pump_until([&] { return starts(log) > before + 1; }),
        "moving to another frame starts a new preview");
  check_stall(meter, "frame picker: moving the slider during a preview");
  StallMeter closing;
  picker.reset();
  check_stall(closing, "frame picker: closing during a preview");
}

void folder_grid_does_not_wait_for_ffmpeg(const QDir& root, const QString& log) {
  root.mkpath("videos");
  for (const char* name : {"videos/a.mp4", "videos/b.mp4"}) write_file(root.filePath(name), "v");
  const auto videos = root.filePath("videos").toStdString();
  const auto out = root.filePath("out").toStdString();
  const auto thumbs = root.filePath("thumbs").toStdString();
  const int before = starts(log);
  auto grid = std::make_unique<FolderMediaGridWidget>();
  grid->set_folder(videos, out, thumbs);
  StallMeter meter;
  check(meter.pump_until([&] { return starts(log) > before; }), "the first thumbnail started");
  grid->set_folder(videos, out, thumbs);
  check_stall(meter, "folder grid: opening a folder while thumbnails are made");
  check(meter.pump_until([&] { return starts(log) > before + 1; }), "the second folder started");
  const auto half_made = [&] { return QDir(root.filePath("thumbs")).entryList({"*.tmp.jpg"}, QDir::Files).size(); };
  check(half_made() > 0, "folder grid: a thumbnail is half made");
  StallMeter closing;
  grid.reset();
  check_stall(closing, "folder grid: closing while thumbnails are made");
  check(meter.pump_until([&] { return half_made() == 0; }), "folder grid: no half-made thumbnail is left behind");
}

void folder_grid_shows_cached_thumbnails(const QDir& root) {
  const auto videos = root.filePath("videos").toStdString();
  const auto out = root.filePath("out").toStdString();
  const auto thumbs = root.filePath("thumbs").toStdString();
  QImage red(240, 136, QImage::Format_RGB32);
  red.fill(Qt::red);
  root.mkpath("thumbs");
  for (const auto& entry : scan_folder_videos(videos, out, thumbs))
    if (!red.save(QString::fromStdString(entry.thumb_cache_path), "JPG")) qFatal("no thumbnail");
  FolderMediaGridWidget grid;
  grid.set_folder(videos, out, thumbs);
  StallMeter meter;
  check(meter.pump_until([&] { return grid.cached_thumb_count() == 2; }), "folder grid: cached thumbnails load");
  const auto centre = [&] {
    const auto tile = grid.list_widget()->item(0)->icon().pixmap(120, 68).toImage();
    return tile.pixelColor(tile.rect().center());
  };
  check(centre().red() > 200 && centre().green() < 50, "folder grid: the tile shows its thumbnail");
  // Redrawing a tile uses the picture in memory: it survives losing the file.
  QDir(root.filePath("thumbs")).removeRecursively();
  grid.set_active_video_path(root.filePath("videos/a.mp4"));
  check(centre().red() > 200 && centre().green() < 50, "folder grid: redrawing reads no file");
}

// A file that blocks whoever writes it until open(), so a cut can be caught in the middle. It is
// a pipe that holds less than one picture.
class BlockedFile {
 public:
  explicit BlockedFile(const QString& path) : path_(QFile::encodeName(path)) {
    if (mkfifo(path_.constData(), 0600) != 0) qFatal("mkfifo failed");
    fd_ = ::open(path_.constData(), O_RDWR | O_NONBLOCK);
    if (fd_ < 0 || ::fcntl(fd_, F_SETPIPE_SZ, 4096) < 0) qFatal("cannot open the pipe");
  }
  ~BlockedFile() {
    ::close(fd_);
    ::unlink(path_.constData());
  }
  // True once someone is writing it.
  bool reached() const {
    int waiting = 0;
    return ::ioctl(fd_, FIONREAD, &waiting) == 0 && waiting > 0;
  }
  void open() {
    const int reader = ::open(path_.constData(), O_RDONLY | O_NONBLOCK);
    ::close(fd_);  // it could also write, which would hide the end of the file
    fd_ = reader;
  }
  // Reads what is there. True once the writer has written something and closed it.
  bool drained() {
    char buffer[65536];
    ssize_t n;
    while ((n = ::read(fd_, buffer, sizeof buffer)) > 0) written_ = true;
    return written_ && n == 0;
  }

 private:
  QByteArray path_;
  int fd_ = -1;
  bool written_ = false;
};

// A comic page of noise with white gutters.
QImage page(int columns, int rows) {
  QImage image(columns * 200 + 20, rows * 200 + 20, QImage::Format_RGB32);
  quint32 noise = 1;
  for (int y = 0; y < image.height(); ++y)
    for (int x = 0; x < image.width(); ++x) {
      noise = noise * 1664525 + 1013904223;
      image.setPixel(x, y, 0xff000000 | ((noise >> 8) & 0x7f7f7f));
    }
  QPainter painter(&image);
  for (int i = 0; i <= columns; ++i) painter.fillRect(i * 200, 0, 20, image.height(), Qt::white);
  for (int i = 0; i <= rows; ++i) painter.fillRect(0, i * 200, image.width(), 20, Qt::white);
  return image;
}

void image_cutter_works_in_the_background(const QDir& root) {
  root.mkpath("pages");
  const auto path = root.filePath("pages/page.png");
  if (!page(4, 3).save(path)) qFatal("no page");
  ImageCutterConfig config;
  config.source_path = path.toStdString();
  config.out_dir = root.filePath("cuts").toStdString();
  config.arrangement = SheetArrangement::AutoPanels;

  auto panel = std::make_unique<ImageCutterPanel>();
  QPushButton* cut = nullptr;
  for (auto* button : panel->findChildren<QPushButton*>())
    if (button->text() == "Cut Frames") cut = button;
  const auto says = [&](const char* text) {
    for (const auto* label : panel->findChildren<QLabel*>())
      if (label->text().contains(text)) return true;
    return false;
  };
  StallMeter meter;
  {
    HoldJobs finding(HoldJobs::Kind::Process);
    {
      HoldJobs loading;
      panel->set_config(config);
      check(says("Loading page.png") && !cut->isEnabled(), "cutter: says it is loading and cannot cut yet");
    }
    check(meter.pump_until([&] { return says("Finding panels"); }) && !cut->isEnabled(),
          "cutter: the page loads, and its panels are looked for in the background");
  }
  check(meter.pump_until([&] { return cut->isEnabled(); }), "cutter: the search finishes");
  check(panel->detected_panels().size() == 12, "cutter: every panel is found");

  size_t reported = 0;
  QObject::connect(panel.get(), &ImageCutterPanel::cut_completed,
                   [&](const std::vector<GalleryItem>& items) { reported = items.size(); });
  const auto files = [&] { return QDir(root.filePath("cuts")).entryList({"*.png"}, QDir::Files).size(); };
  auto* bar = panel->findChild<QProgressBar*>();
  root.mkpath("cuts");
  const auto third = root.filePath("cuts/page_p003.png");
  {
    BlockedFile blocked(third);
    panel->start_cut_now();
    check(meter.pump_until([&] { return blocked.reached() && bar->value() == 2 * 100 / 12; }),
          "cutter: progress shows two files done while the third is written");
    panel->cancel_cut();
    check(panel->is_running() && says("Stopping"), "cutter: Cancel lets the file being written finish");
    blocked.open();
    check(meter.pump_until([&] { return blocked.drained() && !panel->is_running(); }), "cutter: then the cut stops");
    check(reported == 3 && files() == 2, "cutter: Cancel reports what was written and writes no more");
  }
  panel->start_cut_now();
  check(meter.pump_until([&] { return !panel->is_running(); }), "cutter: the cut finishes");
  check(reported == 12 && files() == 12, "cutter: every panel is saved");

  // A path typed while another page loads is kept, and settings without a page clear the message.
  auto* source = panel->findChild<QLineEdit*>();
  {
    HoldJobs loading;
    panel->set_config(config);
    source->setText("/another/page.png");
  }
  check(meter.pump_until([&] { return cut->isEnabled(); }), "cutter: the page loads again");
  check(source->text() == "/another/page.png", "cutter: a path typed meanwhile is kept");
  {
    HoldJobs loading;
    panel->set_config(config);
    panel->set_config({});
    check(says("No image loaded") && !says("Loading"), "cutter: settings without a page stop the loading");
  }
  panel->set_config(config);
  check(meter.pump_until([&] { return cut->isEnabled(); }), "cutter: and the page can be opened again");

  // Closing in the middle of a cut.
  QDir(root.filePath("cuts")).removeRecursively();
  root.mkpath("cuts");
  {
    BlockedFile blocked(third);
    panel->start_cut_now();
    check(meter.pump_until([&] { return blocked.reached(); }), "cutter: another cut is under way");
    panel.reset();
    blocked.open();
    check(meter.pump_until([&] { return blocked.drained(); }), "cutter: closing does not wait for it");
    meter.pump_for(50);
    check(files() == 2, "cutter: closing stops it");
  }
  check_stall(meter, "cutter: loading, cutting, cancelling and closing");
}

}  // namespace

int main(int argc, char** argv) {
  rp::dashboard::test::IsolatedSettings isolated_settings;
  QApplication app(argc, argv);
  QTemporaryDir tmp;
  if (!tmp.isValid()) return 1;
  const QDir root(tmp.path());
  root.mkpath("bin");
  const QString log = root.filePath("ffmpeg.log");
  install_slow_ffmpeg(QDir(root.filePath("bin")), log);

  frame_picker_does_not_wait_for_ffmpeg(log);
  folder_grid_does_not_wait_for_ffmpeg(root, log);
  folder_grid_shows_cached_thumbnails(root);
  image_cutter_works_in_the_background(root);
  return failures ? 1 : 0;
}
