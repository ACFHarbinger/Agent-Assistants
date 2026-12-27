#include "game_library.hpp"
#include "library_grid.hpp"
#include "library_viewer.hpp"
#include "private_catalog_controls.hpp"
#include "ui/theme/theme_colors.hpp"
#include "ui/theme/theme_metrics.hpp"
#include <QCoreApplication>
#include <QFileDialog>
#include <QFormLayout>
#include <QGroupBox>
#include <QInputDialog>
#include <QMessageBox>
#include <QMouseEvent>
#include <QScrollArea>
#include <QSplitter>
#include <QTabWidget>
#include <QTimer>
#include <QVBoxLayout>

namespace rp::dashboard::private_catalog {
namespace {
// The Characters subtab's roles. A game character stores the capitalised name in its Role tag.
QStringList gameRoles() {
  QStringList names;
  for (auto role : characterRoles()) {
    role[0] = role.at(0).toUpper();
    names << role;
  }
  return names;
}
QString roleOf(const QJsonObject& row) { return row["tags"].toObject()["Role"].toArray().at(0).toString(); }
QString roleLabel(const QJsonObject& row) {
  const auto role = roleOf(row);
  return role.isEmpty() ? QCoreApplication::translate("GameLibrary", "Not set") : role;
}
QStringList refIds(const QJsonObject& row) {
  QStringList ids;
  for (const auto& id : row["refs"].toArray()) ids << id.toString();
  return ids;
}
void clearLayout(QHBoxLayout* layout) {
  while (auto* item = layout->takeAt(0)) {
    delete item->widget();
    delete item;
  }
}
}  // namespace

QString gameDisplayCover(const QJsonObject& character, const QJsonArray& assets) {
  const auto own = character["cover"].toString();
  if (!own.isEmpty()) return own;
  const auto id = character["id"].toString();
  QJsonObject latest;
  for (const auto& value : assets) {
    const auto asset = value.toObject();
    if (id.isEmpty() || asset["game_id"] != id || asset["kind"] != "concept" || asset["state"] == "rejected")
      continue;
    if (asset["canonical"].toBool() && asset["state"] == "locked") return "asset:" + asset["id"].toString();
    const auto created = asset["created"].toString(), newest = latest["created"].toString();
    if (latest.isEmpty() || created > newest ||
        (created == newest && asset["version"].toInt() > latest["version"].toInt()))
      latest = asset;
  }
  if (!latest.isEmpty()) return "asset:" + latest["id"].toString();
  return refIds(character).value(0);
}

GameLibrary::GameLibrary(CatalogWorkspace::Fetch fetch, QTabWidget* tabs)
    : QWidget(tabs), fetch_(std::move(fetch)), tabs_(tabs) {
  setObjectName("gameLibrary");
  // The same splitter as the Characters tab: the cards take the room, the panel its share.
  auto* layout = new QVBoxLayout(this);
  layout->setContentsMargins(0, 0, 0, 0);
  auto* split = new QSplitter(this);
  layout->addWidget(split);
  grid_ = new LibraryGrid("game", split);
  grid_->thumbnail = [this](QLabel* label, QString id) { thumbnail(label, id); };
  grid_->selected = [this](QString id) { select(id); };
  grid_->add = [this] {
    select({});
    name_->setFocus();
  };
  grid_->gallery = [this](QString id) {
    if (gallery) gallery(id);
  };
  grid_->opened = [this](QString id, QString) { open({id}, 0); };
  details_ = new QTabWidget(split);
  details_->setObjectName("gameDetails");
  split->setChildrenCollapsible(false);
  split->setSizes({1000, 480});
  split->setStretchFactor(0, 1);
  auto* scroll = new QScrollArea;
  scroll->setWidgetResizable(true);
  auto* page = new QWidget;
  page->setObjectName("libraryForm");
  scroll->setWidget(page);
  details_->addTab(scroll, tr("Character"));
  auto* column = new QVBoxLayout(page);
  ui::theme_gaps(page, column, "9");
  // Image header as in the Characters editor: a framed square portrait, its actions beside it.
  auto* top = new QHBoxLayout;
  portrait_ = plain_label(page);
  portrait_->setObjectName("libraryPortrait");
  portrait_->setWordWrap(true);
  portrait_->setFixedSize(160, 160);
  portrait_->setAlignment(Qt::AlignCenter);
  portrait_->setProperty("libraryImage", true);
  portrait_->setProperty("libraryIndex", -1);
  portrait_->installEventFilter(this);
  top->addWidget(portrait_);
  auto* coverActions = new QVBoxLayout;
  auto* cover = button(tr("Choose cover…"), "gameCover", page);
  auto* clear = button(tr("Clear Image"), "gameClearCover", page);
  clear->setToolTip(tr("Remove this character's own cover. The card then shows its concept art."));
  coverActions->addWidget(cover);
  coverActions->addWidget(clear);
  coverActions->addStretch();
  top->addLayout(coverActions);
  top->addStretch();
  column->addLayout(top);
  connect(clear, &QPushButton::clicked, this, [this] {
    coverData_.clear();
    cover_.clear();
    showPortrait();
  });
  auto* form = new QFormLayout;
  form->setRowWrapPolicy(QFormLayout::WrapLongRows);
  form->setFieldGrowthPolicy(QFormLayout::AllNonFixedFieldsGrow);
  form->setLabelAlignment(Qt::AlignLeft | Qt::AlignVCenter);
  column->addLayout(form);
  name_ = edit("gameName", page);
  role_ = new QComboBox;
  role_->setObjectName("gameRole");
  // "Not set" saves no Role tag, so a row whose role is unknown is never stored as a guess.
  role_->addItem(tr("Not set"), QString());
  for (const auto& role : gameRoles()) role_->addItem(role, role);
  status_ = new QComboBox;
  status_->setObjectName("gameStatus");
  status_->addItems({"Active", "Concept", "Archived"});
  tags_ = edit("gameTags", page);
  tags_->setPlaceholderText(tr("Comma-separated traits"));
  auto* chips = new QWidget(page);
  chips->setObjectName("gameTraitChips");
  chips->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
  traits_ = new QHBoxLayout(chips);
  ui::theme_gaps(chips, traits_, "space_xs", {"0"});
  connect(tags_, &QLineEdit::textChanged, this, &GameLibrary::updateTraits);
  form->addRow(tr("Name *"), name_);
  form->addRow(tr("Role"), role_);
  form->addRow(tr("Status"), status_);
  form->addRow(tr("Traits"), tags_);
  form->addRow(QString{}, chips);
  updateTraits();
  connect(cover, &QPushButton::clicked, this, [this] {
    const auto path = QFileDialog::getOpenFileName(this, tr("Choose a portrait"), {},
                                                   tr("Images (*.jpg *.jpeg *.png *.webp)"));
    if (path.isEmpty()) return;
    const auto image = QImage(path).scaled(360, 360, Qt::KeepAspectRatio, Qt::SmoothTransformation);
    for (int quality : {86, 72, 52, 32}) {
      QByteArray bytes;
      QBuffer out(&bytes);
      out.open(QIODevice::WriteOnly);
      if (!image.save(&out, "JPEG", quality) || bytes.size() > 36 * 1024) continue;
      coverData_ = bytes.toBase64();
      cover_.clear();
      showPortrait();
      return;
    }
    QMessageBox::warning(this, tr("Cover"), tr("Choose a smaller readable image."));
  });
  notes_ = new QPlainTextEdit;
  notes_->setObjectName("gameNotes");
  notes_->setPlaceholderText(tr("Character notes"));
  notes_->setMaximumHeight(100);
  form->addRow(tr("Notes"), notes_);
  // Linked Images as in the Characters editor: up to four thumbnails, then +N for the rest.
  auto* images = new QGroupBox(tr("Linked Images"), page);
  column->addWidget(images);
  auto* imageBox = new QVBoxLayout(images);
  ui::theme_gaps(images, imageBox, nullptr, {"space_lg", "20", "space_lg", "space_lg"});
  strip_ = new QHBoxLayout;
  imageBox->addLayout(strip_);
  inspirations_ = linkEditor(page, column);
  // The strip follows the draft: + Image and Unlink update it before a save.
  auto queueImages = [this] {
    if (imagesQueued_) return;
    imagesQueued_ = true;
    QTimer::singleShot(0, this, [this] {
      imagesQueued_ = false;
      updateImages();
    });
  };
  connect(inspirations_->model(), &QAbstractItemModel::rowsInserted, this, queueImages);
  connect(inspirations_->model(), &QAbstractItemModel::rowsRemoved, this, queueImages);
  auto* save = button(tr("Save character"), "gameSave", page);
  save->setProperty("role", "primary");
  column->addWidget(save, 0, Qt::AlignLeft);  // the form can be wider than its pane
  connect(save, &QPushButton::clicked, this, [this] {
    if (name_->text().trimmed().isEmpty()) {
      name_->setFocus();
      return;
    }
    QJsonObject tags;
    for (const auto& v : characters_)
      if (v.toObject()["id"] == current_) tags = v.toObject()["tags"].toObject();
    if (const auto role = role_->currentData().toString(); role.isEmpty())
      tags.remove("Role");
    else
      tags["Role"] = QJsonArray{role};
    tags["Traits"] = tag_list(tags_);
    QJsonObject row{{"name", name_->text().trimmed()},
                    {"tags", tags},
                    {"status", status_->currentText()},
                    {"notes", notes_->toPlainText()},
                    {"inspirations", links(inspirations_)}};
    if (!current_.isEmpty()) row["id"] = current_;
    if (!coverData_.isEmpty())
      row["cover_data"] = QString::fromLatin1(coverData_);
    else
      row["cover"] = cover_;
    write({{"op", "save-game-character"}, {"listing", row}});
  });

  auto* versions = new QWidget;
  details_->addTab(versions, tr("Assets && versions"));
  auto* stack = new QVBoxLayout(versions);
  summary_ = new QLabel;
  summary_->setTextFormat(Qt::PlainText);
  stack->addWidget(summary_);
  assets_ =
      table({tr("Asset"), tr("Kind"), tr("Version"), tr("State"), tr("Created")}, "gameAssets", versions);
  assets_->setAlternatingRowColors(false);
  assets_->setSelectionMode(QAbstractItemView::ExtendedSelection);
  assets_->setSelectionBehavior(QAbstractItemView::SelectRows);
  assets_->horizontalHeader()->setSectionResizeMode(QHeaderView::ResizeToContents);
  assets_->horizontalHeader()->setSectionResizeMode(0, QHeaderView::Stretch);
  stack->addWidget(assets_);
  auto* actions = new QGridLayout;
  stack->addLayout(actions);
  const QStringList labels{tr("Add asset"), tr("New version"), tr("Edit / review"), tr("Preview"),
                           tr("Compare selection")};
  for (int i = 0; i < labels.size(); ++i) {
    auto* action = button(labels[i], "gameAction", versions);
    action->setObjectName("gameAction" + QString::number(i));
    actions->addWidget(action, i / 3, i % 3, 1, i == 4 ? 2 : 1);
    connect(action, &QPushButton::clicked, this, [this, i] {
      if (i == 0) return editAsset({}, false);
      if (i == 4) return compare();
      if (assets_->currentRow() < 0) return;
      const auto data = assets_->item(assets_->currentRow(), 0)->data(Qt::UserRole).toJsonObject();
      if (i == 3) return preview(data);
      editAsset(data["id"].toString(), i == 1);
    });
  }
  connect(assets_, &QTableWidget::cellDoubleClicked, this,
          [this](int r, int) { preview(assets_->item(r, 0)->data(Qt::UserRole).toJsonObject()); });
  tree_ = new QTreeWidget;
  tree_->setObjectName("gameLineage");
  tree_->setHeaderLabels({tr("Lineage"), tr("Relationship"), tr("Note")});
  tree_->header()->setSectionResizeMode(0, QHeaderView::Stretch);
  details_->addTab(tree_, tr("Lineage"));
  connect(tree_, &QTreeWidget::itemClicked, this, [this](QTreeWidgetItem* node, int) { openNode(node); });

  coverage_ = new QWidget(tabs);
  coverage_->setObjectName("gameCoverage");
  auto* coverageLayout = new QVBoxLayout(coverage_);
  filter_ = new QComboBox;
  filter_->setObjectName("coverageRole");
  filter_->addItem(tr("All roles"));
  filter_->addItem(tr("Not set"), QString());
  for (const auto& role : gameRoles()) filter_->addItem(role, role);
  coverageLayout->addWidget(filter_, 0, Qt::AlignLeft);
  matrix_ = table({tr("Game character"), tr("Role"), tr("References"), tr("Canonical concept"),
                   tr("3D model"), tr("Rig"), tr("Animations")},
                  "coverageTable", coverage_);
  matrix_->setAlternatingRowColors(false);
  matrix_->horizontalHeader()->setSectionResizeMode(QHeaderView::Stretch);
  coverageLayout->addWidget(matrix_);
  connect(filter_, &QComboBox::currentIndexChanged, this, [this] { refreshCoverage(); });
  connect(matrix_, &QTableWidget::cellClicked, this, [this](int row, int col) {
    tabs_->setCurrentWidget(this);
    select(matrix_->item(row, 0)->data(Qt::UserRole).toString());
    details_->setCurrentIndex(col < 2 ? 0 : col == 2 ? 2 : 1);
  });
}

void GameLibrary::populate(const QJsonObject& data, const QString& saved) {
  characters_ = data["game_characters"].toArray();
  versions_ = data["game_assets"].toArray();
  const auto oldRoles = roles_;
  roles_ = data["inspiration_roles"].toArray();
  refs_ = data["refs"].toArray();
  listings_ = data["listings"].toArray();
  QJsonArray cards;
  QString selected = current_;
  for (const auto& v : characters_) {
    auto row = v.toObject();
    if (row["id"] == saved) selected = saved;
    row["type"] = roleLabel(row);
    // Only the card copy carries the fallback image; characters_ keeps the stored cover.
    row["cover"] = gameDisplayCover(row, versions_);
    cards.append(row);
  }
  grid_->setRows(cards);
  refreshCoverage();
  // Editing role names is an independent write. Preserve unsaved character fields and notes.
  if (!oldRoles.isEmpty() && saved.isEmpty() && oldRoles != roles_) {
    QString added;
    for (const auto& role : roles_)
      if (!oldRoles.contains(role)) added = role.toString();
    QJsonArray draft;
    for (const auto& value : links(inspirations_)) {
      auto link = value.toObject();
      if (!roles_.contains(link["role"]) && !added.isEmpty()) link["role"] = added;
      draft.append(link);
    }
    syncLinks(inspirations_, draft);
    refreshAssets();
    return;
  }
  if (!saved.isEmpty()) {
    for (const auto& v : versions_)
      if (v.toObject()["id"] == saved) {
        selectedAsset_ = saved;
        select(v.toObject()["game_id"].toString());
        details_->setCurrentIndex(1);
        return;
      }
  }
  if (selected.isEmpty() && !cards.isEmpty()) selected = cards.first().toObject()["id"].toString();
  select(selected);
}

void GameLibrary::select(QString id) {
  current_ = id;
  grid_->setSelected(id);
  QJsonObject row;
  for (const auto& v : characters_)
    if (v.toObject()["id"] == id) row = v.toObject();
  const auto tags = row["tags"].toObject();
  name_->setText(row["name"].toString());
  const auto role = roleOf(row);
  // A role outside the list (an older "Enemies") is kept on its own row and not offered to the next.
  while (role_->count() > 1 + gameRoles().size()) role_->removeItem(role_->count() - 1);
  int roleIndex = role_->findData(role);
  if (roleIndex < 0) {
    role_->addItem(role, role);
    roleIndex = role_->count() - 1;
  }
  role_->setCurrentIndex(roleIndex);
  status_->setCurrentText(row["status"].toString("Active"));
  notes_->setPlainText(row["notes"].toString());
  QStringList traits;
  for (const auto& v : tags["Traits"].toArray()) traits << v.toString();
  tags_->setText(traits.join(", "));
  syncLinks(inspirations_, row["inspirations"].toArray());
  coverData_.clear();
  cover_ = row["cover"].toString();
  auto bare = row;
  bare.remove("cover");
  display_ = gameDisplayCover(bare, versions_);
  showPortrait();
  updateImages();
  details_->setCurrentIndex(0);
  details_->setTabEnabled(1, !id.isEmpty());
  details_->setTabEnabled(2, !id.isEmpty());
  refreshAssets();
}

QStringList GameLibrary::referenceIds(const QString& id) const {
  for (const auto& v : characters_)
    if (v.toObject()["id"] == id) return refIds(v.toObject());
  return {};
}

QString GameLibrary::imageLabel(const QString& key) const {
  if (key.startsWith("asset:")) return title("asset", key.mid(6));
  if (key.startsWith("cover:")) {
    for (const auto& v : characters_)
      if (v.toObject()["cover"] == key) return v.toObject()["name"].toString();
    return tr("Cover image");
  }
  return title("ref", key);
}

void GameLibrary::open(const QStringList& keys, int start) {
  if (keys.isEmpty()) return;
  QList<LibraryViewItem> items;
  for (const auto& key : keys) items.append({key, imageLabel(key), {}});
  new LibraryViewer(fetch_, items, start, this);
}

bool GameLibrary::eventFilter(QObject* watched, QEvent* event) {
  if (event->type() == QEvent::MouseButtonDblClick && watched->property("libraryImage").toBool() &&
      static_cast<QMouseEvent*>(event)->button() == Qt::LeftButton) {
    const int index = watched->property("libraryIndex").toInt();
    if (index >= 0) {
      open(linkedImages(), index);
    } else if (!coverData_.isEmpty()) {
      new LibraryViewer(fetch_, {LibraryViewItem{{}, tr("Cover image"), QByteArray::fromBase64(coverData_)}},
                        0, this);
    } else {
      const auto key = cover_.isEmpty() ? display_ : cover_;
      if (!key.isEmpty()) open({key}, 0);
    }
    return true;
  }
  return QWidget::eventFilter(watched, event);
}

void GameLibrary::showPortrait() {
  // A new label text drops the old pixmap; a new libraryRef drops any late reply for the old one.
  portrait_->setText(tr("No image"));
  portrait_->setProperty("libraryRef", QString{});
  portrait_->setProperty("displayOnly", false);
  portrait_->setToolTip({});
  portrait_->setCursor(Qt::ArrowCursor);
  if (!coverData_.isEmpty()) {
    portrait_->setPixmap(QPixmap::fromImage(
        preview_image(QByteArray::fromBase64(coverData_), portrait_->size())));
    portrait_->setToolTip(tr("Unsaved cover · Double-click to view"));
    portrait_->setCursor(Qt::PointingHandCursor);
    return;
  }
  const auto key = cover_.isEmpty() ? display_ : cover_;
  if (key.isEmpty()) return;
  portrait_->setCursor(Qt::PointingHandCursor);
  if (cover_.isEmpty()) {
    portrait_->setProperty("displayOnly", true);
    portrait_->setToolTip(key.startsWith("asset:")
                              ? tr("No cover: showing the concept %1 · Double-click to view").arg(imageLabel(key))
                              : tr("No cover: showing a linked image · Double-click to view"));
  } else {
    portrait_->setToolTip(tr("Double-click to view"));
  }
  if (thumbnail) thumbnail(portrait_, key);
}

// The reference images among the draft inspirations, in order: + Image and Unlink show at once.
QStringList GameLibrary::linkedImages() const {
  QStringList images;
  for (const auto& v : links(inspirations_))
    if (v.toObject()["kind"] == "ref" && !images.contains(v.toObject()["id"].toString()))
      images << v.toObject()["id"].toString();
  return images;
}

void GameLibrary::updateImages() {
  // Replace rather than reuse labels so an old thumbnail request cannot repaint a new record.
  clearLayout(strip_);
  const auto images = linkedImages();
  auto* parent = portrait_->parentWidget();
  const int shown = qMin(4, int(images.size()));
  for (int i = 0; i < shown; ++i) {
    auto* image = plain_label(parent);
    image->setObjectName("gameLinkedImage");
    image->setAlignment(Qt::AlignCenter);
    image->setFixedSize(52, 52);
    image->setText(tr("No image"));
    image->setProperty("libraryImage", true);
    image->setProperty("libraryIndex", i);
    image->setCursor(Qt::PointingHandCursor);
    image->setToolTip(imageLabel(images[i]) + "\n" + tr("Double-click to view"));
    image->installEventFilter(this);
    strip_->addWidget(image);
    if (thumbnail) thumbnail(image, images[i]);
  }
  if (!shown) {
    auto* none = plain_label(parent);
    none->setText(tr("No linked images"));
    strip_->addWidget(none);
  } else if (shown < images.size()) {
    auto* more = button(tr("+%1").arg(images.size() - shown), "libraryMoreImages", parent);
    more->setToolTip(tr("Show all %1 linked images").arg(images.size()));
    more->setCursor(Qt::PointingHandCursor);
    connect(more, &QPushButton::clicked, this, [this, images] {
      if (openAllImages) openAllImages(images);
    });
    strip_->addWidget(more);
  }
  strip_->addStretch();
}

void GameLibrary::updateTraits() {
  clearLayout(traits_);
  auto* parent = traits_->parentWidget();
  for (const auto& value : tag_list(tags_)) {
    auto* chip = plain_label(parent);
    chip->setWordWrap(false);
    chip->setObjectName("libraryTag");
    chip->setText(value.toString());
    traits_->addWidget(chip);
  }
  traits_->addStretch();
  parent->setVisible(traits_->count() > 1);
}

void GameLibrary::refreshCoverage() {
  QSet<QString> superseded;
  for (const auto& v : versions_) {
    auto asset = v.toObject();
    if (asset["kind"] == "animation" && asset["state"] != "rejected")
      superseded.insert(asset["previous"].toString());
  }
  matrix_->setSortingEnabled(false);
  matrix_->setRowCount(0);
  for (const auto& value : characters_) {
    const auto row = value.toObject();
    if (filter_->currentIndex() && roleOf(row) != filter_->currentData().toString()) continue;
    const int r = matrix_->rowCount();
    matrix_->insertRow(r);
    const auto id = row["id"].toString();
    QSet<QString> refs, animations;
    bool canonical = false, model = false, rig = false;
    auto collect = [&](QJsonObject object) {
      for (const auto& v : object["inspirations"].toArray()) refs.insert(v.toObject()["id"].toString());
    };
    collect(row);
    for (const auto& v : versions_) {
      const auto asset = v.toObject();
      if (asset["game_id"] != id || asset["state"] == "rejected") continue;
      collect(asset);
      canonical |= asset["canonical"].toBool() && asset["state"] == "locked" && asset["kind"] == "concept";
      model |= asset["kind"] == "model";
      rig |= asset["kind"] == "rig";
      if (asset["kind"] == "animation" && !superseded.contains(asset["id"].toString()))
        animations.insert(asset["id"].toString());
    }
    const QStringList values{row["name"].toString(),
                             roleLabel(row),
                             QString::number(refs.size()),
                             canonical ? tr("Locked") : tr("Missing"),
                             model ? tr("Ready") : tr("Missing"),
                             rig ? tr("Ready") : tr("Missing"),
                             QString::number(animations.size())};
    for (int c = 0; c < values.size(); ++c) {
      auto* cell = new QTableWidgetItem(values[c]);
      cell->setData(Qt::UserRole, id);
      if (c == 2 || c == 6) cell->setData(Qt::DisplayRole, values[c].toInt());
      if (values[c] == "0" || values[c] == tr("Missing")) {
        ui::set_item_tint(matrix_, cell, "warn");
        cell->setToolTip(tr("Missing · open character"));
      }
      matrix_->setItem(r, c, cell);
    }
  }
  matrix_->setSortingEnabled(true);
}
}  // namespace rp::dashboard::private_catalog
