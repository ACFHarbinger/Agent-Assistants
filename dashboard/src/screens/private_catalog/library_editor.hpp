#pragma once

#include <QJsonArray>
#include <QJsonObject>
#include <QWidget>

#include <functional>

class QEvent;
class QComboBox;
class QDoubleSpinBox;
class QSpinBox;
class QStringListModel;
class QGroupBox;
class QHBoxLayout;
class QLabel;
class QMenu;
class QLineEdit;
class QListWidget;
class QPlainTextEdit;
class QPushButton;
class QScrollArea;
class QTreeWidget;

namespace rp::dashboard::private_catalog {

class LibraryRelations;

class LibraryEditor : public QWidget {
 public:
  LibraryEditor(QString kind, QWidget* parent);
  QSize minimumSizeHint() const override;
  void setEntry(QJsonObject entry, QJsonArray listings, QJsonArray references);
  void refreshChoices(QJsonArray listings, QJsonArray references);
  QStringList defaultCategories() const;
  void setTagLibrary(const QJsonObject& categories);
  void applyMal(const QJsonObject& details, const QImage& image);
  void beginNew();
  void confirmDelete(const QString& id);
  bool dirty() const;
  // Preview and register video files for the open series; also reached by drag-and-drop.
  void addEpisodeFiles(const QStringList& files);
  // Shows Select Images. The handler copies the files into the catalog and links them to the entry.
  void setImageImport(std::function<void(QString, QStringList)> handler);
  void addImageFiles(const QStringList& files);
  std::function<void(QJsonObject)> save;
  std::function<void(QString)> remove;
  std::function<void(QString, QJsonArray)> addEpisodes;
  std::function<void(QMenu*, QString, QString)> imageActions;
  std::function<void(QLabel*, QString)> thumbnail;
  // Full-window preview of these images, starting at an index, and of an unsaved cover.
  std::function<void(QStringList, int)> openImages;
  std::function<void(QByteArray)> openImageData;
  void unlinkDraftImage(const QString& ref);
  QStringList linkedImages() const;
  // A window with every linked image.
  std::function<void(QStringList)> openAllImages;

 private:
  enum class Picker { Cover, Links, Entities, Images };
  void choose(Picker picker);
  void update_images();
  void setCoverImage(const QImage& image);
  QJsonArray videos() const;
  void update_links();
  void update_tags();
  void add_tag();
  QJsonObject values() const;
  bool eventFilter(QObject* watched, QEvent* event) override;
  void chooseEpisodeFiles();
  void chooseImageFiles();
  bool readyForImages();
  void update_image_import();

  const QString kind_;
  QString id_, cover_, saved_status_;
  QLineEdit* status_reason_ = nullptr;
  QPlainTextEdit* status_history_ = nullptr;
  QByteArray cover_data_;
  QPushButton* frame_button_;
  QJsonObject original_, tags_, tag_library_;
  QStringListModel* suggestions_;
  QJsonArray entity_links_;
  QPlainTextEdit* linked_entities_ = nullptr;
  LibraryRelations* relations_ = nullptr;
  QSpinBox *year_ = nullptr, *total_ = nullptr;
  QDoubleSpinBox* score_ = nullptr;
  QLineEdit* url_ = nullptr;
  QPlainTextEdit* summary_ = nullptr;
  QJsonArray listings_, references_, links_, images_;
  QScrollArea* scroll_;
  QHBoxLayout *portrait_, *strip_;
  QLineEdit *name_, *tag_, *entities_ = nullptr;
  QComboBox *type_, *status_, *category_;
  QPlainTextEdit *notes_, *associated_;
  QTreeWidget* groups_;
  QLabel* heading_;
  QLineEdit* local_file_ = nullptr;
  QListWidget* episodes_ = nullptr;
  QPushButton* add_episodes_button_ = nullptr;
  QPushButton* image_files_button_ = nullptr;
  std::function<void(QString, QStringList)> add_images_;
  QJsonArray known_episodes_;
  QGroupBox* episode_box_ = nullptr;
  QPushButton *save_button_, *delete_button_;
};

}  // namespace rp::dashboard::private_catalog
