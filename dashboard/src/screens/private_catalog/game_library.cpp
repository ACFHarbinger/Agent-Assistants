#include "game_library.hpp"
#include "library_grid.hpp"
#include "private_catalog_controls.hpp"
#include <QFileDialog>
#include <QFormLayout>
#include <QInputDialog>
#include <QMessageBox>
#include <QScrollArea>
#include <QSplitter>
#include <QTabWidget>
#include <QVBoxLayout>

namespace rp::dashboard::private_catalog {
namespace {
QString roleOf(const QJsonObject& row) { return row["tags"].toObject()["Role"].toArray().at(0).toString(); }
QStringList refIds(const QJsonObject& row) {
  QStringList ids;
  for (const auto& id : row["refs"].toArray()) ids << id.toString();
  return ids;
}
}  // namespace

GameLibrary::GameLibrary(CatalogWorkspace::Fetch fetch, QTabWidget* tabs)
    : QWidget(tabs), fetch_(std::move(fetch)), tabs_(tabs) {
  setObjectName("gameLibrary");
  auto* layout = new QVBoxLayout(this);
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
    for (const auto& row : characters_)
      if (row.toObject()["id"] == id) view(refIds(row.toObject()));
  };
  grid_->opened = [this](QString id, QString) { view({id}); };
  details_ = new QTabWidget(split);
  details_->setObjectName("gameDetails");
  split->setSizes({760, 690});
  split->setChildrenCollapsible(false);
  auto* scroll = new QScrollArea;
  scroll->setWidgetResizable(true);
  auto* page = new QWidget;
  scroll->setWidget(page);
  details_->addTab(scroll, tr("Character"));
  auto* column = new QVBoxLayout(page);
  auto* top = new QHBoxLayout;
  portrait_ = new QLabel;
  portrait_->setFixedSize(140, 160);
  portrait_->setAlignment(Qt::AlignCenter);
  top->addWidget(portrait_);
  auto* form = new QFormLayout;
  top->addLayout(form, 1);
  column->addLayout(top);
  name_ = edit("gameName", page);
  role_ = new QComboBox;
  role_->addItems({"Staff", "Enemies", "Playable"});
  status_ = new QComboBox;
  status_->addItems({"Active", "Concept", "Archived"});
  tags_ = edit("gameTags", page);
  tags_->setPlaceholderText(tr("Comma-separated traits"));
  form->addRow(tr("Name"), name_);
  form->addRow(tr("Role"), role_);
  form->addRow(tr("Status"), status_);
  form->addRow(tr("Traits"), tags_);
  auto* cover = button(tr("Choose cover…"), "gameCover", page);
  form->addRow(cover);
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
      portrait_->setProperty("libraryRef", QString{});
      portrait_->setPixmap(
          QPixmap::fromImage(image).scaled(portrait_->size(), Qt::KeepAspectRatio, Qt::SmoothTransformation));
      return;
    }
    QMessageBox::warning(this, tr("Cover"), tr("Choose a smaller readable image."));
  });
  notes_ = new QPlainTextEdit;
  notes_->setPlaceholderText(tr("Character notes"));
  notes_->setMaximumHeight(100);
  column->addWidget(notes_);
  inspirations_ = linkEditor(page, column);
  auto* save = button(tr("Save character"), "gameSave", page);
  save->setProperty("role", "primary");
  column->addWidget(save);
  connect(save, &QPushButton::clicked, this, [this] {
    if (name_->text().trimmed().isEmpty()) {
      name_->setFocus();
      return;
    }
    QJsonObject tags;
    for (const auto& v : characters_)
      if (v.toObject()["id"] == current_) tags = v.toObject()["tags"].toObject();
    tags["Role"] = QJsonArray{role_->currentText()};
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
  details_->addTab(versions, tr("Assets & versions"));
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
  filter_->addItems({tr("All roles"), "Staff", "Enemies", "Playable"});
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
    row["type"] = roleOf(row);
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
  role_->setCurrentText(roleOf(row).isEmpty() ? "Staff" : roleOf(row));
  status_->setCurrentText(row["status"].toString("Active"));
  notes_->setPlainText(row["notes"].toString());
  QStringList traits;
  for (const auto& v : tags["Traits"].toArray()) traits << v.toString();
  tags_->setText(traits.join(", "));
  syncLinks(inspirations_, row["inspirations"].toArray());
  coverData_.clear();
  cover_ = row["cover"].toString();
  portrait_->setText(tr("No cover"));
  portrait_->setProperty("libraryRef", cover_);
  if (!cover_.isEmpty()) thumbnail(portrait_, cover_);
  details_->setCurrentIndex(0);
  details_->setTabEnabled(1, !id.isEmpty());
  details_->setTabEnabled(2, !id.isEmpty());
  refreshAssets();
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
    if (filter_->currentIndex() && roleOf(row) != filter_->currentText()) continue;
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
                             roleOf(row),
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
        cell->setBackground(QColor(192, 96, 32, 65));
        cell->setToolTip(tr("Missing · open character"));
      }
      matrix_->setItem(r, c, cell);
    }
  }
  matrix_->setSortingEnabled(true);
}
}  // namespace rp::dashboard::private_catalog
