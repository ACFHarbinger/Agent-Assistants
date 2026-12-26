#include "game_library.hpp"
#include "library_dedup.hpp"
#include "library_tags.hpp"
#include "library_page.hpp"
#include "library_associations.hpp"
#include "library_editor.hpp"
#include "library_import.hpp"
#include "library_grid.hpp"
#include "library_viewer.hpp"
#include "private_catalog_controls.hpp"

#include <QDialog>
#include <QHBoxLayout>
#include <QMessageBox>
#include <QMenu>
#include <QSet>
#include <QSplitter>
#include <QTabWidget>
#include <QVBoxLayout>

namespace rp::dashboard::private_catalog {

LibraryPage::LibraryPage(CatalogWorkspace::Fetch fetch, QWidget* records, bool personal, QWidget* parent)
    : QStackedWidget(parent), fetch_(std::move(fetch)) {
  setObjectName("library");
  tabs_ = new QTabWidget(this);
  tabs_->setObjectName("libraryTabs");
  addWidget(tabs_);
  auto* manage = button(tr("Manage images"), "libraryRecords", tabs_);
  auto* tools = new QWidget(tabs_);
  auto* actions = new QHBoxLayout(tools);
  actions->setContentsMargins(0,0,0,0);
  auto* dedup = button(tr("Find duplicates…"), "libraryDedup", tools);
  actions->addWidget(dedup);
  actions->addWidget(manage);
  connect(dedup, &QPushButton::clicked, this, [this] { openLibraryDedup(this); });
  tabs_->setCornerWidget(tools);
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
    grid->reset = [this, index, personal](int count) { confirmReset(index, count, personal); };
    grid->importDir = [this, editor] {
      if (editor->dirty()) {
        auto* box = new QMessageBox(QMessageBox::Information, tr("Unsaved changes"),
            tr("Save or discard your source edits before importing."), QMessageBox::Ok, this);
        box->setAttribute(Qt::WA_DeleteOnClose);
        box->open();
        return;
      }
      openLibraryImport(this, listings_, [this](QJsonArray rows) {
        write({{"op", "import-listings"}, {"listings", rows}});
      });
    };
    grid->gallery = [this](QString id) { gallery(id); };
    // Display only: the cards are rebuilt and the editors are left alone.
    grid->basedOn = [this](bool on) {
      basedOn_ = on;
      for (const auto& section : sections_) {
        section.grid->setBasedOn(on);
        section.grid->setRows(rowsFor(section.kind));
      }
    };
    grid->opened = [this](QString id, QString) { view({id}, 0, this); };
    editor->openImages = [this](QStringList ids, int start) { view(ids, start, this); };
    editor->openAllImages = [this, index](QStringList ids) { showAll(index, ids); };
    grid->imageActions = [this](QMenu* menu, QString listing, QString ref) {
      imageActions(menu, listing, ref);
    };
    editor->imageActions = [this, editor](QMenu* menu, QString listing, QString ref) {
      imageActions(menu, listing, ref, editor);
    };
    editor->openImageData = [this](QByteArray data) {
      new LibraryViewer(fetch_, {LibraryViewItem{{}, tr("Cover image"), data}}, 0, this);
    };
    editor->save = [this](QJsonObject row) { write({{"op","save-listing"},{"listing",row}}); };
    editor->addEpisodes = [this](QString id, QJsonArray rows) {
      write({{"op", "add-episodes"}, {"source", id}, {"episodes", rows}});
    };
    // Only the personal catalog reads files from this machine.
    if (personal)
      editor->setImageImport([this](QString id, QStringList files) {
        write({{"op", "add-images"}, {"listing", id}, {"paths", QJsonArray::fromStringList(files)}});
      });
    grid->remove = [editor](QString id) { editor->confirmDelete(id); };
    editor->remove = [this](QString id) { write({{"op","delete-listing"},{"id",id}}); };
  }
  games_ = new GameLibrary(fetch_,tabs_);
  games_->thumbnail = thumb;
  // Game characters open the same References gallery and linked-images window as Characters.
  games_->gallery = [this](const QString& id) { gameGallery(id); };
  games_->openAllImages = [this](const QStringList& ids) { showAll(-1, ids); };
  games_->write = [this](QJsonObject data) { write(data); };
  games_->openCharacter = [this](const QString& id) {
    tabs_->setCurrentIndex(1);
    sections_[1].grid->clearFilters();
    choose(sections_[1],id);
  };
  tabs_->addTab(games_,tr("Game characters"));
  tabs_->addTab(games_->coverage(),tr("Coverage"));
  tags_ = new LibraryTags(tabs_);
  tags_->write = [this](QJsonObject request) { write(request); };
  tabs_->addTab(tags_, tr("Tags"));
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
  images_->imageActions = [this](QMenu* menu, QString, QString ref) {
    // A game character's gallery has no listing: its images are unlinked in its Inspirations.
    imageActions(menu, galleryGame_.isEmpty() ? galleryListing_ : QString{}, ref);
  };
  images_->opened = [this](QString id, QString) {
    view(galleryIds_, qMax(0, int(galleryIds_.indexOf(id))), this);
  };
  wrap(images_);
}

void LibraryPage::confirmReset(int index, int count, bool personal) {
  if (index != tabs_->currentIndex() || count <= 0) return;
  const auto kind = sections_[index].kind;
  const bool sources = kind == "source";
  auto* box = new QMessageBox(QMessageBox::Warning,
      sources ? tr("Clear all sources") : tr("Clear all characters"),
      tr("Are you sure you want to proceed?"), QMessageBox::NoButton, this);
  box->setAttribute(Qt::WA_DeleteOnClose);
  box->setObjectName("libraryResetConfirm");
  box->setTextFormat(Qt::PlainText);
  QString warning = sources
      ? tr("All %1 entries in Sources will be permanently deleted, including their episode paths, covers and links. Characters will remain.")
      : tr("All %1 entries in Characters will be permanently deleted, including their covers and links. Sources will remain.");
  warning = warning.arg(count) + tr(" This includes entries hidden by filters. Original files and reference records will remain.");
  if (sections_[index].editor->dirty())
    warning += tr("\n\nUnsaved changes in this tab will be discarded and cannot be backed up.");
  warning += personal
      ? tr("\n\nBack up and delete saves the entire encrypted catalog first. Restoring it replaces the entire catalog. Backups expire after 30 days.")
      : tr("\n\nThis synthetic catalog keeps its backup in memory only for this session.");
  box->setInformativeText(warning);
  auto* cancel = box->addButton(QMessageBox::Cancel);
  auto* backup = box->addButton(tr("Back up and delete"), QMessageBox::ActionRole);
  auto* remove = box->addButton(tr("Delete without backup"), QMessageBox::DestructiveRole);
  backup->setObjectName("libraryBackupReset");
  remove->setObjectName("libraryDeleteAll");
  remove->setProperty("role", "danger");
  box->setDefaultButton(cancel);
  box->setEscapeButton(cancel);
  connect(box, &QMessageBox::buttonClicked, this,
          [this, backup, remove, index, count, kind](QAbstractButton* chosen) {
    if ((chosen != backup && chosen != remove) || tabs_->currentIndex() != index) return;
    write({{"op", "reset-listings"}, {"kind", kind}, {"count", count}, {"backup", chosen == backup}});
  });
  box->open();
}

void LibraryPage::saved(const QString& id, const QString& deleted, const QString& resetKind) {
  if (!resetKind.isEmpty()) {
    for (int i = 0; i < sections_.size(); ++i) {
      auto& section = sections_[i];
      if (section.kind != resetKind) continue;
      savedTab_ = i;
      section.current.clear();
      section.grid->clearFilters();
      return;
    }
  }
  // A context menu can target a different card while the editor holds a draft.
  if (tabs_->currentIndex() < 0 || tabs_->currentIndex() >= sections_.size()) return;
  if (!deleted.isEmpty() && sections_[tabs_->currentIndex()].current != deleted) return;
  savedTab_ = tabs_->currentIndex();
  auto& tab = sections_[savedTab_];
  if (!id.isEmpty() && id != tab.current) tab.grid->clearFilters();
  tab.current = id;
}

void LibraryPage::populateGames(const QJsonObject& data, const QString& saved) {
  games_->populate(data,saved);
  if (!galleryGame_.isEmpty() && currentWidget() == images_->parentWidget()) gameGallery(galleryGame_);
}

void LibraryPage::showRecords() { setCurrentWidget(records_); }

void LibraryPage::populate(const QJsonArray& listings, const QJsonArray& references, QJsonObject categories) {
  for (const auto& tab : sections_) {
    for (const auto& key : tab.editor->defaultCategories())
      if (!categories.contains(key)) categories.insert(key, QJsonArray{});
  }
  tags_->populate(categories, listings);
  references_ = references;
  listings_ = listings;
  cache_.clear();
  for (auto& tab : sections_) {
    // The editor selection (including its initial fallback) stays direct-only; only the cards
    // show inherited images.
    QJsonObject active;
    for (const auto& value : listings) {
      const auto item = value.toObject();
      if (item.value("kind") != tab.kind) continue;
      if (active.isEmpty() || item.value("id") == tab.current) active = item;
    }
    tab.editor->setTagLibrary(categories);
    tab.grid->setRows(rowsFor(tab.kind));
    if ((tab.creating || tab.editor->dirty()) && (savedTab_ < 0 || &tab != &sections_[savedTab_])) {
      tab.editor->refreshChoices(listings_, references_);
      continue;
    }
    select(tab, active);
  }
  savedTab_ = -1;
  if (galleryGame_.isEmpty() && currentWidget() == images_->parentWidget()) gallery(galleryListing_);
  if (allGrid_) {
    QStringList ids = allIds_;
    if (allIndex_ >= 0) {
      ids = sections_[allIndex_].editor->linkedImages();
    } else {
      // A game character's window keeps its images, less any deleted from the catalog.
      QSet<QString> known;
      for (const auto& value : references_) known.insert(value.toObject()["ref_id"].toString());
      ids.removeIf([&known](const QString& id) { return !known.contains(id); });
    }
    refreshAll(ids);
  }
}

QJsonArray LibraryPage::rowsFor(const QString& kind) const {
  const LibraryAssociations associations(listings_);
  QJsonArray rows;
  for (const auto& value : listings_) {
    auto item = value.toObject();
    if (item.value("kind") != kind) continue;
    const auto ids = associations.refIds(kind, item.value("refs").toArray(), item.value("links").toArray(),
                                         item.value("id").toString(), basedOn_);
    item.insert("refs", QJsonArray::fromStringList(ids.values()));
    rows.append(item);
  }
  return rows;
}

void LibraryPage::select(Tab& tab, const QJsonObject& row) {
  tab.creating = false;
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
      choose(tab, id);
    });
    box->open();
    return;
  }
  if (id.isEmpty()) {
    select(tab, {});
    tab.creating = true;
    auto* splitter = static_cast<QSplitter*>(tab.editor->parentWidget());
    if (splitter->sizes().last() < 320) splitter->setSizes({qMax(320, splitter->width() - 480), 480});
    tab.editor->beginNew();
    return;
  }
  for (const auto& item : listings_) {
    if (item.toObject()["id"] == id) return select(tab, item.toObject());
  }
  select(tab, {});
}

void LibraryPage::gameGallery(const QString& id) {
  galleryGame_ = id;
  galleryListing_.clear();
  const auto linked = games_->referenceIds(id);
  QJsonArray rows;
  galleryIds_.clear();
  for (const auto& value : references_) {
    const auto ref = value.toObject();
    const auto key = ref["ref_id"].toString();
    if (!linked.contains(key)) continue;
    galleryIds_.append(key);
    rows.append(QJsonObject{{"id", key}, {"cover", key}, {"name", ref["label"]},
                            {"tags", QJsonObject{{"Reference", ref["tags"]}}}});
  }
  images_->setRows(rows);
  setCurrentWidget(images_->parentWidget());
}

void LibraryPage::gallery(const QString& id) {
  galleryGame_.clear();
  galleryListing_ = id;
  QSet<QString> linked;
  QHash<QString, QStringList> via;
  for (const auto& value : listings_) {
    const auto row = value.toObject();
    if (row["id"] != id) continue;
    const LibraryAssociations associations(listings_);
    const auto kind = row["kind"].toString();
    linked = associations.refIds(kind, row["refs"].toArray(), row["links"].toArray(), id, basedOn_);
    if (basedOn_) via = associations.via(kind, row["refs"].toArray(), row["links"].toArray(), id);
    break;
  }
  QHash<QString, QString> names;
  if (!via.isEmpty())
    for (const auto& value : listings_)
      names.insert(value.toObject()["id"].toString(), value.toObject()["name"].toString());
  QJsonArray rows;
  galleryIds_.clear();
  for (const auto& value : references_) {
    const auto ref = value.toObject();
    const auto key = ref["ref_id"].toString();
    if (!linked.remove(key)) continue;
    galleryIds_.append(key);
    QJsonObject image{{"id",key},{"cover",key},{"name",ref["label"]},{"tags",QJsonObject{{"Reference",ref["tags"]}}}};
    QStringList from;
    for (const auto& peer : via.value(key)) from << names.value(peer, peer);
    if (!from.isEmpty()) image.insert("via", tr("via %1").arg(from.join(", ")));
    rows.append(image);
  }
  images_->setRows(rows);
  setCurrentWidget(images_->parentWidget());
}

QString LibraryPage::labelFor(const QString& id) const {
  for (const auto& value : references_) {
    const auto ref = value.toObject();
    if (ref["ref_id"] == id) return ref["label"].toString(id);
  }
  for (const auto& value : listings_) {
    const auto row = value.toObject();
    if (row["cover"] == id) return row["name"].toString();
  }
  return tr("Image");
}

void LibraryPage::view(const QStringList& ids, int index, QWidget* parent) {
  if (ids.isEmpty()) return;
  QList<LibraryViewItem> items;
  for (const auto& id : ids) items.append({id, labelFor(id), {}});
  new LibraryViewer(fetch_, items, index, parent);
}

void LibraryPage::imageActions(QMenu* menu, const QString& listing, const QString& ref,
                               LibraryEditor* draft) {
  bool direct = false;
  for (const auto& value : listings_) {
    const auto row = value.toObject();
    if (row["id"] != listing) continue;
    direct = row["refs"].toArray().contains(ref) || row["cover"] == ref;
    break;
  }
  // A game character's images have no entry to unlink from here: only the catalog-wide delete.
  if (!listing.isEmpty() || draft) {
    const auto label = direct ? tr("Unlink from this entry")
                              : draft ? tr("Unlink from draft") : tr("Inherited · unlink on the original entry");
    auto* unlink = menu->addAction(label, this, [this, listing, ref, draft, direct] {
      if (direct) {
        unlinkReference(listing, ref);
      } else if (draft) {
        draft->unlinkDraftImage(ref);
        if (allGrid_) refreshAll(draft->linkedImages());
      }
    });
    unlink->setObjectName("libraryUnlinkImage");
    unlink->setEnabled(direct ? bool(unlinkReference) : draft != nullptr);
  }
  auto* host = menu->parentWidget()->window() == window() ? this : menu->parentWidget()->window();
  auto* remove = menu->addAction(tr("Delete image from all entries…"), this,
                                 [this, ref, host] { deleteReference(ref, host); });
  remove->setObjectName("libraryDeleteImage");
  remove->setEnabled(bool(deleteReference));
}

void LibraryPage::showAll(int index, const QStringList& ids) {
  auto* dialog = new QDialog(this);
  dialog->setObjectName("libraryAllImages");
  dialog->setAttribute(Qt::WA_DeleteOnClose);
  allIndex_ = index;
  dialog->resize(1040, 720);
  auto* layout = new QVBoxLayout(dialog);
  auto* grid = new LibraryGrid("gallery", dialog);
  layout->addWidget(grid);
  grid->thumbnail = [this](QLabel* label, const QString& id) { thumbnail(label, id); };
  // The viewer belongs to this window, or the window would block it.
  allGrid_ = grid;
  grid->opened = [this, dialog](QString id, QString) {
    view(allIds_, qMax(0, int(allIds_.indexOf(id))), dialog);
  };
  // Index -1 is a game character: its images are unlinked in its Inspirations, not here.
  grid->imageActions = [this, index](QMenu* menu, QString, QString ref) {
    if (index < 0) return imageActions(menu, {}, ref);
    imageActions(menu, sections_[index].current, ref, sections_[index].editor);
  };
  refreshAll(ids);
  dialog->open();
}

void LibraryPage::refreshAll(const QStringList& ids) {
  allIds_ = ids;
  allGrid_->window()->setWindowTitle(tr("Linked images (%1)").arg(ids.size()));
  QJsonArray rows;
  for (const auto& id : ids)
    rows.append(QJsonObject{{"id", id}, {"cover", id}, {"name", labelFor(id)}});
  allGrid_->setRows(rows);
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
      // One at a time: busy_ stays set until this one is decoded.
      preview_job_.start(
          [bytes = r.ok ? r.raw_body : QByteArray{}](const auto&) { return preview_image(bytes, {360,360}); },
          [this, request](const QImage& image) {
        if (request.target && !image.isNull()) {
          cache_.insert(request.id, new QPixmap(QPixmap::fromImage(image)));
          pending_.prepend(request);
        } else if (request.target && request.target->property("libraryRef") == request.id) {
          request.target->setText(tr("Preview unavailable"));
        }
        busy_ = false;
        next();
      });
    });
    return;
  }
}
}  // namespace rp::dashboard::private_catalog
