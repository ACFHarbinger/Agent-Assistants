#include "library_editor.hpp"
#include "library_associations.hpp"
#include "library_frame.hpp"
#include "library_import.hpp"
#include "library_mal.hpp"
#include "library_relations.hpp"

#include <limits>
#include <QCompleter>
#include <QStringListModel>
#include <QSpinBox>

#include <QFileDialog>
#include <QPainter>

#include <QDialog>
#include <QDragEnterEvent>
#include <QDropEvent>
#include <QMimeData>
#include <QMenu>
#include <QUrl>
#include <QFileInfo>
#include <QTextDocument>
#include <QDialogButtonBox>
#include <QFormLayout>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QListWidget>
#include <QMessageBox>
#include <QMouseEvent>
#include <QPlainTextEdit>
#include <QScrollArea>
#include <QScrollBar>
#include <QSet>
#include <QTimer>
#include <QTreeWidget>

#include "private_catalog_controls.hpp"
#include "ui/theme/theme_metrics.hpp"

namespace rp::dashboard::private_catalog {
namespace {

QSet<QString> ids_of(const QJsonArray& rows, const QString& key) {
  QSet<QString> result;
  for (const auto& value : rows) result.insert(value.toObject().value(key).toString());
  return result;
}

QSet<QString> id_set(const QJsonArray& values) {
  const auto ids = tag_names(values);
  return {ids.cbegin(), ids.cend()};
}

QJsonArray sorted_ids(const QSet<QString>& ids) {
  QStringList names = ids.values();
  names.sort();
  return QJsonArray::fromStringList(names);
}

void clear_images(QHBoxLayout* layout) {
  while (auto* item = layout->takeAt(0)) {
    delete item->widget();
    delete item;
  }
}

QVBoxLayout* section(QVBoxLayout* layout, const QString& title) {
  auto* box = new QGroupBox(title);
  layout->addWidget(box);
  auto* content = new QVBoxLayout(box);
  ui::theme_gaps(box, content, nullptr, {"space_lg", "20", "space_lg", "space_lg"});
  return content;
}

void fit_tag_rows(QTreeWidget* tree) {
  for (QTreeWidgetItemIterator it(tree); *it; ++it)
    if (const auto* row = tree->itemWidget(*it, 0)) (*it)->setSizeHint(0, row->sizeHint());
}

}  // namespace

// The form scrolls, so by itself it asks for next to no width, and large text in the grid beside
// it would squeeze it to a sliver. It keeps room for its Save and Delete buttons.
QSize LibraryEditor::minimumSizeHint() const {
  const auto margins = scroll_->widget()->layout()->contentsMargins();
  const int row = 2 * qMax(save_button_->sizeHint().width(), delete_button_->sizeHint().width()) +
                  scroll_->widget()->layout()->spacing() + margins.left() + margins.right();
  const int frame = 2 * scroll_->frameWidth() + scroll_->verticalScrollBar()->sizeHint().width();
  return QWidget::minimumSizeHint().expandedTo({row + frame, 0});
}

LibraryEditor::LibraryEditor(QString kind, QWidget* parent) : QWidget(parent), kind_(kind) {
  const bool source = kind_ == "source";
  setObjectName("libraryEditor");
  auto* frame = new QVBoxLayout(this);
  frame->setContentsMargins(0, 0, 0, 0);
  heading_ = new QLabel(source ? tr("New source") : tr("New character"));
  heading_->setObjectName("libraryNewEntry");
  frame->addWidget(heading_);
  scroll_ = new QScrollArea;
  scroll_->setWidgetResizable(true);
  frame->addWidget(scroll_);
  auto* page = new QWidget;
  page->setObjectName("libraryForm");
  scroll_->setWidget(page);

  auto* main = new QVBoxLayout(page);
  ui::theme_gaps(page, main, "9");
  auto* top = new QHBoxLayout;
  portrait_ = new QHBoxLayout;
  top->addLayout(portrait_);
  auto* actions = new QVBoxLayout;
  auto* browse = button(tr("Browse References"), "libraryCover", page);
  auto* file = button(tr("Browse Files…"), "libraryCoverFile", page);
  frame_button_ = button(tr("Extract Frame…"), "libraryFrame", page);
  auto* clear = button(tr("Clear Image"), "libraryClearCover", page);
  actions->addWidget(browse);
  actions->addWidget(file);
  actions->addWidget(frame_button_);
  actions->addWidget(clear);
  actions->addStretch();
  top->addLayout(actions);
  top->addStretch();
  main->addLayout(top);
  connect(browse, &QPushButton::clicked, this, [this] { choose(Picker::Cover); });
  connect(file, &QPushButton::clicked, this, [this] {
    auto* picker = new QFileDialog(this, tr("Choose a cover image"));
    picker->setObjectName("libraryFilePicker");
    picker->setAttribute(Qt::WA_DeleteOnClose);
    picker->setFileMode(QFileDialog::ExistingFile);
    picker->setNameFilter(tr("Images (*.png *.jpg *.jpeg *.webp *.bmp *.gif)"));
    connect(picker, &QFileDialog::fileSelected, this, [this, id = id_](const QString& path) {
      if (id != id_) return;
      QImageReader reader(path);
      reader.setAutoTransform(true);
      const auto size = reader.size();
      if (!QFileInfo(path).isFile() || size.isEmpty() || size.width() > 16384 ||
          size.height() > 16384 || qint64(size.width()) * size.height() > 64 * 1024 * 1024) {
        setCoverImage({});
        return;
      }
      if (size.width() > 512 || size.height() > 512)
        reader.setScaledSize(size.scaled(512, 512, Qt::KeepAspectRatio).expandedTo({1, 1}));
      setCoverImage(reader.read());
    });
    picker->open();
  });
  connect(frame_button_, &QPushButton::clicked, this, [this] {
    openLibraryFrame(this, videos(), [this, id = id_](const QImage& image) {
      if (id == id_) setCoverImage(image);
    });
  });
  connect(clear, &QPushButton::clicked, this, [this] {
    cover_data_.clear();
    cover_.clear();
    update_images();
  });

  auto* form = new QFormLayout;
  form->setRowWrapPolicy(QFormLayout::WrapLongRows);
  form->setFieldGrowthPolicy(QFormLayout::AllNonFixedFieldsGrow);
  form->setLabelAlignment(Qt::AlignLeft | Qt::AlignVCenter);
  main->addLayout(form);
  name_ = edit("libraryName", page);
  type_ = new QComboBox;
  type_->setObjectName("libraryType");
  const auto types = source ? sourceTypes()
                            : QStringList{"Character", "Person", "Organization", "Other"};
  for (const auto& type : types) type_->addItem(type, type.toLower());
  status_ = new QComboBox;
  status_->setObjectName("libraryStatus");
  if (source) {
    status_->setEditable(true);
    status_->setInsertPolicy(QComboBox::NoInsert);
    status_->addItems({"Plan to Watch", "Watching / Reading", "Completed", "On Hold", "Dropped"});
  } else {
    // A fixed list: the catalog refuses any other value. Our own characters live in Game characters.
    status_->setToolTip(tr("Concept: under consideration\nReference: chosen inspiration\n"
                           "Archived: work done, no fitting game character yet\n"
                           "Dropped: not used (hidden unless the Status filter shows Dropped)"));
    for (const auto& status : characterStatuses()) status_->addItem(status, status);
  }
  form->addRow(source ? tr("Title *") : tr("Name *"), name_);
  form->addRow(tr("Type"), type_);
  if (!source) {
    relations_ = new LibraryRelations(page, this);
    relations_->addRoleRow(form);
  }
  form->addRow(tr("Status"), status_);
  if (!source) {
    status_reason_ = edit("libraryStatusReason", page);
    status_reason_->setPlaceholderText(tr("Why this status? Required for every change"));
    form->addRow(tr("Decision reason"), status_reason_);
    status_history_ = new QPlainTextEdit(page);
    status_history_->setObjectName("libraryStatusHistory");
    status_history_->setReadOnly(true);
    status_history_->setMaximumHeight(100);
    status_history_->setPlaceholderText(tr("No recorded decisions"));
    form->addRow(tr("Status history"), status_history_);
    connect(status_, &QComboBox::currentIndexChanged, this, [this] {
      status_reason_->setEnabled(id_.isEmpty() ? false : status_->currentData().toString() != saved_status_);
    });
  }
  auto* picker = new QHBoxLayout;
  associated_ = new QPlainTextEdit;
  associated_->setObjectName("libraryAssociated");
  associated_->setReadOnly(true);
  associated_->setFixedHeight(56);
  associated_->setPlaceholderText(tr("None selected"));
  picker->addWidget(associated_, 1);
  auto* links = button(source ? tr("Select Characters") : tr("Select Sources"), "libraryLinks", page);
  picker->addWidget(links);
  connect(links, &QPushButton::clicked, this, [this] { choose(Picker::Links); });
  form->addRow(source ? tr("Characters") : tr("Sources"), picker);
  if (!source) {
    auto* entityRow = new QHBoxLayout;
    linked_entities_ = new QPlainTextEdit;
    linked_entities_->setObjectName("libraryLinkedEntities");
    linked_entities_->setReadOnly(true);
    linked_entities_->setFixedHeight(56);
    linked_entities_->setPlaceholderText(tr("None selected"));
    entityRow->addWidget(linked_entities_, 1);
    auto* select = button(tr("Select Entities"), "libraryEntityLinks", page);
    entityRow->addWidget(select);
    connect(select, &QPushButton::clicked, this, [this] { choose(Picker::Entities); });
    form->addRow(tr("Entities"), entityRow);
    relations_->addLinkRows(form);
    entities_ = edit("libraryEntities", page);
    entities_->setPlaceholderText(tr("Separate entities with commas"));
    form->addRow(tr("Additional names"), entities_);
  } else {
    auto* mal = button(tr("Auto-Fill from MAL…"), "libraryMal", page);
    mal->setToolTip(tr("Search MyAnimeList via Jikan and preview details before filling this card."));
    form->addRow(mal);
    connect(mal, &QPushButton::clicked, this, [this] {
      openLibraryMal(this, name_->text(), type_->currentData().toString(),
          [this, id = id_](const QJsonObject& details, const QImage& image) {
            if (id == id_) applyMal(details, image);
          });
    });
    year_ = new QSpinBox;
    year_->setObjectName("libraryYear");
    year_->setRange(0, 9999);
    total_ = new QSpinBox;
    total_->setObjectName("libraryTotal");
    total_->setRange(0, std::numeric_limits<int>::max());
    score_ = new QDoubleSpinBox;
    score_->setObjectName("libraryScore");
    score_->setRange(0, 10);
    for (QAbstractSpinBox* field : QList<QAbstractSpinBox*>{year_, total_, score_})
      field->setSpecialValueText(tr("Unknown"));
    url_ = edit("libraryMalUrl", page);
    summary_ = new QPlainTextEdit;
    summary_->setObjectName("librarySummary");
    summary_->setFixedHeight(90);
    form->addRow(tr("Year"), year_);
    form->addRow(tr("Episodes / chapters"), total_);
    form->addRow(tr("MAL score"), score_);
    form->addRow(tr("MAL link"), url_);
    form->addRow(tr("Synopsis"), summary_);
  }
  notes_ = new QPlainTextEdit;
  notes_->setObjectName("libraryNotes");
  notes_->setFixedHeight(80);
  notes_->setPlaceholderText(tr("Personal review or notes…"));
  form->addRow(source ? tr("Review / Notes") : tr("Biography / Notes"), notes_);

  if (source) {
    episode_box_ = new QGroupBox;
    main->addWidget(episode_box_);
    auto* layout = new QVBoxLayout(episode_box_);
    local_file_ = edit("libraryLocalFile", episode_box_);
    local_file_->setReadOnly(true);
    local_file_->setAccessibleName(tr("Local file"));
    auto* files = new QFormLayout;
    files->addRow(tr("Local file"), local_file_);
    layout->addLayout(files);
    auto* add_row_layout = new QHBoxLayout;
    auto* drop_hint = plain_label(episode_box_);
    drop_hint->setText(tr("Drop video files here or choose them to add episodes to this series."));
    add_row_layout->addWidget(drop_hint, 1);
    add_episodes_button_ = button(tr("Add episode files…"), "libraryAddEpisodes", episode_box_);
    add_episodes_button_->setToolTip(tr("Pick one or more video files to register as episodes of this series"));
    add_row_layout->addWidget(add_episodes_button_);
    layout->addLayout(add_row_layout);
    connect(add_episodes_button_, &QPushButton::clicked, this, [this] { chooseEpisodeFiles(); });
    episodes_ = new QListWidget;
    episodes_->setObjectName("libraryEpisodes");
    episodes_->setMinimumHeight(100);
    layout->addWidget(episodes_);
    // Dropped files may land on any child, so watch the whole box and let its list pass them up.
    episode_box_->setAcceptDrops(true);
    episode_box_->installEventFilter(this);
  }
  auto* tags = section(main, tr("All Tags (by Category)"));
  auto* fields = new QHBoxLayout;
  category_ = new QComboBox;
  category_->setObjectName("libraryCategory");
  category_->setEditable(true);
  category_->setInsertPolicy(QComboBox::NoInsert);
  category_->addItems(defaultCategories());
  category_->setAccessibleName(tr("Tag category"));
  fields->addWidget(category_);
  tag_ = edit("libraryTag", page);
  tag_->setPlaceholderText(tr("Add tag…"));
  suggestions_ = new QStringListModel(this);
  auto* completer = new QCompleter(suggestions_, tag_);
  completer->setCaseSensitivity(Qt::CaseInsensitive);
  completer->setFilterMode(Qt::MatchContains);
  tag_->setCompleter(completer);
  connect(category_, &QComboBox::currentTextChanged, this, [this](const QString& category) {
    suggestions_->setStringList(tag_names(tag_library_.value(category).toArray()));
  });
  fields->addWidget(tag_, 1);
  auto* add = button("+", "libraryAddTag", page);
  add->setAccessibleName(tr("Add tag"));
  fields->addWidget(add);
  tags->addLayout(fields);
  groups_ = new QTreeWidget;
  groups_->setObjectName("libraryTags");
  groups_->setHeaderHidden(true);
  groups_->setRootIsDecorated(false);
  groups_->setFixedHeight(100);
  tags->addWidget(groups_);
  // After the change of theme has reached the rows, which are restyled after the tree. A new size
  // hint alone does not move the widgets on the rows.
  ui::follow_theme(groups_, QStringLiteral("libraryTagRows"), [this] {
    QTimer::singleShot(0, groups_, [this] {
      fit_tag_rows(groups_);
      groups_->doItemsLayout();
    });
  });
  connect(add, &QPushButton::clicked, this, &LibraryEditor::add_tag);
  connect(tag_, &QLineEdit::returnPressed, this, &LibraryEditor::add_tag);

  auto* images = section(main, tr("Linked Images"));
  strip_ = new QHBoxLayout;
  images->addLayout(strip_);
  auto* image_actions = new QHBoxLayout;
  images->addLayout(image_actions);
  image_files_button_ = button(tr("Select Images"), "libraryImageFiles", page);
  image_files_button_->hide();
  image_actions->addWidget(image_files_button_);
  connect(image_files_button_, &QPushButton::clicked, this, [this] { chooseImageFiles(); });
  auto* select = button(tr("Select References"), "libraryImages", page);
  image_actions->addWidget(select);
  connect(select, &QPushButton::clicked, this, [this] { choose(Picker::Images); });
  auto* buttons = new QHBoxLayout;
  save_button_ = button(tr("Save"), "librarySave", page);
  delete_button_ = button(tr("Delete"), "libraryDelete", page);
  save_button_->setProperty("role", "primary");
  delete_button_->setProperty("role", "danger");
  buttons->addWidget(save_button_);
  buttons->addWidget(delete_button_);
  main->addLayout(buttons);
  main->addStretch();
  connect(name_, &QLineEdit::textChanged, this, [this](const QString& name) {
    save_button_->setEnabled(!name.trimmed().isEmpty());
  });
  connect(save_button_, &QPushButton::clicked, this, [this] {
    add_tag();
    if (!save || !tag_->text().trimmed().isEmpty()) return;
    auto row = values();
    if (relations_)
      relations_->addTo(row, id_set(entity_links_) != id_set(original_.value("entity_links").toArray()));
    if (status_reason_) {
      const auto next = row["status"].toString();
      const auto reason = status_reason_->text().trimmed();
      QJsonObject change{{"from", saved_status_}, {"reason", reason}};
      const auto actor = window()->property("catalogOperator").toString();
      if (!actor.isEmpty()) change.insert("actor", actor);
      // A new entry starts as Concept with no reason; every later change needs one.
      if (!id_.isEmpty() && next != saved_status_ && reason.isEmpty()) {
        status_reason_->setFocus();
        status_reason_->setPlaceholderText(tr("Enter why the status changes before saving"));
        return;
      }
      const bool decided = !id_.isEmpty() && next != saved_status_ &&
                           (next == "Reference" || next == "Archived" || next == "Dropped");
      if (decided) {
        const bool reference = next == "Reference";
        const auto question = reference
            ? tr("Have Overseer Cross and Rogue Play Cross agreed on the character kit and locked "
                 "%1 as its reference?").arg(name_->text())
            : next == "Archived"
                ? tr("Did Overseer Cross or Rogue Play Cross decide to archive %1? The work is done "
                     "and no game character fits it yet.").arg(name_->text())
                : tr("Did Overseer Cross or Rogue Play Cross decide to drop %1? Dropped entries are "
                     "hidden unless the Status filter shows Dropped.").arg(name_->text());
        auto* box = new QMessageBox(QMessageBox::Question, tr("Confirm %1").arg(next), question,
                                    QMessageBox::Yes | QMessageBox::Cancel, this);
        box->setTextFormat(Qt::PlainText);
        box->setObjectName(reference ? "libraryReferenceConfirm" : "libraryStatusConfirm");
        box->setDefaultButton(QMessageBox::Cancel);
        box->setAttribute(Qt::WA_DeleteOnClose);
        change.insert("confirmed", true);
        row.insert("status_change", change);
        connect(box, &QMessageBox::finished, this, [this, row](int answer) {
          if (answer == QMessageBox::Yes && save && row.value("id").toString() == id_) save(row);
        });
        box->open();
        return;
      }
      row.insert("status_change", change);
    }
    save(row);
  });
  connect(delete_button_, &QPushButton::clicked, this, [this] { confirmDelete(id_); });
  setEntry({}, {}, {});
}

void LibraryEditor::confirmDelete(const QString& id) {
  for (const auto& value : listings_) {
    const auto row = value.toObject();
    if (row["id"] != id || row["kind"] != kind_) continue;
    auto* box = new QMessageBox(QMessageBox::Question, tr("Delete entry"), {},
                                QMessageBox::Yes | QMessageBox::Cancel, this);
    box->setObjectName("libraryDeleteConfirm");
    box->setTextFormat(Qt::PlainText);
    box->setText(tr("Delete “%1” and its associations?").arg(row["name"].toString()));
    box->setInformativeText(tr("Reference records and original files will remain."));
    box->setAttribute(Qt::WA_DeleteOnClose);
    box->setDefaultButton(QMessageBox::Cancel);
    connect(box, &QMessageBox::finished, this, [this, id](int answer) {
      if (answer == QMessageBox::Yes && remove) remove(id);
    });
    box->open();
    return;
  }
}

void LibraryEditor::chooseEpisodeFiles() {
  auto* picker = new QFileDialog(this, tr("Choose episode files"));
  picker->setObjectName("libraryEpisodePicker");
  picker->setAttribute(Qt::WA_DeleteOnClose);
  picker->setFileMode(QFileDialog::ExistingFiles);
  QStringList patterns;
  for (const auto& extension : videoExtensions()) patterns << "*." + extension;
  picker->setNameFilters({tr("Video files (%1)").arg(patterns.join(' ')), tr("All files (*)")});
  connect(picker, &QFileDialog::filesSelected, this, [this, id = id_](const QStringList& files) {
    if (id == id_) addEpisodeFiles(files);
  });
  picker->open();
}

void LibraryEditor::addEpisodeFiles(const QStringList& files) {
  if (!episode_box_ || id_.isEmpty() || files.isEmpty() || !addEpisodes) return;
  if (dirty()) {
    auto* box = new QMessageBox(QMessageBox::Information, tr("Unsaved changes"),
        tr("Save or discard your source edits before adding episode files."), QMessageBox::Ok, this);
    box->setAttribute(Qt::WA_DeleteOnClose);
    box->open();
    return;
  }
  openLibraryAddEpisodes(this, name_->text(), known_episodes_, files,
                         [this, id = id_](QJsonArray rows) { if (addEpisodes) addEpisodes(id, rows); });
}

void LibraryEditor::setImageImport(std::function<void(QString, QStringList)> handler) {
  add_images_ = std::move(handler);
  image_files_button_->setVisible(bool(add_images_));
  update_image_import();
}

void LibraryEditor::update_image_import() {
  image_files_button_->setEnabled(!id_.isEmpty());
  image_files_button_->setToolTip(id_.isEmpty() ? tr("Create this entry first, then add images to it.")
      : tr("Choose PNG or JPEG files. They are copied into the catalog and linked to this entry."));
}

// Linking reloads the entry from the catalog, so unsaved edits have to be settled first.
bool LibraryEditor::readyForImages() {
  if (id_.isEmpty() || !add_images_) return false;
  if (!dirty()) return true;
  auto* box = new QMessageBox(QMessageBox::Information, tr("Unsaved changes"),
      tr("Save or discard your edits before selecting images."), QMessageBox::Ok, this);
  box->setObjectName("libraryImagesUnsaved");
  box->setAttribute(Qt::WA_DeleteOnClose);
  box->open();
  return false;
}

void LibraryEditor::chooseImageFiles() {
  if (!readyForImages()) return;
  auto* picker = new QFileDialog(this, tr("Select Images"));
  picker->setObjectName("libraryImagePicker");
  picker->setAttribute(Qt::WA_DeleteOnClose);
  picker->setFileMode(QFileDialog::ExistingFiles);
  // The catalog previews these two formats only.
  picker->setNameFilter(tr("Images (*.png *.jpg *.jpeg)"));
  connect(picker, &QFileDialog::filesSelected, this, [this, id = id_](const QStringList& files) {
    if (id == id_) addImageFiles(files);
  });
  picker->open();
}

void LibraryEditor::addImageFiles(const QStringList& files) {
  if (files.isEmpty() || !readyForImages()) return;
  // One catalog request holds at most 200 paths and 64 KiB of JSON.
  qsizetype bytes = 0;
  for (const auto& file : files) bytes += file.toUtf8().size() + 8;
  if (files.size() > 200 || bytes > 56 * 1024) {
    auto* box = new QMessageBox(QMessageBox::Information, tr("Select Images"),
        tr("That is too many files for one go. Select them in smaller batches."), QMessageBox::Ok, this);
    box->setAttribute(Qt::WA_DeleteOnClose);
    box->open();
    return;
  }
  add_images_(id_, files);
}

bool LibraryEditor::eventFilter(QObject* watched, QEvent* event) {
  if (event->type() == QEvent::MouseButtonDblClick && watched->property("libraryImage").toBool() &&
      static_cast<QMouseEvent*>(event)->button() == Qt::LeftButton) {
    const int index = watched->property("libraryIndex").toInt();
    if (index >= 0 && openImages) openImages(tag_names(images_), index);
    else if (index < 0 && !cover_data_.isEmpty() && openImageData) openImageData(cover_data_);
    else if (index < 0 && !cover_.isEmpty() && openImages) openImages({cover_}, 0);
    return true;
  }
  if (watched == episode_box_ && !id_.isEmpty()) {
    const auto type = event->type();
    if (type == QEvent::DragEnter || type == QEvent::DragMove || type == QEvent::Drop) {
      auto* drag = static_cast<QDropEvent*>(event);
      QStringList files;
      for (const auto& url : drag->mimeData()->urls())
        if (url.isLocalFile()) files << url.toLocalFile();
      if (files.isEmpty()) return false;
      drag->setDropAction(Qt::CopyAction);
      drag->accept();
      if (type == QEvent::Drop) addEpisodeFiles(files);
      return true;
    }
  }
  return QWidget::eventFilter(watched, event);
}

QJsonArray LibraryEditor::videos() const {
  QJsonArray result;
  for (const auto& value : listings_) {
    const auto row = value.toObject();
    if (row["kind"] != "source" || (row["id"] != id_ && !links_.contains(row["id"]))) continue;
    for (const auto& episode : row["episodes"].toArray()) {
      auto video = episode.toObject();
      video.insert("source", row["name"]);
      result.append(video);
    }
  }
  return result;
}

void LibraryEditor::setCoverImage(const QImage& image) {
  // Keep the draft in memory and leave space for other fields in the 64 KiB JSON request.
  for (const int edge : {512, 384, 256, 160}) {
    if (image.isNull()) break;
    auto size = image.size();
    if (size.width() > edge || size.height() > edge) size.scale(edge, edge, Qt::KeepAspectRatio);
    QImage cover(size.expandedTo({1, 1}), QImage::Format_RGB32);
    cover.fill(Qt::white);
    QPainter painter(&cover);
    painter.setRenderHint(QPainter::SmoothPixmapTransform);
    painter.drawImage(cover.rect(), image);
    painter.end();
    QBuffer bytes;
    bytes.open(QIODevice::WriteOnly);
    if (!cover.save(&bytes, "JPEG", 86) || bytes.size() > 36 * 1024) continue;
    cover_data_ = bytes.data();
    cover_.clear();
    update_images();
    return;
  }
  auto* box = new QMessageBox(QMessageBox::Warning, tr("Cover image"),
      tr("Could not read this image. Choose a smaller or supported image."), QMessageBox::Ok, this);
  box->setAttribute(Qt::WA_DeleteOnClose);
  box->open();
}

QStringList LibraryEditor::defaultCategories() const {
  return kind_ == "source" ? QStringList{"Genre", "Copyright", "Other"}
      : QStringList{"Personality", "Copyright", "Physical traits", "Outfit", "Role", "Other"};
}

void LibraryEditor::setTagLibrary(const QJsonObject& categories) {
  tag_library_ = categories;
  const auto current = category_->currentText();
  auto keys = defaultCategories();
  keys.append(categories.keys());
  keys.removeDuplicates();
  if (entities_) keys.removeAll("Character");
  category_->clear();
  category_->addItems(keys);
  category_->setCurrentText(current);
}

void LibraryEditor::applyMal(const QJsonObject& details, const QImage& image) {
  if (!year_) return;
  name_->setText(details["name"].toString());
  if (!details["status"].toString().isEmpty()) status_->setCurrentText(details["status"].toString());
  if (details["year"].toInt()) year_->setValue(details["year"].toInt());
  if (details["total"].toInt()) total_->setValue(details["total"].toInt());
  if (details["score"].toDouble()) score_->setValue(details["score"].toDouble());
  url_->setText(details["url"].toString());
  if (!details["summary"].toString().isEmpty()) summary_->setPlainText(details["summary"].toString());
  const auto genres = details["tags"].toObject()["Genre"].toArray();
  auto existing = tags_.value("Genre").toArray();
  for (const auto& genre : genres)
    if (!existing.contains(genre)) existing.append(genre);
  if (!existing.isEmpty()) tags_.insert("Genre", existing);
  update_tags();
  QSet<QString> names;
  for (const auto& name : details["entity_names"].toArray())
    names.insert(name.toString().simplified().toCaseFolded());
  auto linked = id_set(links_);
  for (const auto& item : listings_) {
    const auto row = item.toObject();
    if (row["kind"] == "character" && names.contains(row["name"].toString().simplified().toCaseFolded()))
      linked.insert(row["id"].toString());
  }
  links_ = sorted_ids(linked);
  update_links();
  if (!image.isNull()) setCoverImage(image);
}

void LibraryEditor::beginNew() {
  heading_->show();
  save_button_->setText(tr("Create entry"));
  name_->setFocus(Qt::OtherFocusReason);
  scroll_->ensureWidgetVisible(name_);
}

void LibraryEditor::setEntry(QJsonObject entry, QJsonArray listings, QJsonArray references) {
  heading_->hide();
  save_button_->setText(tr("Save"));
  if (episodes_) {
    const auto mal = entry.value("mal").toObject();
    year_->setValue(mal.value("year").toInt());
    total_->setValue(mal.value("total").toInt());
    score_->setValue(mal.value("score").toDouble());
    url_->setText(mal.value("url").toString());
    summary_->setPlainText(mal.value("summary").toString());
    episodes_->clear();
    const auto episodes = entry.value("episodes").toArray();
    local_file_->setText(episodes.isEmpty() ? QString{} : episodes.first().toObject()["path"].toString());
    local_file_->setCursorPosition(local_file_->text().size());
    known_episodes_ = episodes;
    // An existing series always shows the box so files can be added to an empty one.
    episode_box_->setVisible(!entry.value("id").toString().isEmpty());
    episode_box_->setTitle(tr("Episodes (%1)").arg(episodes.size()));
    for (const auto& value : episodes) {
      const auto episode = value.toObject();
      const auto path = episode.value("path").toString();
      auto* item = new QListWidgetItem(tr("#%1   %2").arg(episode.value("number").toInt())
                                         .arg(QFileInfo(path).fileName()), episodes_);
      item->setToolTip(Qt::convertFromPlainText(path));
      item->setData(Qt::UserRole, path);
    }
  }
  listings_ = listings;
  references_ = references;
  id_ = entry.value("id").toString();
  cover_data_.clear();
  cover_ = entry.value("cover").toString();
  images_ = entry.value("refs").toArray();
  entity_links_ = entry.value("entity_links").toArray();
  links_ = entry.value("links").toArray();
  tags_ = entry.value("tags").toObject();
  tag_->clear();
  name_->setText(entry.value("name").toString());
  const auto type = entry.value("type").toString(type_->itemData(0).toString());
  if (type_->findData(type) < 0) type_->addItem(type, type);
  type_->setCurrentIndex(type_->findData(type));
  saved_status_ = entry.value("status").toString();
  if (status_reason_) {
    // Characters: the fixed list, plus the stored value when it is a legacy one (such as Active
    // from before the migration) so an unrelated edit saves it unchanged.
    const QSignalBlocker block(status_);
    status_->clear();
    for (const auto& status : characterStatuses()) status_->addItem(status, status);
    if (id_.isEmpty()) {
      saved_status_.clear();
      status_->setCurrentIndex(0);
    } else if (status_->findData(saved_status_) < 0) {
      status_->addItem(saved_status_.isEmpty() ? tr("(no status, legacy)")
                                               : tr("%1 (legacy)").arg(saved_status_), saved_status_);
      status_->setCurrentIndex(status_->count() - 1);
    } else {
      status_->setCurrentIndex(status_->findData(saved_status_));
    }
  } else {
    status_->setCurrentText(entry.value("status").toString(status_->itemText(0)));
  }
  if (status_reason_) {
    status_reason_->clear();
    status_reason_->setEnabled(false);
    QStringList events;
    for (const auto& value : entry.value("status_history").toArray()) {
      const auto event = value.toObject();
      events.prepend(QString("%1 · %2 · %3 → %4  %5")
          .arg(event["changed_at"].toString(), event["actor"].toString(),
               event["previous"].toString().isEmpty() ? tr("New") : event["previous"].toString(),
               event["current"].toString(), event["reason"].toString()));
    }
    status_history_->setPlainText(events.join('\n'));
  }
  notes_->setPlainText(entry.value("notes").toString());
  if (relations_) relations_->load(entry, listings_);
  if (entities_) entities_->setText(tag_names(entry.value("entities").toArray()).join(", "));
  update_links();
  update_images();
  update_tags();
  delete_button_->setEnabled(!id_.isEmpty());
  update_image_import();
  save_button_->setEnabled(!name_->text().trimmed().isEmpty());
  scroll_->verticalScrollBar()->setValue(0);
  original_ = values();
}

void LibraryEditor::refreshChoices(QJsonArray listings, QJsonArray references) {
  listings_ = listings;
  references_ = references;
  QJsonObject entry;
  for (const auto& value : listings_) {
    if (value.toObject().value("id") == id_) {
      entry = value.toObject();
      break;
    }
  }
  // Replay only the user's additions and removals over the latest associations.
  auto refresh = [&](const QString& key, QJsonArray& draft, const QSet<QString>& available) {
    const auto base = id_set(original_.value(key).toArray());
    const auto current = id_set(draft);
    const auto latest = id_set(entry.value(key).toArray()) & available;
    draft = sorted_ids(((latest - (base - current)) | (current - base)) & available);
    original_.insert(key, sorted_ids(latest));
  };
  const auto refs = ids_of(references_, "ref_id");
  if (entities_) refresh("entity_links", entity_links_, ids_of(listings_, "id"));
  refresh("links", links_, ids_of(listings_, "id"));
  const bool lostCoverLink = original_["refs"].toArray().contains(cover_) &&
                             !entry["refs"].toArray().contains(cover_);
  refresh("refs", images_, refs);
  if (lostCoverLink && cover_ != entry["cover"].toString()) cover_.clear();
  const auto latest_cover = entry.value("cover").toString();
  if (cover_data_.isEmpty() && cover_ == original_.value("cover").toString()) cover_ = latest_cover;
  if (!refs.contains(cover_) && cover_ != latest_cover) cover_.clear();
  original_.insert("cover", latest_cover);
  if (relations_) relations_->refresh(entry, listings_);
  update_links();
  update_images();
}

QJsonObject LibraryEditor::values() const {
  QJsonObject row{{"id", id_}, {"kind", kind_}, {"name", name_->text().trimmed()},
          {"type", type_->currentData().toString()},
          {"status", status_reason_ ? status_->currentData().toString() : status_->currentText().trimmed()},
          {"notes", notes_->toPlainText()}, {"cover", cover_}, {"refs", images_},
          {"links", links_}, {"tags", tags_}, {"entities", entities_ ? tag_list(entities_) : QJsonArray{}}};
  if (entities_) {
    row.insert("entity_links", entity_links_);
  } else {
    QJsonObject mal;
    if (year_->value()) mal.insert("year", year_->value());
    if (total_->value()) mal.insert("total", total_->value());
    if (score_->value()) mal.insert("score", score_->value());
    if (!url_->text().trimmed().isEmpty()) mal.insert("url", url_->text().trimmed());
    if (!summary_->toPlainText().isEmpty()) mal.insert("summary", summary_->toPlainText());
    row.insert("mal", mal);
  }
  if (!cover_data_.isEmpty()) row.insert("cover_data", QString::fromLatin1(cover_data_.toBase64()));
  return row;
}

bool LibraryEditor::dirty() const {
  return !tag_->text().trimmed().isEmpty() || values() != original_ ||
         (relations_ && relations_->dirty());
}

void LibraryEditor::choose(Picker picker) {
  const bool entities = picker == Picker::Entities;
  const bool related = entities || picker == Picker::Links;
  const bool single = picker == Picker::Cover;
  auto* dialog = new QDialog(this);
  dialog->setObjectName("libraryPicker");
  dialog->setAttribute(Qt::WA_DeleteOnClose);
  dialog->setWindowTitle(entities ? tr("Select Entities") : related ? (kind_ == "source" ? tr("Select Characters") : tr("Select Sources"))
                                 : (single ? tr("Browse Image") : tr("Select References")));
  dialog->resize(440, single ? 620 : 510);
  auto* layout = new QVBoxLayout(dialog);
  auto* search = edit("libraryPickerSearch", dialog);
  search->setPlaceholderText(tr("Search…"));
  layout->addWidget(search);
  auto* choices = new QListWidget;
  choices->setObjectName("libraryChoices");
  layout->addWidget(choices);
  const auto selected = single ? LibraryAssociations(listings_).refIds(kind_, images_, links_)
                               : id_set(entities ? entity_links_ : related ? links_ : images_);
  const auto& rows = related ? listings_ : references_;
  for (const auto& value : rows) {
    const auto row = value.toObject();
    if (related && ((row.value("kind").toString() == kind_) != entities || row.value("id") == id_)) continue;
    const auto id = row.value(related ? "id" : "ref_id").toString();
    if (id.isEmpty() || (single && !selected.contains(id))) continue;
    auto* choice = new QListWidgetItem(row.value(related ? "name" : "label").toString(id), choices);
    choice->setData(Qt::UserRole, id);
    if (!single)
      choice->setCheckState(selected.contains(id) ? Qt::Checked : Qt::Unchecked);
    else if (id == cover_)
      choices->setCurrentItem(choice);
  }
  if (single) {
    auto* preview = plain_label(dialog);
    preview->setObjectName("libraryReferenceCoverPreview");
    preview->setFixedHeight(160);
    preview->setAlignment(Qt::AlignCenter);
    layout->addWidget(preview);
    auto show = [this, preview](QListWidgetItem* item) {
      preview->clear();
      if (item && thumbnail) thumbnail(preview, item->data(Qt::UserRole).toString());
    };
    connect(choices, &QListWidget::currentItemChanged, dialog, show);
    if (!choices->currentItem()) choices->setCurrentRow(0);
    else show(choices->currentItem());
  }
  auto* buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
  buttons->setObjectName("libraryConfirm");
  layout->addWidget(buttons);
  connect(search, &QLineEdit::textChanged, dialog, [choices](const QString& query) {
    for (int i = 0; i < choices->count(); ++i) {
      auto* item = choices->item(i);
      item->setHidden(!item->text().contains(query, Qt::CaseInsensitive));
    }
  });
  connect(buttons, &QDialogButtonBox::rejected, dialog, &QDialog::reject);
  connect(buttons, &QDialogButtonBox::accepted, dialog, &QDialog::accept);
  if (single) connect(choices, &QListWidget::itemDoubleClicked, dialog, &QDialog::accept);
  connect(dialog, &QDialog::accepted, this, [this, choices, single, related, entities, id = id_] {
    if (id != id_) return;
    if (single) {
      auto* current = choices->currentItem();
      if (!current || current->isHidden()) return;
      cover_data_.clear();
      cover_ = current->data(Qt::UserRole).toString();
      update_images();
      return;
    }
    QJsonArray checked;
    for (int i = 0; i < choices->count(); ++i) {
      const auto* item = choices->item(i);
      if (item->checkState() == Qt::Checked) checked.append(item->data(Qt::UserRole).toString());
    }
    if (related) {
      (entities ? entity_links_ : links_) = sorted_ids(id_set(checked));
      update_links();
    } else {
      images_ = sorted_ids(id_set(checked));
      update_images();
    }
  });
  dialog->open();
}

void LibraryEditor::update_links() {
  const auto selected = id_set(links_);
  const auto entities = id_set(entity_links_);
  QStringList names, entityNames;
  for (const auto& value : listings_) {
    const auto row = value.toObject();
    if (entities.contains(row.value("id").toString())) entityNames << row.value("name").toString();
    if (selected.contains(row.value("id").toString())) names << row.value("name").toString();
  }
  if (linked_entities_) linked_entities_->setPlainText(entityNames.join(", "));
  if (relations_) relations_->setPeers(entity_links_);
  associated_->setPlainText(names.join(", "));
  const bool available = !videos().isEmpty();
  frame_button_->setEnabled(available);
  frame_button_->setToolTip(available ? tr("Choose a video and preview a frame")
      : tr("Import a video directory or link a source with episodes first."));
}

void LibraryEditor::unlinkDraftImage(const QString& ref) {
  auto ids = id_set(images_);
  ids.remove(ref);
  images_ = sorted_ids(ids);
  if (cover_ == ref) cover_.clear();
  update_images();
}

QStringList LibraryEditor::linkedImages() const { return tag_names(images_); }

void LibraryEditor::update_images() {
  // Replace rather than reuse labels so an old thumbnail request cannot repaint a new record.
  clear_images(portrait_);
  clear_images(strip_);
  auto add_image = [this](QHBoxLayout* layout, const QString& id, int size, int index) {
    auto* image = plain_label(scroll_->widget());
    if (layout == portrait_) image->setObjectName("libraryPortrait");
    image->setAlignment(Qt::AlignCenter);
    image->setFixedSize(size, size);
    image->setText(tr("No image"));
    image->setProperty("libraryImage", true);
    image->setProperty("libraryIndex", index);
    image->installEventFilter(this);
    if (!id.isEmpty() || (index < 0 && !cover_data_.isEmpty())) {
      image->setCursor(Qt::PointingHandCursor);
      image->setToolTip(tr("Double-click to view"));
    }
    if (imageActions && !id.isEmpty() && !id.startsWith("cover:")) {
      image->setToolTip(tr("Double-click to view · Right-click for image actions"));
      image->setContextMenuPolicy(Qt::CustomContextMenu);
      connect(image, &QWidget::customContextMenuRequested, image, [this, image, id](QPoint pos) {
        auto* menu = new QMenu(image);
        menu->setAttribute(Qt::WA_DeleteOnClose);
        imageActions(menu, id_, id);
        menu->popup(image->mapToGlobal(pos));
      });
    }
    layout->addWidget(image);
    if (layout == portrait_ && !cover_data_.isEmpty())
      image->setPixmap(QPixmap::fromImage(preview_image(cover_data_, image->size())));
    else if (thumbnail && !id.isEmpty())
      thumbnail(image, id);
  };
  add_image(portrait_, cover_, 160, -1);
  const int shown = qMin(4, int(images_.size()));
  for (int i = 0; i < shown; ++i) add_image(strip_, images_.at(i).toString(), 52, i);
  if (!shown)
    strip_->addWidget(new QLabel(tr("No linked images")));
  else if (shown < images_.size()) {
    auto* more = button(tr("+%1").arg(images_.size() - shown), "libraryMoreImages", scroll_->widget());
    more->setToolTip(tr("Show all %1 linked images").arg(images_.size()));
    more->setCursor(Qt::PointingHandCursor);
    connect(more, &QPushButton::clicked, this, [this] {
      if (openAllImages) openAllImages(linkedImages());
    });
    strip_->addWidget(more);
  }
  strip_->addStretch();
}

void LibraryEditor::add_tag() {
  auto category = category_->currentText().trimmed();
  if (kind_ == "character" && category == "Character") {
    category = "Personality";
    category_->setCurrentText(category);
  }
  const auto text = tag_->text().trimmed();
  if (text.isEmpty()) return;
  if (category.isEmpty()) {
    category_->setFocus();
    return;
  }
  auto tags = tags_.value(category).toArray();
  if (!tags.contains(text)) tags.append(text);
  tags_.insert(category, tags);
  tag_->clear();
  update_tags();
}

void LibraryEditor::update_tags() {
  groups_->clear();
  for (auto it = tags_.begin(); it != tags_.end(); ++it) {
    const auto category = it.key();
    if (category_->findText(category) < 0) category_->addItem(category);
    auto* header = new QTreeWidgetItem(groups_, QStringList{category});
    auto font = groups_->font();
    font.setBold(true);
    header->setFont(0, font);
    for (const auto& value : it.value().toArray()) {
      const auto text = value.toString();
      auto* item = new QTreeWidgetItem(header);
      auto* row = new QWidget(groups_);
      auto* layout = new QHBoxLayout(row);
      ui::theme_gaps(row, layout, nullptr, {"space_xxs", "1"});
      auto* chip = plain_label(row);
      chip->setText(text);
      chip->setObjectName("libraryTag");
      layout->addWidget(chip);
      layout->addStretch();
      auto* discard = button("×", "libraryRemoveTag", row);
      discard->setAccessibleName(tr("Remove %1").arg(text));
      discard->setStyleSheet("padding: 1px 5px;");
      layout->addWidget(discard);
      groups_->setItemWidget(item, 0, row);
      connect(discard, &QPushButton::clicked, this, [this, category, text] {
        auto tags = tags_.value(category).toArray();
        auto names = tag_names(tags);
        names.removeAll(text);
        if (names.isEmpty()) tags_.remove(category);
        else tags_.insert(category, QJsonArray::fromStringList(names));
        update_tags();
      });
    }
    header->setExpanded(true);
  }
  fit_tag_rows(groups_);
}

}  // namespace rp::dashboard::private_catalog
