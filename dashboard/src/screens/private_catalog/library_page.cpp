#include "library_page.hpp"
#include "library_editor.hpp"
#include "library_grid.hpp"
#include "private_catalog_controls.hpp"

#include <QDialog>
#include <QHBoxLayout>
#include <QMessageBox>
#include <QSet>
#include <QSplitter>
#include <QTabWidget>
#include <QTimer>
#include <QVBoxLayout>

namespace rp::dashboard::private_catalog {

LibraryPage::LibraryPage(CatalogWorkspace::Fetch fetch, QWidget* records, QWidget* parent)
    : QStackedWidget(parent), fetch_(std::move(fetch)) {
  setObjectName("library");
  setStyleSheet(R"(
    #library, #libraryTabs::pane { background:#1f1f20; color:white; border:1px solid #39393b; }
    #libraryTabs QTabBar::tab { background:#2d2d30; color:#dedee2; padding:10px 20px; }
    #libraryTabs QTabBar::tab:selected { background:#1f1f20; color:#03c6de; border-bottom:2px solid #00bfd7; }
    #library QLineEdit, #library QPlainTextEdit, #library QComboBox {
      background:#2d2d30; border:1px solid #404043; border-radius:3px; padding:5px; color:#eee; }
    #library QSplitter::handle { background:#353538; width:3px; }
    #library QScrollBar:vertical { width:10px; background:#28282b; }
    #library QScrollBar::handle:vertical { background:#00bad2; min-height:24px; }
    #library QPushButton#libraryBack, #library QPushButton#libraryRecords {
      background:#03abc2; color:white; border-radius:4px; padding:6px 12px; font-weight:bold; }
  )");
  tabs_ = new QTabWidget(this);
  tabs_->setObjectName("libraryTabs");
  addWidget(tabs_);
  auto* manage = button(tr("Manage images"), "libraryRecords", tabs_);
  tabs_->setCornerWidget(manage);
  connect(manage, &QPushButton::clicked, this, &LibraryPage::showRecords);
  const auto thumb = [this](QLabel* label, const QString& id) { thumbnail(label, id); };
  for (const QString& kind : {QStringLiteral("source"), QStringLiteral("character")}) {
    auto* splitter = new QSplitter(Qt::Horizontal, tabs_);
    auto* grid = new LibraryGrid(kind, splitter);
    auto* editor = new LibraryEditor(kind, splitter);
    editor->setObjectName(kind + "Editor");
    splitter->addWidget(grid);
    splitter->addWidget(editor);
    splitter->setCollapsible(0, false);
    splitter->setSizes({1000, 480});
    splitter->setStretchFactor(0, 1);
    tabs_->addTab(splitter, kind == "source" ? tr("Sources") : tr("Characters"));
    const int index = sections_.size();
    sections_.append(Tab{kind, {}, grid, editor});
    grid->thumbnail = editor->thumbnail = thumb;
    grid->selected = [this, index](QString id) { choose(sections_[index], id); };
    grid->add = [this, index] { choose(sections_[index], {}); };
    grid->gallery = [this](QString id) { gallery(id); };
    editor->save = [this](QJsonObject row) { write({{"op","save-listing"},{"listing",row}}); };
    editor->remove = [this](QString id) { write({{"op","delete-listing"},{"id",id}}); };
  }
  auto wrap = [this](QWidget* content) {
    auto* page = new QWidget(this);
    auto* layout = new QVBoxLayout(page);
    auto* back = button(tr("‹  Back to listings"), "libraryBack", page);
    layout->addWidget(back, 0, Qt::AlignLeft);
    layout->addWidget(content, 1);
    connect(back, &QPushButton::clicked, this, [this] { setCurrentWidget(tabs_); });
    addWidget(page);
    return page;
  };
  records_ = wrap(records);
  images_ = new LibraryGrid("gallery", this);
  images_->thumbnail = thumb;
  images_->selected = [this](QString id) { preview(id); };
  wrap(images_);
}

void LibraryPage::saved(const QString& id) {
  savedTab_ = tabs_->currentIndex();
  sections_[savedTab_].current = id;
}

void LibraryPage::showRecords() { setCurrentWidget(records_); }

void LibraryPage::populate(const QJsonArray& listings, const QJsonArray& references) {
  references_ = references;
  listings_ = listings;
  cache_.clear();
  for (auto& tab : sections_) {
    QJsonArray rows;
    QJsonObject active;
    for (const auto& value : listings) {
      const auto item = value.toObject();
      if (item["kind"] != tab.kind) continue;
      rows.append(item);
      if (item["id"] == tab.current) active = item;
    }
    tab.grid->setRows(rows);
    if (tab.editor->dirty() && (savedTab_ < 0 || &tab != &sections_[savedTab_])) {
      tab.editor->refreshChoices(listings_, references_);
      continue;
    }
    if (active.isEmpty() && !rows.isEmpty()) active = rows.first().toObject();
    select(tab, active);
  }
  savedTab_ = -1;
}

void LibraryPage::select(Tab& tab, const QJsonObject& row) {
  tab.current = row["id"].toString();
  tab.grid->setSelected(tab.current);
  tab.editor->setEntry(row, listings_, references_);
}

void LibraryPage::choose(Tab& tab, const QString& id) {
  if (!id.isEmpty() && id == tab.current) return;
  if (tab.editor->dirty()) {
    tab.grid->setSelected(tab.current);
    auto* box = new QMessageBox(QMessageBox::Question, tr("Unsaved changes"),
        tr("Discard the changes to this listing?"), QMessageBox::Discard | QMessageBox::Cancel, this);
    box->setAttribute(Qt::WA_DeleteOnClose);
    box->setDefaultButton(QMessageBox::Cancel);
    connect(box, &QMessageBox::finished, this, [this, &tab, id](int answer) {
      if (answer != QMessageBox::Discard) return;
      select(tab, {});
      if (!id.isEmpty()) choose(tab, id);
    });
    box->open();
    return;
  }
  for (const auto& item : listings_) {
    if (item.toObject()["id"] == id) return select(tab, item.toObject());
  }
  select(tab, {});
}

void LibraryPage::gallery(const QString& id) {
  QSet<QString> linked;
  for (const auto& value : listings_) {
    if (value.toObject()["id"] != id) continue;
    for (const auto& key : value.toObject()["refs"].toArray()) linked.insert(key.toString());
    break;
  }
  QJsonArray rows;
  for (const auto& value : references_) {
    const auto ref = value.toObject();
    const auto key = ref["ref_id"].toString();
    if (linked.contains(key))
      rows.append(QJsonObject{{"id",key},{"cover",key},{"name",ref["label"]},{"tags",QJsonObject{{"Reference",ref["tags"]}}}});
  }
  images_->setRows(rows);
  setCurrentWidget(images_->parentWidget());
}

void LibraryPage::preview(const QString& id) {
  auto* dialog = new QDialog(this);
  dialog->setAttribute(Qt::WA_DeleteOnClose);
  dialog->setWindowTitle(tr("Reference preview"));
  dialog->setStyleSheet("QDialog { background: #1e1e1e; } QLabel { color: white; }");
  auto* layout = new QVBoxLayout(dialog);
  auto* label = plain_label(dialog);
  label->setObjectName("libraryPreview");
  label->setAlignment(Qt::AlignCenter);
  label->setText(tr("Loading…"));
  layout->addWidget(label);
  const QSize bounds = size() * 0.9;
  dialog->resize(bounds);
  dialog->open();
  fetch_("preview", {{"ref_id",id}}, [target = QPointer<QLabel>(label), bounds](const ApiResponse& r) {
    if (target) show_preview(target, r, bounds - QSize(28,28));
  });
}

void LibraryPage::thumbnail(QLabel* target, const QString& id) {
  target->setProperty("libraryRef", id);
  if (id.isEmpty()) return;
  pending_.enqueue({target, id});
  next();
}

// The catalog serializes reads. Keep only one full-resolution response in flight,
// skipping cards recycled while scrolling. Pixels never outlive this workspace.
void LibraryPage::next() {
  if (busy_) return;
  while (!pending_.isEmpty()) {
    const auto request = pending_.dequeue();
    const auto target = request.target;
    if (!target || target->property("libraryRef") != request.id) continue;
    if (const auto* cached = cache_.object(request.id)) {
      target->setPixmap(cached->scaled(target->size(), Qt::KeepAspectRatio, Qt::SmoothTransformation));
      continue;
    }
    busy_ = true;
    fetch_("preview", {{"ref_id",request.id}}, [this, request](const ApiResponse& r) {
      const auto image = r.ok ? preview_image(r.raw_body, {360,360}) : QImage{};
      if (!image.isNull()) {
        cache_.insert(request.id, new QPixmap(QPixmap::fromImage(image)));
        if (request.target) pending_.prepend(request);
      } else if (request.target && request.target->property("libraryRef") == request.id) {
        request.target->setText(tr("Preview unavailable"));
      }
      busy_ = false;
      QTimer::singleShot(0, this, &LibraryPage::next);
    });
    return;
  }
}
}  // namespace rp::dashboard::private_catalog
