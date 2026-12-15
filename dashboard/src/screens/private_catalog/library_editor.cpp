#include "library_editor.hpp"

#include <QDialog>
#include <QFileInfo>
#include <QTextDocument>
#include <QDialogButtonBox>
#include <QFormLayout>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QListWidget>
#include <QMessageBox>
#include <QPlainTextEdit>
#include <QScrollArea>
#include <QScrollBar>
#include <QSet>
#include <QTreeWidget>

#include "private_catalog_controls.hpp"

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
  content->setContentsMargins(10, 20, 10, 10);
  return content;
}

}  // namespace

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
  main->setSpacing(9);
  auto* top = new QHBoxLayout;
  portrait_ = new QHBoxLayout;
  top->addLayout(portrait_);
  auto* actions = new QVBoxLayout;
  auto* browse = button(tr("Browse Image"), "libraryCover", page);
  auto* clear = button(tr("Clear Image"), "libraryClearCover", page);
  actions->addWidget(browse);
  actions->addWidget(clear);
  actions->addStretch();
  top->addLayout(actions);
  top->addStretch();
  main->addLayout(top);
  connect(browse, &QPushButton::clicked, this, [this] { choose(Picker::Cover); });
  connect(clear, &QPushButton::clicked, this, [this] {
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
  const auto types = source ? QStringList{"Anime", "Hentai", "Manga", "Other"}
                            : QStringList{"Character", "Person", "Organization", "Other"};
  for (const auto& type : types) type_->addItem(type, type.toLower());
  status_ = new QComboBox;
  status_->setObjectName("libraryStatus");
  status_->setEditable(true);
  status_->setInsertPolicy(QComboBox::NoInsert);
  status_->addItems(source ? QStringList{"Plan to Watch", "Watching / Reading", "Completed",
                                         "On Hold", "Dropped"}
                           : QStringList{"Active", "Archived"});
  form->addRow(source ? tr("Title *") : tr("Name *"), name_);
  form->addRow(tr("Type"), type_);
  form->addRow(tr("Status"), status_);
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
    entities_ = edit("libraryEntities", page);
    entities_->setPlaceholderText(tr("Separate entities with commas"));
    form->addRow(tr("Entities"), entities_);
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
    episodes_ = new QListWidget;
    episodes_->setObjectName("libraryEpisodes");
    episodes_->setMinimumHeight(100);
    layout->addWidget(episodes_);
  }
  auto* tags = section(main, tr("All Tags (by Category)"));
  auto* fields = new QHBoxLayout;
  category_ = new QComboBox;
  category_->setObjectName("libraryCategory");
  category_->setEditable(true);
  category_->setInsertPolicy(QComboBox::NoInsert);
  category_->addItems(source ? QStringList{"Genre", "Copyright"}
                             : QStringList{"Character", "Copyright", "Physical traits", "Outfit", "Role"});
  category_->setAccessibleName(tr("Tag category"));
  fields->addWidget(category_);
  tag_ = edit("libraryTag", page);
  tag_->setPlaceholderText(tr("Add tag…"));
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
  connect(add, &QPushButton::clicked, this, &LibraryEditor::add_tag);
  connect(tag_, &QLineEdit::returnPressed, this, &LibraryEditor::add_tag);

  auto* images = section(main, tr("Linked Images"));
  strip_ = new QHBoxLayout;
  images->addLayout(strip_);
  auto* select = button(tr("Select Images"), "libraryImages", page);
  images->addWidget(select);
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
    if (save && tag_->text().trimmed().isEmpty()) save(values());
  });
  connect(delete_button_, &QPushButton::clicked, this, [this] {
    auto* box = new QMessageBox(QMessageBox::Question, tr("Delete entry"),
                                tr("Delete this listing and its associations? Reference records will remain."),
                                QMessageBox::Yes | QMessageBox::Cancel, this);
    box->setAttribute(Qt::WA_DeleteOnClose);
    box->setDefaultButton(QMessageBox::Cancel);
    connect(box, &QMessageBox::finished, this, [this, id = id_](int answer) {
      if (answer == QMessageBox::Yes && remove && id == id_) remove(id);
    });
    box->open();
  });
  setEntry({}, {}, {});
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
    episodes_->clear();
    const auto episodes = entry.value("episodes").toArray();
    local_file_->setText(episodes.isEmpty() ? QString{} : episodes.first().toObject()["path"].toString());
    local_file_->setCursorPosition(local_file_->text().size());
    episode_box_->setVisible(!episodes.isEmpty());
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
  cover_ = entry.value("cover").toString();
  images_ = entry.value("refs").toArray();
  links_ = entry.value("links").toArray();
  tags_ = entry.value("tags").toObject();
  tag_->clear();
  name_->setText(entry.value("name").toString());
  const auto type = entry.value("type").toString(type_->itemData(0).toString());
  if (type_->findData(type) < 0) type_->addItem(type, type);
  type_->setCurrentIndex(type_->findData(type));
  status_->setCurrentText(entry.value("status").toString(status_->itemText(0)));
  notes_->setPlainText(entry.value("notes").toString());
  if (entities_) entities_->setText(tag_names(entry.value("entities").toArray()).join(", "));
  update_links();
  update_images();
  update_tags();
  delete_button_->setEnabled(!id_.isEmpty());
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
  refresh("links", links_, ids_of(listings_, "id"));
  refresh("refs", images_, refs);
  const auto latest_cover = entry.value("cover").toString();
  if (cover_ == original_.value("cover").toString()) cover_ = latest_cover;
  if (!refs.contains(cover_)) cover_.clear();
  original_.insert("cover", refs.contains(latest_cover) ? latest_cover : QString{});
  update_links();
  update_images();
}

QJsonObject LibraryEditor::values() const {
  return {{"id", id_}, {"kind", kind_}, {"name", name_->text().trimmed()},
          {"type", type_->currentData().toString()}, {"status", status_->currentText().trimmed()},
          {"notes", notes_->toPlainText()}, {"cover", cover_}, {"refs", images_},
          {"links", links_}, {"tags", tags_}, {"entities", entities_ ? tag_list(entities_) : QJsonArray{}}};
}

bool LibraryEditor::dirty() const {
  return !tag_->text().trimmed().isEmpty() || values() != original_;
}

void LibraryEditor::choose(Picker picker) {
  const bool related = picker == Picker::Links;
  const bool single = picker == Picker::Cover;
  auto* dialog = new QDialog(this);
  dialog->setObjectName("libraryPicker");
  dialog->setAttribute(Qt::WA_DeleteOnClose);
  dialog->setWindowTitle(related ? (kind_ == "source" ? tr("Select Characters") : tr("Select Sources"))
                                 : (single ? tr("Browse Image") : tr("Select Images")));
  dialog->resize(440, 510);
  auto* layout = new QVBoxLayout(dialog);
  auto* search = edit("libraryPickerSearch", dialog);
  search->setPlaceholderText(tr("Search…"));
  layout->addWidget(search);
  auto* choices = new QListWidget;
  choices->setObjectName("libraryChoices");
  layout->addWidget(choices);
  const auto selected = id_set(related ? links_ : images_);
  const auto& rows = related ? listings_ : references_;
  for (const auto& value : rows) {
    const auto row = value.toObject();
    if (related && row.value("kind").toString() == kind_) continue;
    const auto id = row.value(related ? "id" : "ref_id").toString();
    if (id.isEmpty()) continue;
    auto* choice = new QListWidgetItem(row.value(related ? "name" : "label").toString(id), choices);
    choice->setData(Qt::UserRole, id);
    if (!single)
      choice->setCheckState(selected.contains(id) ? Qt::Checked : Qt::Unchecked);
    else if (id == cover_)
      choices->setCurrentItem(choice);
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
  connect(dialog, &QDialog::accepted, this, [this, choices, single, related, id = id_] {
    if (id != id_) return;
    if (single) {
      auto* current = choices->currentItem();
      if (!current || current->isHidden()) return;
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
      links_ = sorted_ids(id_set(checked));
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
  QStringList names;
  for (const auto& value : listings_) {
    const auto row = value.toObject();
    if (selected.contains(row.value("id").toString())) names << row.value("name").toString();
  }
  associated_->setPlainText(names.join(", "));
}

void LibraryEditor::update_images() {
  // Replace rather than reuse labels so an old thumbnail request cannot repaint a new record.
  clear_images(portrait_);
  clear_images(strip_);
  auto add_image = [this](QHBoxLayout* layout, const QString& id, int size) {
    auto* image = plain_label(scroll_->widget());
    if (layout == portrait_) image->setObjectName("libraryPortrait");
    image->setAlignment(Qt::AlignCenter);
    image->setFixedSize(size, size);
    image->setText(tr("No image"));
    image->setProperty("libraryImage", true);
    layout->addWidget(image);
    if (thumbnail && !id.isEmpty()) thumbnail(image, id);
  };
  add_image(portrait_, cover_, 160);
  const int shown = qMin(4, int(images_.size()));
  for (int i = 0; i < shown; ++i) add_image(strip_, images_.at(i).toString(), 52);
  if (!shown)
    strip_->addWidget(new QLabel(tr("No linked images")));
  else if (shown < images_.size())
    strip_->addWidget(new QLabel(tr("+%1").arg(images_.size() - shown)));
  strip_->addStretch();
}

void LibraryEditor::add_tag() {
  const auto category = category_->currentText().trimmed();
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
      auto* row = new QWidget;
      auto* layout = new QHBoxLayout(row);
      layout->setContentsMargins(2, 1, 2, 1);
      auto* chip = plain_label(row);
      chip->setText(text);
      chip->setObjectName("libraryTag");
      layout->addWidget(chip);
      layout->addStretch();
      auto* discard = button("×", "libraryRemoveTag", row);
      discard->setAccessibleName(tr("Remove %1").arg(text));
      discard->setStyleSheet("padding: 1px 5px;");
      layout->addWidget(discard);
      item->setSizeHint(0, layout->sizeHint());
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
}

}  // namespace rp::dashboard::private_catalog
