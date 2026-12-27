#include "app/screen_capture_looks.hpp"

#include <QFile>

#include <cerrno>
#include <cstdio>
#include <cstring>
#include <string>
#include <sys/wait.h>
#include <unistd.h>
#include <vector>

namespace rp::dashboard::capture {

const char* const kManifestHeader =
    "file\tasked\ttheme\tdensity\tscale\tasked_size\tpixels\topened\tshown\twaited_ms\tmoving\tsidebar\n";
const char* const kOneOfMany = "--one-of-many";

namespace {

// Runs this program with `arguments` and waits for it. -1 when it could not be started or
// did not end by itself.
int run_self(const QStringList& arguments) {
  std::vector<std::string> owned;
  for (const QString& argument : arguments) owned.push_back(argument.toLocal8Bit().toStdString());
  std::vector<char*> argv;
  for (std::string& argument : owned) argv.push_back(argument.data());
  argv.push_back(nullptr);
  std::fflush(nullptr);  // or the child would print what this process has not printed yet
  const pid_t child = ::fork();
  if (child < 0) return -1;
  if (child == 0) {
    ::execv("/proc/self/exe", argv.data());
    ::execvp(argv[0], argv.data());
    std::fprintf(stderr, "screen_capture: cannot start itself: %s\n", std::strerror(errno));
    ::_exit(2);
  }
  int status = 0;
  while (::waitpid(child, &status, 0) < 0) {
    if (errno != EINTR) return -1;
  }
  return WIFEXITED(status) ? WEXITSTATUS(status) : -1;
}

}  // namespace

int one_process_per_look(const QStringList& arguments, const QDir& folder, const Looks& looks) {
  QFile manifest(folder.filePath(QStringLiteral("manifest.tsv")));
  if (!folder.mkpath(QStringLiteral(".")) || !manifest.open(QIODevice::WriteOnly | QIODevice::Text) ||
      manifest.write(kManifestHeader) < 0) {
    std::fprintf(stderr, "screen_capture: cannot write the manifest in %s\n", qPrintable(folder.path()));
    return 2;
  }
  manifest.close();

  int result = 0;
  for (const QString& theme : looks.themes) {
    for (const QString& density : looks.densities) {
      for (const QString& scale : looks.scales) {
        for (const QString& size : looks.sizes) {
          // A later option replaces an earlier one, so the look goes after what was asked.
          QStringList one = arguments;
          one << QStringLiteral("--themes") << theme << QStringLiteral("--densities") << density
              << QStringLiteral("--scales") << scale << QStringLiteral("--sizes") << size
              << QString::fromLatin1(kOneOfMany);
          const int code = run_self(one);
          if (code != 0 && code != 1) {
            std::fprintf(stderr, "screen_capture: the look %s %s %s %s stopped (%d)\n", qPrintable(theme),
                         qPrintable(density), qPrintable(scale), qPrintable(size), code);
            return code < 0 ? 2 : code;
          }
          if (code == 1) result = 1;
        }
      }
    }
  }
  if (!manifest.open(QIODevice::ReadOnly | QIODevice::Text)) return 2;
  const int pictures = static_cast<int>(manifest.readAll().count('\n')) - 1;
  std::printf("screen_capture: %d pictures in %s (%d looks, a process each)\n", pictures, qPrintable(folder.path()),
              looks.count());
  return result;
}

}  // namespace rp::dashboard::capture
