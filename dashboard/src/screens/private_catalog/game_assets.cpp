#include "game_library.hpp"
#include "private_catalog_controls.hpp"
#include "ui/theme/theme_metrics.hpp"
#include <QCheckBox>
#include <QDateEdit>
#include <QDialog>
#include <QDialogButtonBox>
#include <QDoubleSpinBox>
#include <QFileDialog>
#include <QFormLayout>
#include <QInputDialog>
#include <QListWidget>
#include <QMessageBox>
#include <QScrollArea>
#include <QTabWidget>
#include <QTimer>
#include <QVBoxLayout>

namespace rp::dashboard::private_catalog {
namespace {
void fitLinkRows(QTableWidget* links) {
  for (int r = 0; r < links->rowCount(); ++r)
    if (const auto* roles = links->cellWidget(r, 1))
      links->setRowHeight(r, roles->sizeHint().height() + ui::theme_gap(links, "space_xs"));
}
}  // namespace

QString GameLibrary::title(QString kind, QString id) const {
  if (id.isEmpty()) return {};
  const auto& rows = kind == "ref" ? refs_ : kind == "asset" ? versions_ : listings_;
  for (const auto& v : rows) {
    auto row = v.toObject();
    if (row[kind == "ref" ? "ref_id" : "id"] != id) continue;
    if (kind == "ref") return row["label"].toString(id);
    return row["name"].toString() +
           (kind == "asset" ? QString(" · v%1").arg(row["version"].toInt()) : QString());
  }
  return id;
}

void GameLibrary::manageRoles() {
  QStringList roles = tag_names(roles_);
  bool ok = false;
  const auto previous =
      QInputDialog::getItem(this, tr("Inspiration roles"), tr("Choose a role to rename or add one"),
                            QStringList{tr("+ Add role")} + roles, 0, false, &ok);
  if (!ok) return;
  const auto old = roles.contains(previous) ? previous : QString{};
  const auto role =
      QInputDialog::getText(this, tr("Inspiration roles"), tr("Role name"), QLineEdit::Normal, old, &ok)
          .trimmed();
  if (ok && !role.isEmpty() && role != old)
    write({{"op", "edit-inspiration-role"}, {"role", role}, {"previous", old}});
}

QTableWidget* GameLibrary::linkEditor(QWidget* parent, QVBoxLayout* column) {
  auto* links = table({tr("Inspiration"), tr("Role"), tr("Note")}, "inspirationLinks", parent);
  links->setAlternatingRowColors(false);
  links->setMinimumHeight(130);
  links->setEditTriggers(QAbstractItemView::DoubleClicked | QAbstractItemView::EditKeyPressed);
  links->horizontalHeader()->setSectionResizeMode(QHeaderView::Stretch);
  // After the change of theme has reached the role boxes, which are restyled after the table.
  ui::follow_theme(links, QStringLiteral("inspirationRows"),
                   [links] { QTimer::singleShot(0, links, [links] { fitLinkRows(links); }); });
  auto* actions = new QHBoxLayout;
  column->addLayout(actions);
  for (const auto& kind : {QString("character"), QString("ref")}) {
    auto* add = new QPushButton(kind == "character" ? tr("+ Character") : tr("+ Image"));
    actions->addWidget(add);
    connect(add, &QPushButton::clicked, this, [this, kind, links] {
      QDialog chooser(this);
      chooser.setWindowTitle(tr("Link inspiration"));
      chooser.resize(550, 530);
      QVBoxLayout layout(&chooser);
      auto* search = edit("inspirationSearch", &chooser);
      search->setPlaceholderText(tr("Filter by name or ID"));
      layout.addWidget(search);
      auto* list = new QListWidget;
      layout.addWidget(list);
      for (const auto& v : kind == "ref" ? refs_ : listings_) {
        auto row = v.toObject();
        if (kind == "character" && row["kind"] != "character") continue;
        const auto id = row[kind == "ref" ? "ref_id" : "id"].toString();
        auto* item = new QListWidgetItem(row[kind == "ref" ? "label" : "name"].toString(id), list);
        item->setData(Qt::UserRole, id);
        item->setToolTip(id);
      }
      connect(search, &QLineEdit::textChanged, &chooser, [list](const QString& text) {
        for (int i = 0; i < list->count(); ++i) {
          auto* item = list->item(i);
          item->setHidden(!(item->text() + " " + item->toolTip()).contains(text, Qt::CaseInsensitive));
        }
      });
      auto* buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
      layout.addWidget(buttons);
      connect(buttons, &QDialogButtonBox::accepted, &chooser, &QDialog::accept);
      connect(buttons, &QDialogButtonBox::rejected, &chooser, &QDialog::reject);
      connect(list, &QListWidget::itemDoubleClicked, &chooser, &QDialog::accept);
      if (!chooser.exec() || !list->currentItem() || list->currentItem()->isHidden()) return;
      auto rows = this->links(links);
      rows.append(
          QJsonObject{{"kind", kind},
                      {"id", list->currentItem()->data(Qt::UserRole).toString()},
                      {"role", roles_.contains("other") ? QString("other") : roles_.at(0).toString()}});
      syncLinks(links, rows);
      links->scrollToBottom();
    });
  }
  auto* remove = new QPushButton(tr("Unlink"));
  actions->addWidget(remove);
  connect(remove, &QPushButton::clicked, links, [links] { links->removeRow(links->currentRow()); });
  if (parent != nullptr && !inspirations_) {
    auto* roles = new QPushButton(tr("Edit roles…"));
    actions->addWidget(roles);
    connect(roles, &QPushButton::clicked, this, &GameLibrary::manageRoles);
  }
  column->addWidget(links, 1);
  return links;
}

void GameLibrary::syncLinks(QTableWidget* target, QJsonArray rows) {
  target->setRowCount(0);
  for (const auto& v : rows) {
    auto link = v.toObject();
    const auto kind = link["kind"].toString();
    const int r = target->rowCount();
    add_row(target, {title(kind, link["id"].toString()), {}, link["note"].toString()});
    auto* item = target->item(r, 0);
    item->setFlags(item->flags() & ~Qt::ItemIsEditable);
    item->setData(Qt::UserRole, link);
    item->setToolTip(kind + " · " + link["id"].toString());
    auto* roles = new QComboBox;
    roles->addItems(tag_names(roles_));
    roles->setCurrentText(link["role"].toString());
    target->setCellWidget(r, 1, roles);
  }
  fitLinkRows(target);
}

QJsonArray GameLibrary::links(QTableWidget* target) const {
  QJsonArray rows;
  for (int r = 0; r < target->rowCount(); ++r) {
    auto link = target->item(r, 0)->data(Qt::UserRole).toJsonObject();
    link["role"] = static_cast<QComboBox*>(target->cellWidget(r, 1))->currentText();
    link["note"] = target->item(r, 2)->text();
    rows.append(link);
  }
  return rows;
}

void GameLibrary::editAsset(QString id, bool next) {
  QJsonObject data;
  for (const auto& v : versions_) {
    if (v.toObject()["id"] == id) data = v.toObject();
    if (next && v.toObject()["previous"] == id) {
      QMessageBox::information(this, tr("New version"),
                               tr("Select the most recent version to continue this chain."));
      return;
    }
  }
  QDialog dialog(this);
  dialog.setObjectName("assetEditor");
  dialog.setWindowTitle(next           ? tr("New version")
                        : id.isEmpty() ? tr("Add asset")
                                       : tr("Edit and review asset"));
  dialog.resize(740, 680);
  QVBoxLayout root(&dialog);
  auto* tabs = new QTabWidget;
  root.addWidget(tabs);
  auto* page = new QWidget;
  tabs->addTab(page, tr("Asset"));
  auto* form = new QFormLayout(page);
  auto* name = edit("assetName", page);
  name->setText(data["name"].toString());
  form->addRow(tr("Name"), name);
  auto* kind = new QComboBox;
  kind->addItems({"concept", "model", "rig", "animation", "other"});
  kind->setCurrentText(data["kind"].toString());
  kind->setEnabled(id.isEmpty());
  form->addRow(tr("Kind"), kind);
  auto* files = new QPlainTextEdit;
  files->setObjectName("assetPaths");
  files->setPlaceholderText(
      tr("One path per line on the datasets volume. Copies must have identical hashes."));
  if (!next) files->setPlainText(tag_names(data["paths"].toArray()).join('\n'));
  auto* browse = new QPushButton(tr("Browse…"));
  connect(browse, &QPushButton::clicked, &dialog, [files, this] {
    const auto paths = QFileDialog::getOpenFileNames(this, tr("Choose file locations"));
    if (!paths.isEmpty()) files->setPlainText(paths.join('\n'));
  });
  form->addRow(browse, files);
  if (!next && !id.isEmpty()) {
    auto* hash = plain_label(page);
    hash->setText(data["sha256"].toString());
    hash->setTextInteractionFlags(Qt::TextSelectableByMouse);
    hash->setWordWrap(true);
    form->addRow(tr("SHA-256"), hash);
  }
  auto* date =
      new QDateEdit(next || id.isEmpty() ? QDate::currentDate()
                                         : QDate::fromString(data["created"].toString(), Qt::ISODate));
  date->setCalendarPopup(true);
  date->setDisplayFormat("yyyy-MM-dd");
  form->addRow(tr("Created"), date);
  auto* state = new QComboBox;
  state->setObjectName("assetState");
  state->addItems({"draft", "approved", "locked", "rejected"});
  if (!next) state->setCurrentText(data["state"].toString());
  form->addRow(tr("State"), state);
  auto* canonical = new QCheckBox(tr("Use as the character’s canonical locked concept"));
  auto update = [=] {
    canonical->setEnabled(kind->currentText() == "concept" && state->currentText() == "locked");
    if (!canonical->isEnabled()) canonical->setChecked(false);
  };
  connect(state, &QComboBox::currentIndexChanged, &dialog, update);
  connect(kind, &QComboBox::currentIndexChanged, &dialog, update);
  update();
  canonical->setChecked(!next && data["canonical"].toBool());
  form->addRow(canonical);
  auto* notes = new QPlainTextEdit;
  notes->setPlainText(data["notes"].toString());
  form->addRow(tr("Notes"), notes);
  auto* lineage = new QWidget;
  tabs->addTab(lineage, tr("Lineage"));
  auto* column = new QVBoxLayout(lineage);
  auto* linksTable = linkEditor(lineage, column);
  syncLinks(linksTable, data["inspirations"].toArray());
  column->addWidget(new QLabel(tr("Derived from")));
  auto* parents = new QListWidget;
  column->addWidget(parents);
  for (const auto& v : versions_) {
    const auto row = v.toObject();
    const auto key = row["id"].toString();
    if (key == id || row["game_id"] != current_) continue;
    auto* item = new QListWidgetItem(title("asset", key), parents);
    item->setData(Qt::UserRole, key);
    item->setCheckState(data["parents"].toArray().contains(key) ? Qt::Checked : Qt::Unchecked);
  }
  auto* generation = new QWidget;
  tabs->addTab(generation, tr("Generation"));
  auto* genForm = new QFormLayout(generation);
  const auto gen = data["generation"].toObject();
  QMap<QString, QPlainTextEdit*> fields;
  for (const QString key : {"prompt", "negative_prompt", "seed", "model", "workflow", "tool"}) {
    auto* field = new QPlainTextEdit;
    field->setPlainText(gen[key].toVariant().toString());
    if (!key.contains("prompt")) field->setFixedHeight(46);
    fields[key] = field;
    genForm->addRow(key == "model" ? tr("Model / checkpoint") : QString(key).replace('_', ' '), field);
  }
  auto* loras = new QPlainTextEdit;
  loras->setPlaceholderText(tr("One per line, e.g. style = 0.75"));
  for (const auto& v : gen["loras"].toArray())
    loras->appendPlainText(v.toObject()["name"].toString() + " = " +
                           QString::number(v.toObject()["weight"].toDouble(), 'g', 15));
  genForm->addRow(tr("LoRAs"), loras);
  auto* history = new QListWidget;
  tabs->addTab(history, tr("State history"));
  for (const auto& v : data["history"].toArray())
    history->addItem(v.toObject()["changed_at"].toString() + "   ·   " + v.toObject()["state"].toString());
  auto* buttons = new QDialogButtonBox(QDialogButtonBox::Save | QDialogButtonBox::Cancel);
  root.addWidget(buttons);
  connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
  QJsonObject metadata;
  connect(buttons, &QDialogButtonBox::accepted, &dialog, [&] {
    if (name->text().trimmed().isEmpty() || files->toPlainText().trimmed().isEmpty()) {
      tabs->setCurrentIndex(0);
      QMessageBox::information(&dialog, tr("Asset"), tr("Enter a name and a file location."));
      return;
    }
    for (auto it = fields.begin(); it != fields.end(); ++it) metadata[it.key()] = it.value()->toPlainText();
    QJsonArray weights;
    for (const auto& line : loras->toPlainText().split('\n', Qt::SkipEmptyParts)) {
      int pos = line.lastIndexOf('=');
      bool ok = false;
      double weight = line.mid(pos + 1).toDouble(&ok);
      if (pos < 1 || !ok || !qIsFinite(weight)) {
        tabs->setCurrentWidget(generation);
        QMessageBox::warning(&dialog, tr("LoRA weight"), tr("Use name = weight on each line."));
        return;
      }
      weights.append(QJsonObject{{"name", line.left(pos).trimmed()}, {"weight", weight}});
    }
    metadata["loras"] = weights;
    dialog.accept();
  });
  if (!dialog.exec()) return;
  QJsonArray derived;
  for (int i = 0; i < parents->count(); ++i)
    if (parents->item(i)->checkState() == Qt::Checked)
      derived.append(parents->item(i)->data(Qt::UserRole).toString());
  QJsonObject asset{
      {"game_id", current_},
      {"name", name->text()},
      {"kind", kind->currentText()},
      {"paths", QJsonArray::fromStringList(files->toPlainText().split('\n', Qt::SkipEmptyParts))},
      {"created", date->date().toString(Qt::ISODate)},
      {"state", state->currentText()},
      {"canonical", canonical->isChecked()},
      {"notes", notes->toPlainText()},
      {"generation", metadata},
      {"parents", derived},
      {"inspirations", links(linksTable)},
      {"previous", next ? id : data["previous"].toString()}};
  if (!next && !id.isEmpty()) asset["id"] = id;
  write({{"op", "save-game-asset"}, {"asset", asset}});
}
}  // namespace rp::dashboard::private_catalog
