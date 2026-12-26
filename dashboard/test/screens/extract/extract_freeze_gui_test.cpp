// The Extract side panels must not hold up the window while ffmpeg runs. A stand-in ffmpeg
// that takes 3 seconds makes any wait on the GUI thread plain to see.

#include "screens/extract/export/frame_picker_dialog.hpp"
#include "screens/extract/folder/folder_media_grid.hpp"
#include "support/isolated_settings.hpp"
#include "support/stall_meter.hpp"

#include <QApplication>
#include <QDir>
#include <QFile>
#include <QTemporaryDir>

#include <cstdio>
#include <memory>

using namespace rp::dashboard::extract;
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

// Notes each start in `log`, so a test can wait until ffmpeg is really running.
void install_slow_ffmpeg(const QDir& dir, const QString& log) {
  const QString program = dir.filePath("ffmpeg");
  write_file(program, "#!/bin/sh\necho start >> '" + log.toUtf8() + "'\nexec sleep 3\n");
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
  StallMeter closing;
  grid.reset();
  check_stall(closing, "folder grid: closing while thumbnails are made");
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
  return failures ? 1 : 0;
}
