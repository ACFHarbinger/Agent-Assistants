#pragma once

#include <QJsonArray>
#include <QString>
#include <QStringList>

#include <functional>
#include <optional>

class QWidget;

namespace rp::dashboard::private_catalog {

// Video container extensions (lower case, no dot) that Import Dir and Add Files accept.
const QStringList& videoExtensions();

struct EpisodeName {
  QString title;
  int number = 0;
};

// The one filename rule for episodes: "<title> - <number>[v2][ tags].<video extension>".
std::optional<EpisodeName> parseEpisodeFilename(const QString& fileName);

void openLibraryImport(QWidget* parent, const QJsonArray& listings,
                       std::function<void(QJsonArray)> submit);

// Preview video files being added to one existing series and submit the rows to register.
// "existing" is the series' current episode list ({number, path}); each submitted row is
// {number, path}, the same shape Import Dir sends in a series' "episodes".
void openLibraryAddEpisodes(QWidget* parent, const QString& seriesName, const QJsonArray& existing,
                            const QStringList& files, std::function<void(QJsonArray)> submit);

}  // namespace rp::dashboard::private_catalog
