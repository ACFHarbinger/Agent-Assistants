#include <cmath>
#include "game_library.hpp"
#include "private_catalog_controls.hpp"
#include "library_viewer.hpp"
#ifdef RP_GAME_GLB_VIEWER
#include "screens/atlas/buildings/atlas_building_viewer.hpp"
#endif
#include <QDialog>
#include <QFileInfo>
#include <QMessageBox>
#include <QMouseEvent>
#include <QPainter>
#include <QPointer>
#include <QScrollArea>
#include <QTabWidget>
#include <QVBoxLayout>
#include <QWheelEvent>

namespace rp::dashboard::private_catalog {
namespace {
// One transform shared by all columns. Offsets are fractions of the fitted
// image size so different resolutions stay aligned.
class ImageStrip final : public QWidget {
 public:
  QList<QImage> frames;
  QStringList labels;
  double zoom = 1;
  QPointF offset, last;
  void paintEvent(QPaintEvent*) override {
    QPainter p(this);
    p.setRenderHint(QPainter::SmoothPixmapTransform);
    int w = width() / qMax(1, int(labels.size()));
    for (int i = 0; i < labels.size(); ++i) {
      p.save();
      const QRect column(i * w + 4, 0, w - 8, height() - 40);
      p.fillRect(column, palette().base());
      p.drawText(QRect(i * w, height() - 38, w, 38), Qt::AlignCenter,
                 fontMetrics().elidedText(labels[i], Qt::ElideMiddle, w - 10));
      p.setClipRect(column);
      if (frames[i].isNull())
        p.drawText(column, Qt::AlignCenter, tr("No image preview"));
      else {
        const auto size = QSizeF(frames[i].size()).scaled(column.size(), Qt::KeepAspectRatio) * zoom;
        QRectF target(QPointF(), size);
        target.moveCenter(column.center() + QPointF(offset.x() * size.width(), offset.y() * size.height()));
        p.drawImage(target, frames[i]);
      }
      p.restore();
    }
  }
  void wheelEvent(QWheelEvent* event) override {
    zoom = qBound(0.25, zoom * std::pow(1.2, event->angleDelta().y() / 120.0), 12.0);
    event->accept();
    update();
  }
  void mousePressEvent(QMouseEvent* e) override { last = e->position(); }
  void mouseMoveEvent(QMouseEvent* e) override {
    if (!(e->buttons() & Qt::LeftButton)) return;
    const auto delta = e->position() - last;
    last = e->position();
    offset += QPointF(delta.x() * labels.size() / width(), delta.y() / height()) / zoom;
    update();
  }
};
}  // namespace

void GameLibrary::preview(QJsonObject asset) {
  const auto path = asset["paths"].toArray().at(0).toString();
  if (asset["kind"] == "concept" ||
      QStringList{"png", "jpg", "jpeg", "webp"}.contains(QFileInfo(path).suffix().toLower())) {
    const auto id = asset["id"].toString();
    new LibraryViewer(fetch_, {{"asset:" + id, title("asset", id), {}}}, 0, this);
    return;
  }
#ifdef RP_GAME_GLB_VIEWER
  if (asset["kind"] == "model" && QFileInfo(path).isAbsolute() &&
      path.endsWith(".glb", Qt::CaseInsensitive)) {
    auto* viewer = new atlas_buildings::AtlasBuildingViewerWindow(this);
    viewer->setAttribute(Qt::WA_DeleteOnClose);
    viewer->setWindowFlag(Qt::Window);
    if (viewer->load_local_file(path.toStdString(), asset["name"].toString())) {
      viewer->show();
      return;
    }
    viewer->deleteLater();
  }
#endif
  QMessageBox::information(this, tr("Asset"), tr("No preview available for this file.\n%1").arg(path));
}

void GameLibrary::compare() {
  const auto selected = assets_->selectionModel()->selectedRows();
  QStringList keys, labels, automatic;
  for (const auto& index : selected) {
    auto row = assets_->item(index.row(), 0)->data(Qt::UserRole).toJsonObject();
    auto id = row["id"].toString();
    keys << "asset:" + id;
    labels << title("asset", id);
    for (const auto& v : row["inspirations"].toArray()) {
      auto link = v.toObject();
      if (link["kind"] == "ref" && !automatic.contains(link["id"].toString()))
        automatic << link["id"].toString();
    }
  }
  if (selected.size() > 4 || selected.isEmpty() || keys.size() + automatic.size() < 2) {
    QMessageBox::information(this, tr("Compare"),
                             tr("Select two to four versions or one asset with linked images."));
    return;
  }
  for (const auto& key : automatic) {
    keys << key;
    labels << tr("Reference · %1").arg(title("ref", key));
  }
  auto* dialog = new QDialog(this);
  dialog->setObjectName("assetCompare");
  dialog->setAttribute(Qt::WA_DeleteOnClose);
  dialog->setWindowTitle(tr("Compare assets"));
  dialog->resize(1360, 780);
  auto* layout = new QVBoxLayout(dialog);
  auto* bar = new QHBoxLayout;
  bar->addWidget(
      new QLabel(tr("Scroll to zoom · Drag to pan all images · %1 linked references").arg(automatic.size())),
      1);
  auto* reset = new QPushButton(tr("Fit all"));
  bar->addWidget(reset);
  layout->addLayout(bar);
  auto* scroll = new QScrollArea;
  scroll->setWidgetResizable(true);
  auto* strip = new ImageStrip;
  strip->labels = labels;
  strip->setObjectName("compareStrip");
  strip->frames.resize(keys.size());
  strip->setMinimumWidth(270 * keys.size());
  strip->setCursor(Qt::OpenHandCursor);
  scroll->setWidget(strip);
  layout->addWidget(scroll);
  connect(reset, &QPushButton::clicked, strip, [strip] {
    strip->zoom = 1;
    strip->offset = {};
    strip->update();
  });
  dialog->open();
  for (int i = 0; i < keys.size(); ++i)
    fetch_("preview", {{"ref_id", keys[i]}},
           [panel = QPointer<ImageStrip>(strip), i](const ApiResponse& result) {
             if (!panel || !result.ok) return;
             panel->frames[i] = preview_image(result.raw_body, {1800, 1800});
             if (!panel->frames[i].isNull())
               panel->setProperty("loadedImages", panel->property("loadedImages").toInt() + 1);
             panel->update();
           });
}

void GameLibrary::addLinks(QTreeWidgetItem* parent, const QJsonObject& row) {
  for (const auto& value : row["inspirations"].toArray()) {
    const auto link = value.toObject();
    const auto kind = link["kind"].toString(), id = link["id"].toString();
    auto* node =
        new QTreeWidgetItem(parent, {title(kind, id), link["role"].toString(), link["note"].toString()});
    node->setData(0, Qt::UserRole, kind);
    node->setData(1, Qt::UserRole, id);
  }
}

void GameLibrary::openNode(QTreeWidgetItem* item) {
  const auto kind = item->data(0, Qt::UserRole).toString();
  const auto id = item->data(1, Qt::UserRole).toString();
  if (kind == "character") openCharacter(id);
  if (kind == "ref") open({id}, 0);
  if (kind == "asset") editAsset(id, false);
  if (kind == "game") details_->setCurrentIndex(0);
}

void GameLibrary::refreshAssets() {
  tree_->clear();
  assets_->setRowCount(0);
  auto* root = new QTreeWidgetItem(tree_, {name_->text(), tr("Character")});
  root->setData(0, Qt::UserRole, "game");
  for (const auto& v : characters_)
    if (v.toObject()["id"] == current_) addLinks(root, v.toObject());
  for (const auto& v : versions_) {
    const auto row = v.toObject();
    if (row["game_id"] != current_) continue;
    const auto id = row["id"].toString();
    const auto state = row["canonical"].toBool() ? tr("★ Canonical") : row["state"].toString();
    int r = assets_->rowCount();
    add_row(assets_, {row["name"].toString(), row["kind"].toString(),
                      QString("v%1").arg(row["version"].toInt()), state, row["created"].toString()});
    assets_->item(r, 0)->setData(Qt::UserRole, row);
    assets_->item(r, 0)->setToolTip(tag_names(row["paths"].toArray()).join('\n'));
    if (id == selectedAsset_) assets_->selectRow(r);
    auto* node = new QTreeWidgetItem(root, {title("asset", id), row["kind"].toString(), state});
    node->setData(0, Qt::UserRole, "asset");
    node->setData(1, Qt::UserRole, id);
    auto dependency = [&](QString key, QString label) {
      if (key.isEmpty()) return;
      auto* child = new QTreeWidgetItem(node, {title("asset", key), label});
      child->setData(0, Qt::UserRole, "asset");
      child->setData(1, Qt::UserRole, key);
    };
    dependency(row["previous"].toString(), tr("Previous version"));
    for (const auto& parent : row["parents"].toArray()) dependency(parent.toString(), tr("Derived from"));
    addLinks(node, row);
  }
  tree_->expandAll();
  tree_->resizeColumnToContents(1);
  summary_->setText(
      tr("%1 · %2 versions · Ctrl-click to compare").arg(name_->text()).arg(assets_->rowCount()));
}
}  // namespace rp::dashboard::private_catalog
