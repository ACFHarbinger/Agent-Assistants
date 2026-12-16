#include "app/dashboard_logging.hpp"

#include <QFile>
#include <QLoggingCategory>
#include <QtGlobal>

#include <cstdio>
#include <memory>
#include <mutex>

namespace rp::dashboard::dashboard_logging {

namespace {

// QT_LOGGING_RULES still overrides this. FFmpeg banner is a GPL notice; the QFuture line is
// Qt Multimedia listing more than one audio device.
constexpr const char* kBaseRules =
    "qt.qpa.services.warning=false\n"
    "qt.multimedia.ffmpeg.info=false\n"
    "qt.core.qfuture.continuations.warning=false\n";

struct FileSink {
  std::mutex mutex;
  std::filesystem::path dir;
  std::unique_ptr<QFile> file;
};

FileSink& sink() {
  static FileSink instance;
  return instance;
}

// Set while this thread holds the sink mutex. A Qt message raised inside a QFile call made under
// the lock (open, rename, remove) comes back through the message handler on the same thread;
// it then goes to stderr only instead of locking the non-recursive mutex again.
thread_local bool in_sink = false;

// Locks the sink and marks this thread as inside it.
class SinkLock {
 public:
  explicit SinkLock(FileSink& s) : lock_(s.mutex) { in_sink = true; }
  ~SinkLock() { in_sink = false; }
  SinkLock(const SinkLock&) = delete;
  SinkLock& operator=(const SinkLock&) = delete;

 private:
  std::lock_guard<std::mutex> lock_;
};

QString file_name(const std::filesystem::path& dir, int index) {
  const auto base = dir / "dashboard.log";
  return QString::fromStdString(index == 0 ? base.string() : base.string() + "." + std::to_string(index));
}

// Under the sink mutex.
void rotate(FileSink& s) {
  s.file->close();
  QFile::remove(file_name(s.dir, kLogFiles - 1));
  for (int i = kLogFiles - 2; i >= 0; --i) QFile::rename(file_name(s.dir, i), file_name(s.dir, i + 1));
  s.file->setFileName(file_name(s.dir, 0));
  if (!s.file->open(QIODevice::WriteOnly | QIODevice::Append)) s.file.reset();
}

void write_line(const QByteArray& line) {
  if (in_sink) return;  // a message from inside the sink itself: stderr already has it
  FileSink& s = sink();
  const SinkLock lock(s);
  if (!s.file) return;
  if (s.file->size() + line.size() + 1 > kMaxLogBytes) {
    rotate(s);
    if (!s.file) return;
  }
  s.file->write(line);
  s.file->write("\n");
  s.file->flush();
}

}  // namespace

const std::vector<std::string>& level_ids() {
  static const std::vector<std::string> kLevels = {"default", "debug", "info", "warning", "error"};
  return kLevels;
}

QString filter_rules_for_level(const std::string& level) {
  QString rules;
  if (level == "debug") {
    rules = QStringLiteral("*.debug=true\nqt.*.debug=false\n");
  } else if (level == "info") {
    rules = QStringLiteral("*.debug=false\n");
  } else if (level == "warning") {
    rules = QStringLiteral("*.debug=false\n*.info=false\n");
  } else if (level == "error") {
    rules = QStringLiteral("*.debug=false\n*.info=false\n*.warning=false\n");
  }
  return rules + QString::fromLatin1(kBaseRules);
}

void apply_level(const std::string& level) {
  QLoggingCategory::setFilterRules(filter_rules_for_level(level));
}

std::filesystem::path log_dir(const std::filesystem::path& data_root) {
  return data_root / "dashboard" / "logs";
}

void install_message_handler() {
  apply_level("default");
  qInstallMessageHandler([](QtMsgType type, const QMessageLogContext& ctx, const QString& msg) {
    if (msg.contains(QLatin1String(
            "GBM is not supported with the current configuration. Fallback to Vulkan rendering in Chromium."))) {
      return;
    }
    if (msg.startsWith(QLatin1String("spaVisitChoice:"))) return;
    const QByteArray local = qFormatLogMessage(type, ctx, msg).toLocal8Bit();
    std::fwrite(local.constData(), 1, static_cast<size_t>(local.size()), stderr);
    std::fputc('\n', stderr);
    write_line(local);
  });
}

bool open_log_file(const std::filesystem::path& dir) {
  std::error_code ec;
  std::filesystem::create_directories(dir, ec);
  FileSink& s = sink();
  const SinkLock lock(s);
  s.dir = dir;
  s.file = std::make_unique<QFile>(file_name(dir, 0));
  if (!s.file->open(QIODevice::WriteOnly | QIODevice::Append)) {
    s.file.reset();
    return false;
  }
  return true;
}

void close_log_file() {
  FileSink& s = sink();
  const SinkLock lock(s);
  s.file.reset();
}

bool log_file_open() {
  FileSink& s = sink();
  const SinkLock lock(s);
  return s.file != nullptr;
}

int clear_logs(const std::filesystem::path& data_root) {
  const auto dir = log_dir(data_root);
  FileSink& s = sink();
  const SinkLock lock(s);
  const bool reopen = s.file && s.dir == dir;
  if (reopen) s.file->close();
  int removed = 0;
  for (int i = 0; i < kLogFiles; ++i) {
    if (QFile::remove(file_name(dir, i))) ++removed;
  }
  if (reopen && !s.file->open(QIODevice::WriteOnly | QIODevice::Append)) s.file.reset();
  return removed;
}

}  // namespace rp::dashboard::dashboard_logging
