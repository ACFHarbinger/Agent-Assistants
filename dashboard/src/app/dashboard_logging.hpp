#pragma once

// The dashboard's log filters and its optional log file.
//
// logging.level picks the QLoggingCategory rules ("default" keeps the fixed filters main()
// always set; "debug", "info", "warning" and "error" also hide what is below that level).
// QT_LOGGING_RULES still wins. logging.to_file adds a rotating file, 5 x 1 MB, under
// <data_root>/dashboard/logs/dashboard.log; the handler is installed at start, so that one
// needs a relaunch.

#include <QString>

#include <filesystem>
#include <string>
#include <vector>

namespace rp::dashboard::dashboard_logging {

inline constexpr qint64 kMaxLogBytes = 1024 * 1024;
inline constexpr int kLogFiles = 5;

const std::vector<std::string>& level_ids();  // default, debug, info, warning, error
QString filter_rules_for_level(const std::string& level);
void apply_level(const std::string& level);

std::filesystem::path log_dir(const std::filesystem::path& data_root);

// Installs the stderr message handler (with the fixed noise filters). Safe to call again.
void install_message_handler();
// Starts copying every message to <dir>/dashboard.log; false if the file cannot be opened.
bool open_log_file(const std::filesystem::path& dir);
void close_log_file();
bool log_file_open();

// Deletes dashboard.log and its rotated copies. Returns how many files were removed.
int clear_logs(const std::filesystem::path& data_root);

}  // namespace rp::dashboard::dashboard_logging
