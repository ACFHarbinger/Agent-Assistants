#include "library_mal.hpp"
#include "private_catalog_controls.hpp"

#include <QCheckBox>
#include <QDialog>
#include <QJsonDocument>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QPlainTextEdit>
#include <QRegularExpression>
#include <QTimer>
#include <QVBoxLayout>

namespace rp::dashboard::private_catalog {
namespace {

const QString api = QStringLiteral("https://api.jikan.moe/v4/");

QString media(bool manga) {
  return manga ? "manga" : "anime";
}

QString personName(const QJsonValue& person) {
  const auto name = person.toObject().value("name").toString().trimmed();
  const auto comma = name.indexOf(", ");
  return comma < 0 ? name : name.mid(comma + 2) + " " + name.left(comma);
}

QStringList names(const QJsonArray& rows, bool people = false) {
  QStringList result;
  for (const auto& row : rows) {
    auto name = people ? personName(row) : row.toObject().value("name").toString().trimmed();
    if (!name.isEmpty()) result.append(name);
  }
  return result;
}

QUrl coverUrl(const QJsonObject& item) {
  const auto jpg = item.value("images").toObject().value("jpg").toObject();
  const QUrl url(jpg.value("large_image_url").toString(jpg.value("image_url").toString()));
  if (url.scheme() != "https" || url.host() != "cdn.myanimelist.net" ||
      !url.userInfo().isEmpty() || url.port(443) != 443 || !url.path().startsWith("/images/"))
    return {};
  return url;
}

}  // namespace

QJsonObject malDetails(const QJsonObject& item, bool manga) {
  int year = item.value("year").toInt();
  const auto dates = item.value(manga ? "published" : "aired").toObject();
  if (!year) year = dates.value("prop").toObject().value("from").toObject().value("year").toInt();
  if (!year) year = dates.value("from").toString().left(4).toInt();
  const auto status = item.value("status").toString();
  QString mapped;
  if (status == "Finished Airing" || status == "Finished") mapped = "Completed";
  if (status == "Currently Airing" || status == "Publishing") mapped = "Watching / Reading";
  if (status == "Not yet aired" || status == "Not yet published") mapped = "Plan to Watch";

  auto genres = names(item.value("genres").toArray());
  genres.append(names(item.value("explicit_genres").toArray()));
  genres.removeDuplicates();
  auto entities = names(item.value("studios").toArray());
  entities.append(names(item.value("producers").toArray()));
  entities.append(names(item.value("authors").toArray(), true));
  entities.removeDuplicates();
  const auto id = item.value("mal_id").toInt();
  const auto path = QString("/%1/%2").arg(media(manga)).arg(id);
  const QUrl link(item.value("url").toString());
  const bool validLink = link.scheme() == "https" && link.authority() == "myanimelist.net" &&
                         (link.path() == path || link.path().startsWith(path + "/"));
  return {{"name", item.value("title").toString().trimmed()},
          {"year", year}, {"total", item.value(manga ? "chapters" : "episodes").toInt()},
          {"score", item.value("score").toDouble()}, {"status", mapped},
          {"url", validLink ? link.toString() : id > 0 ? "https://myanimelist.net" + path : QString()},
          {"summary", item.value("synopsis").toString().trimmed()},
          {"tags", QJsonObject{{"Genre", QJsonArray::fromStringList(genres)}}},
          {"entity_names", QJsonArray::fromStringList(entities)}};
}

namespace {

class MalPicker final : public QDialog {
 public:
  MalPicker(QWidget* parent, const QString& title, const QString& type,
            std::function<void(QJsonObject, QImage)> apply)
      : QDialog(parent), apply_(std::move(apply)) {
    setObjectName("libraryMalDialog");
    setAttribute(Qt::WA_DeleteOnClose);
    setWindowTitle(tr("Auto-Fill from MyAnimeList"));
    resize(720, 550);
    auto* layout = new QVBoxLayout(this);
    auto* query = new QHBoxLayout;
    kind_->setObjectName("malMedia");
    kind_->addItems({tr("Anime"), tr("Manga"), tr("Doujinshi")});
    const auto key = type.toLower();
    kind_->setCurrentIndex(key == "doujinshi" ? 2 : key == "manga" ? 1 : 0);
    text_->setMaxLength(512);
    text_->setPlaceholderText(tr("Title, MyAnimeList link or numeric ID"));
    text_->setToolTip(tr("Put a numeric title in double quotes to search by title."));
    text_->setText(title);
    text_->selectAll();
    search_->setDefault(true);
    query->addWidget(kind_);
    query->addWidget(text_, 1);
    query->addWidget(search_);
    layout->addLayout(query);
    auto* hint = plain_label(this);
    hint->setText(tr("Search sends your query to Jikan. Choose a match to update the draft before saving."));
    layout->addWidget(hint);
    results_->setAlternatingRowColors(false);
    results_->setSelectionMode(QAbstractItemView::SingleSelection);
    layout->addWidget(results_, 2);
    preview_->setObjectName("malPreview");
    preview_->setReadOnly(true);
    layout->addWidget(preview_, 1);
    auto* options = new QHBoxLayout;
    cover_->setObjectName("malCover");
    entities_->setObjectName("malEntities");
    entities_->setChecked(true);
    status_->setObjectName("malStatus");
    options->addWidget(cover_);
    options->addWidget(entities_);
    options->addWidget(status_);
    layout->addLayout(options);
    auto* actions = new QHBoxLayout;
    message_->setObjectName("malMessage");
    actions->addWidget(message_, 1);
    auto* cancel = button(tr("Cancel"), "malCancel", this);
    actions->addWidget(cancel);
    actions->addWidget(use_);
    layout->addLayout(actions);
    connect(this, &QDialog::accepted, this, [this] { apply_(details_, image_); });
    connect(cancel, &QPushButton::clicked, this, &QDialog::reject);
    connect(search_, &QPushButton::clicked, this, &MalPicker::search);
    connect(use_, &QPushButton::clicked, this, &MalPicker::choose);
    connect(text_, &QLineEdit::textChanged, this, &MalPicker::clear);
    connect(kind_, &QComboBox::currentIndexChanged, this, &MalPicker::clear);
    connect(results_, &QTableWidget::itemSelectionChanged, this, &MalPicker::preview);
    clear();
    text_->setFocus();
  }

 private:
  void clear() {
    items_ = {};
    results_->setRowCount(0);
    preview_->clear();
    use_->setEnabled(false);
    message_->clear();
  }

  void busy(bool pending) {
    for (QWidget* control : QList<QWidget*>{kind_, text_, search_, results_, entities_, cover_, status_})
      control->setEnabled(!pending);
    use_->setEnabled(!pending && !results_->selectedItems().isEmpty());
  }

  // This manager belongs to one picker. Never use dashboard authentication,
  // follow redirects or persist a response. Bound bytes while streaming.
  void get(const QUrl& url, std::function<void(QByteArray, int)> done) {
    constexpr int limit = 3 * 1024 * 1024;
    QNetworkRequest request(url);
    request.setTransferTimeout(12000);
    request.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::ManualRedirectPolicy);
    request.setRawHeader("Accept-Encoding", "identity");
    auto* reply = network_.get(request);
    reply->setReadBufferSize(limit + 1);
    connect(reply, &QNetworkReply::readyRead, reply, [reply] {
      if (reply->bytesAvailable() > limit) reply->abort();
    });
    connect(reply, &QNetworkReply::finished, this, [this, reply, done = std::move(done)] {
      reply->deleteLater();
      if (!isVisible()) return;
      const int code = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
      const bool ok = code == 200 && !reply->error() && reply->bytesAvailable() <= limit;
      done(ok ? reply->readAll() : QByteArray{}, code);
    });
  }

  void search() {
    clear();
    auto query = text_->text().trimmed();
    if (query.isEmpty()) {
      message_->setText(tr("Enter a title, link or ID."));
      return;
    }
    static const QRegularExpression link(
        R"(^(?:https?://)?(?:www\.)?myanimelist\.net/(anime|manga)/(\d+)(?:[/?#].*)?$)",
        QRegularExpression::CaseInsensitiveOption);
    static const QRegularExpression numeric(R"(^\d+$)");
    const auto match = link.match(query);
    manga_ = kind_->currentIndex() != 0;
    QString endpoint;
    if (match.hasMatch() || numeric.match(query).hasMatch()) {
      if (match.hasMatch()) manga_ = match.captured(1).toLower() == "manga";
      const auto id = (match.hasMatch() ? match.captured(2) : query).toInt();
      if (id <= 0) {
        message_->setText(tr("Enter a valid MyAnimeList ID."));
        return;
      }
      endpoint = media(manga_) + "/" + QString::number(id);
    } else if (query.contains("://")) {
      message_->setText(tr("Use a MyAnimeList anime or manga link."));
      return;
    } else {
      // Quoted numeric titles are titles rather than direct ID lookups.
      if (query.size() > 2 && query.startsWith('"') && query.endsWith('"'))
        query = query.mid(1, query.size() - 2);
      endpoint = media(manga_) + "?limit=12&q=" + QUrl::toPercentEncoding(query);
      if (kind_->currentIndex() == 2) endpoint += "&type=doujin";
    }
    busy(true);
    message_->setText(tr("Searching MyAnimeList…"));
    get(QUrl(api + endpoint), [this](const QByteArray& bytes, int code) {
      busy(false);
      if (bytes.isEmpty()) {
        message_->setText(code == 429 ? tr("Too many searches. Wait a minute and try again.")
                                      : tr("Jikan search failed. Check your connection and retry."));
        return;
      }
      const auto data = QJsonDocument::fromJson(bytes).object().value("data");
      const auto rows = data.isObject() ? QJsonArray{data} : data.toArray();
      for (const auto& row : rows) {
        const auto item = row.toObject();
        const auto details = malDetails(item, manga_);
        if (item.value("mal_id").toInt() <= 0 || details.value("name").toString().isEmpty()) continue;
        items_.append(item);
        const auto year = details.value("year").toInt();
        add_row(results_, {item.value("type").toString(media(manga_)), year ? QString::number(year) : "—",
                           details.value("name").toString()});
        if (items_.size() == 12) break;
      }
      if (!items_.isEmpty()) {
        results_->selectRow(0);
      } else {
        message_->setText(data.isArray() && rows.isEmpty() ? tr("No matches. Try another title.")
                                                           : tr("Invalid response from Jikan."));
      }
    });
  }

  void preview() {
    const auto row = results_->currentRow();
    const bool valid = row >= 0 && row < items_.size() && !results_->selectedItems().isEmpty();
    use_->setEnabled(valid);
    preview_->clear();
    if (!valid) return;
    const auto details = malDetails(items_.at(row).toObject(), manga_);
    const auto genres = tag_names(details.value("tags").toObject().value("Genre").toArray());
    preview_->setPlainText(genres.join(", ") + "\n" + details.value("summary").toString());
    message_->setText(tr("%1 %2 · Score %3 · %4").arg(details.value("total").toInt())
                      .arg(manga_ ? tr("chapters") : tr("episodes"))
                      .arg(details.value("score").toDouble()).arg(details.value("status").toString()));
  }

  void choose() {
    const auto item = items_.at(results_->currentRow()).toObject();
    details_ = malDetails(item, manga_);
    if (!status_->isChecked()) details_.remove("status");
    extra_.clear();
    failures_.clear();
    if (entities_->isChecked()) {
      const auto base = api + media(manga_) + "/" + QString::number(item.value("mal_id").toInt());
      extra_.append(QUrl(base + "/characters"));
      if (!manga_) extra_.append(QUrl(base + "/staff"));
    } else {
      details_.remove("entity_names");
    }
    if (cover_->isChecked()) {
      const auto url = coverUrl(item);
      if (!url.isEmpty()) extra_.append(url);
      else failures_.append(tr("cover"));
    }
    busy(true);
    fetchNext();
  }

  void fetchNext() {
    if (extra_.isEmpty()) {
      if (failures_.isEmpty()) {
        accept();
      } else {
        message_->setText(tr("Unavailable: %1. Use the remaining details?").arg(failures_.join(", ")));
        use_->setText(tr("Use available details"));
        use_->setEnabled(true);
        disconnect(use_, &QPushButton::clicked, this, &MalPicker::choose);
        connect(use_, &QPushButton::clicked, this, &QDialog::accept);
      }
      return;
    }
    const auto url = extra_.takeFirst();
    message_->setText(tr("Fetching additional details…"));
    QTimer::singleShot(400, this, [this, url] {
      get(url, [this, url](const QByteArray& bytes, int) {
        if (url.host() == "cdn.myanimelist.net") {
          image_ = preview_image(bytes, QSize(1200, 1600));
          if (image_.isNull()) failures_.append(tr("cover"));
        } else {
          const auto rows = QJsonDocument::fromJson(bytes).object().value("data");
          if (!rows.isArray()) failures_.append(url.fileName());
          auto people = tag_names(details_.value("entity_names").toArray());
          for (const auto& row : rows.toArray()) {
            const auto obj = row.toObject();
            people.append(personName(obj.value("character")));
            people.append(personName(obj.value("person")));
            for (const auto& actor : obj.value("voice_actors").toArray()) {
              if (actor.toObject().value("language").toString() == "Japanese")
                people.append(personName(actor.toObject().value("person")));
            }
          }
          people.removeAll(QString());
          people.removeDuplicates();
          details_.insert("entity_names", QJsonArray::fromStringList(people));
        }
        fetchNext();
      });
    });
  }

  std::function<void(QJsonObject, QImage)> apply_;
  QComboBox* kind_ = new QComboBox(this);
  QLineEdit* text_ = edit("malQuery", this);
  QPushButton* search_ = button(tr("Search"), "malSearch", this);
  QTableWidget* results_ = table({tr("Type"), tr("Year"), tr("Title")}, "malMatches", this);
  QPlainTextEdit* preview_ = new QPlainTextEdit(this);
  QCheckBox* cover_ = new QCheckBox(tr("Use MAL cover"), this);
  QCheckBox* entities_ = new QCheckBox(tr("Match existing entities"), this);
  QCheckBox* status_ = new QCheckBox(tr("Update status"), this);
  QLabel* message_ = plain_label(this);
  QPushButton* use_ = button(tr("Use match"), "malApply", this);
  bool manga_ = false;
  QJsonArray items_;
  QJsonObject details_;
  QImage image_;
  QList<QUrl> extra_;
  QStringList failures_;
  QNetworkAccessManager network_;
};

}  // namespace

void openLibraryMal(QWidget* parent, const QString& title, const QString& type,
                    std::function<void(QJsonObject, QImage)> apply) {
  (new MalPicker(parent, title, type, std::move(apply)))->open();
}

}  // namespace rp::dashboard::private_catalog
