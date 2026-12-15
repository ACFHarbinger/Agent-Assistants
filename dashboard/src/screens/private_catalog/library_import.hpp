#pragma once

#include <QJsonArray>

#include <functional>

class QWidget;

namespace rp::dashboard::private_catalog {

void openLibraryImport(QWidget* parent, const QJsonArray& listings,
                       std::function<void(QJsonArray)> submit);

}  // namespace rp::dashboard::private_catalog
