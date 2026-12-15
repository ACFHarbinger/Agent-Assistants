#pragma once

#include <QImage>
#include <QJsonObject>

#include <functional>

class QWidget;

namespace rp::dashboard::private_catalog {

QJsonObject malDetails(const QJsonObject& item, bool manga);
void openLibraryMal(QWidget* parent, const QString& title, const QString& type,
                    std::function<void(QJsonObject, QImage)> apply);

}  // namespace rp::dashboard::private_catalog
