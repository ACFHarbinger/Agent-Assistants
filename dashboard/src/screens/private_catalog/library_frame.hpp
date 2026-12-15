#pragma once

#include <QImage>
#include <QJsonArray>

#include <functional>

class QWidget;

namespace rp::dashboard::private_catalog {

void openLibraryFrame(QWidget* parent, const QJsonArray& episodes, std::function<void(QImage)> accept);

}  // namespace rp::dashboard::private_catalog
