#pragma once

#include "screens/extract/extract_screen.hpp"
#include "screens/extract/export/frame_picker_dialog.hpp"
#include <QDateTime>
#include <QDesktopServices>
#include <QDragEnterEvent>
#include <QDropEvent>
#include <QFileDialog>
#include <QFrame>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QImage>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QMenu>
#include <QMimeData>
#include <QPushButton>
#include <QScrollArea>
#include <QSplitter>
#include <QTabWidget>
#include <QTimer>
#include <QUrl>
#include <QVBoxLayout>
#include <algorithm>
#include <cstdlib>
#include <ctime>
#include <filesystem>
#include <utility>
#include "net/api_client.hpp"
#include "core/settings_store.hpp"
#include "ui/frame/layout_store.hpp"

namespace rp::dashboard {

namespace detail_extract_screen {


constexpr const char* kSettingsSessionKey = "extract.screen_session_v1";
constexpr const char* kSettingsLastBrowseDirKey = "extract.last_browse_dir";

inline QJsonObject parse_qjson_object(const QString& raw) {
  const auto doc = QJsonDocument::fromJson(raw.toUtf8());
  return doc.isObject() ? doc.object() : QJsonObject{};
}

inline QString extract_job_id(const QJsonObject& obj) {
  QString id = obj.value("id").toString();
  if (id.isEmpty() && obj.value("job").isObject()) {
    id = obj.value("job").toObject().value("id").toString();
  }
  return id;
}


}  // namespace detail_extract_screen

}  // namespace rp::dashboard
