// Internal helpers shared by the workbench_widget*.cpp files.
#pragma once

#include "screens/workbench/workbench_widget.hpp"

#include <QCheckBox>
#include <QComboBox>
#include <QDoubleSpinBox>
#include <QFile>
#include <QFileDialog>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QPlainTextEdit>
#include <QPointer>
#include <QPushButton>
#include <QSaveFile>
#include <QScrollArea>
#include <QSignalBlocker>
#include <QSpinBox>
#include <QSplitter>
#include <QTabWidget>
#include <QTimer>
#include <QVBoxLayout>

#include <algorithm>
#include <cmath>
#include <limits>
#include <set>

#include "screens/workbench/workbench_canvas.hpp"

#include "net/api_client.hpp"

#include "screens/workbench/workbench_widget.hpp"

#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wunused-function"
#pragma GCC diagnostic ignored "-Wunused-variable"

namespace rp::dashboard::workbench {


namespace detail_workbench_widget {

inline bool write_text_atomic(const QString& path, const std::string& content, QString* error) {
  QSaveFile f(path);
  if (!f.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
    if (error) *error = f.errorString();
    return false;
  }
  const QByteArray bytes = QByteArray::fromStdString(content);
  if (f.write(bytes) != bytes.size() || !f.commit()) {
    if (error) *error = f.errorString();
    return false;
  }
  return true;
}

inline bool read_text_file(const QString& path, std::string* out, QString* error) {
  QFile f(path);
  if (!f.open(QIODevice::ReadOnly)) {
    if (error) *error = f.errorString();
    return false;
  }
  if (out) *out = f.readAll().toStdString();
  return true;
}

inline bool is_terminal_status(const std::string& s) {
  return s == "done" || s == "failed" || s == "cancelled" || s == "error" || s == "completed";
}

}  // namespace detail_workbench_widget
using namespace detail_workbench_widget;

}  // namespace rp::dashboard::workbench

#pragma GCC diagnostic pop
