#include "screens/private_catalog/library_grid.hpp"

#include "private_catalog_controls.hpp"

#include <QCheckBox>
#include <QComboBox>
#include <QGraphicsOpacityEffect>
#include <QGridLayout>
#include <QLabel>
#include <QLineEdit>
#include <QMenu>
#include <QMouseEvent>
#include <QPushButton>
#include <QScrollArea>
#include <QScrollBar>
#include <QSignalBlocker>
#include <QTimer>

#include <algorithm>
#include <utility>

namespace rp::dashboard::private_catalog {
namespace {

QString caption(QString text) {
  if (!text.isEmpty()) text[0] = text.at(0).toUpper();
  return text;
}

void fillFilter(QComboBox* box, const QString& all, QStringList values) {
  const QSignalBlocker block(box);
  const auto current = box->currentData();
  values.removeAll(QString());
  values.removeDuplicates();
  values.sort(Qt::CaseInsensitive);
  box->clear();
  box->addItem(all);
  for (const auto& value : values) box->addItem(caption(value), value);
  box->setCurrentIndex(std::max(0, box->findData(current)));
}

QString tagsText(const QJsonObject& row) {
  QStringList parts;
  const auto tags = row.value("tags").toObject();
  for (const auto& tag : row.value("tags").toArray()) parts.append(tag.toString());
  for (auto it = tags.begin(); it != tags.end(); ++it) {
    parts.append(it.key());
    for (const auto& value : it.value().toArray()) parts.append(value.toString());
  }
  return parts.join(' ');
}

// Characters marked Dropped stay out of the grid unless the Status filter asks for them.
// Sources use the same word as a watch status and are never hidden.
bool droppedCharacter(const QString& kind, const QJsonObject& row) {
  return kind == "character" && row.value("status").toString() == "Dropped";
}

bool matches(const QJsonObject& row, const QString& text) {
  if (text.isEmpty()) return true;
  for (const auto* key : {"name", "notes", "type", "status"})
    if (row.value(key).toString().contains(text, Qt::CaseInsensitive)) return true;
  for (const auto& entity : row.value("entities").toArray())
    if (entity.toString().contains(text, Qt::CaseInsensitive)) return true;
  return tagsText(row).contains(text, Qt::CaseInsensitive);
}

}  // namespace

LibraryGrid::LibraryGrid(QString kind, QWidget* parent)
    : QWidget(parent), kind_(std::move(kind)), images_(kind_ == "gallery") {
  setObjectName(kind_ + "Grid");
  setAttribute(Qt::WA_StyledBackground);

  auto* root = new QVBoxLayout(this);
  root->setContentsMargins(10, 10, 10, 8);
  root->setSpacing(8);
  auto* toolbar = new QGridLayout;
  toolbar->setSpacing(8);
  root->addLayout(toolbar);
  search_ = new QLineEdit(this);
  search_->setObjectName("librarySearch");
  search_->setClearButtonEnabled(true);
  search_->setDragEnabled(false);
  search_->setPlaceholderText(images_ ? tr("Search…") : kind_ == "source" ? tr("Search titles…")
                                                                         : tr("Search names…"));
  search_->setAccessibleName(search_->placeholderText());
  search_->setMinimumWidth(90);
  connect(search_, &QLineEdit::textChanged, this, &LibraryGrid::filterRows);
  if (images_) {
    toolbar->addWidget(search_, 0, 0);
  } else {
    auto* heading = new QLabel(kind_ == "source" ? tr("Sources") : kind_ == "game" ? tr("Game characters") : tr("Characters"), this);
    heading->setObjectName("libraryHeading");
    toolbar->addWidget(heading, 0, 0);
    toolbar->addWidget(search_, 0, 1);
    toolbar->setColumnStretch(1, 1);
    filters_ = new QWidget(this);
    auto* filters = new QHBoxLayout(filters_);
    filters->setContentsMargins(0, 0, 0, 0);
    auto combo = [&](const char* name, const QString& label) {
      auto* box = new QComboBox(filters_);
      box->setObjectName(name);
      box->setAccessibleName(label);
      box->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);
      filters->addWidget(box, 1);
      return box;
    };
    type_ = combo("libraryType", tr("Type"));
    status_ = combo("libraryStatus", tr("Status"));
    if (kind_ == "character") {
      role_ = combo("libraryRoleFilter", tr("Role"));
      role_->addItem(tr("All Roles"));
      for (const auto& role : characterRoles()) role_->addItem(caption(role), role);
      role_->addItem(tr("No role"), QString(""));
      connect(role_, &QComboBox::currentIndexChanged, this, &LibraryGrid::filterRows);
    }
    sort_ = combo("librarySort", tr("Sort by"));
    order_ = combo("libraryOrder", tr("Order"));
    sort_->addItem(kind_ == "source" ? tr("Sort by: Title") : tr("Sort by: Name"), "name");
    sort_->addItem(tr("Sort by: Type"), "type");
    sort_->addItem(tr("Sort by: Status"), "status");
    sort_->addItem(tr("Sort by: Tags"), "tags");
    sort_->addItem(tr("Sort by: Images"), "refs");
    order_->addItems({tr("Ascending"), tr("Descending")});
    for (auto* box : {type_, status_, sort_, order_})
      connect(box, &QComboBox::currentIndexChanged, this, &LibraryGrid::filterRows);
    toolbar->addWidget(filters_, 1, 0, 1, 4);
    auto* create = new QPushButton(tr("+ Add Entry"), this);
    create->setObjectName("libraryAdd");
    create->setProperty("role", "primary");
    connect(create, &QPushButton::clicked, this, [this] { if (add) add(); });
    toolbar->addWidget(create, 0, 3);
    if (kind_ == "source") {
      auto* import = new QPushButton(tr("Import Dir"), this);
      import->setObjectName("libraryImport");
      import->setToolTip(tr("Import new series from a video directory"));
      connect(import, &QPushButton::clicked, this, [this] { if (importDir) importDir(); });
      toolbar->addWidget(import, 0, 4);
    }
  }
  stats_ = new QLabel(this);
  stats_->setObjectName("libraryStats");
  auto* summary = new QHBoxLayout;
  summary->addWidget(stats_, 1);
  if (!images_ && kind_ != "game") {
    basedOn_ = new QCheckBox(tr("Include \"Based on\" images"), this);
    basedOn_->setObjectName("libraryBasedOnImages");
    summary->addWidget(basedOn_);
    connect(basedOn_, &QCheckBox::toggled, this, [this](bool on) { if (basedOn) basedOn(on); });
    reset_ = new QPushButton(kind_ == "source" ? tr("Clear all sources…") : tr("Clear all characters…"));
    reset_->setObjectName("libraryReset");
    reset_->setProperty("role", "danger");
    reset_->setEnabled(false);
    summary->addWidget(reset_);
    connect(reset_, &QPushButton::clicked, this, [this] {
      if (reset && !rows_.isEmpty()) reset(rows_.size());
    });
  }
  root->addLayout(summary);
  scroll_ = new QScrollArea(this);
  scroll_->setObjectName("libraryScroll");
  scroll_->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
  scroll_->setWidget(new QWidget);
  root->addWidget(scroll_, 1);
  scroll_->viewport()->installEventFilter(this);
  connect(scroll_->verticalScrollBar(), &QScrollBar::valueChanged, this, &LibraryGrid::layoutVisible);
}

void LibraryGrid::resizeEvent(QResizeEvent* event) {
  QWidget::resizeEvent(event);
  if (!filters_) return;
  auto* toolbar = static_cast<QGridLayout*>(layout()->itemAt(0)->layout());
  const bool compact = width() < 980;
  if (compact == (toolbar->itemAtPosition(1, 0) != nullptr)) return;
  toolbar->removeWidget(filters_);
  toolbar->setColumnStretch(2, compact ? 0 : 3);
  toolbar->addWidget(filters_, compact ? 1 : 0, compact ? 0 : 2, 1, compact ? 5 : 1);
}

void LibraryGrid::clearFilters() {
  const QSignalBlocker search(search_), type(type_), status(status_), role(role_);
  search_->clear();
  type_->setCurrentIndex(0);
  status_->setCurrentIndex(0);
  if (role_) role_->setCurrentIndex(0);
}

void LibraryGrid::setBasedOn(bool on) {
  if (!basedOn_) return;
  const QSignalBlocker block(basedOn_);
  basedOn_->setChecked(on);
}

void LibraryGrid::setRows(QJsonArray rows) {
  rows_ = std::move(rows);
  if (images_) {
    const QSignalBlocker block(search_);
    search_->clear();
    selectedId_.clear();
  }
  if (!images_) {
    QStringList types, statuses;
    if (reset_) reset_->setEnabled(!rows_.isEmpty());
    if (kind_ == "source") {
      for (const auto& type : sourceTypes()) types << type.toLower();
    } else if (kind_ == "character") {
      statuses = characterStatuses();
    }
    for (const auto& value : rows_) {
      const auto row = value.toObject();
      types << row.value("type").toString();
      statuses << row.value("status").toString();
    }
    fillFilter(type_, tr("All Types"), types);
    fillFilter(status_, tr("All Status"), statuses);
  }
  filterRows();
}

void LibraryGrid::filterRows() {
  const QString query = search_->text().trimmed();
  filtered_.clear();
  int hidden = 0;
  for (const auto& value : rows_) {
    const auto row = value.toObject();
    if (!images_ && ((type_->currentIndex() > 0 && row.value("type") != type_->currentData().toString()) ||
                     (status_->currentIndex() > 0 && row.value("status") != status_->currentData().toString())))
      continue;
    if (!images_ && status_->currentIndex() == 0 && droppedCharacter(kind_, row)) {
      ++hidden;
      continue;
    }
    // A row from an older catalog has no role key at all, which is also "No role".
    if (role_ && role_->currentIndex() > 0 && row.value("role").toString() != role_->currentData().toString())
      continue;
    if (matches(row, query)) filtered_.append(row);
  }
  if (!images_) {
    const QString key = sort_->currentData().toString();
    const bool desc = order_->currentIndex() == 1;
    auto compare = [&](const QJsonObject& a, const QJsonObject& b) {
      if (key == "refs") return a.value(key).toArray().size() < b.value(key).toArray().size();
      const auto field = [&](const QJsonObject& row) {
        return key == "tags" ? tagsText(row) : row.value(key).toString();
      };
      return field(a).compare(field(b), Qt::CaseInsensitive) < 0;
    };
    std::stable_sort(filtered_.begin(), filtered_.end(), [&](const auto& a, const auto& b) {
      return desc ? compare(b, a) : compare(a, b);
    });
  }
  auto stats = (images_ ? tr("%1 images total · showing %2") : tr("%1 entries total · showing %2"))
                   .arg(rows_.size()).arg(filtered_.size());
  if (hidden) stats += tr(" · %n dropped hidden (Status filter: Dropped)", nullptr, hidden);
  stats_->setText(stats);
  qDeleteAll(visible_);
  visible_.clear();
  scroll_->verticalScrollBar()->setValue(0);
  layoutVisible();
}

void LibraryGrid::setSelected(QString id) {
  selectedId_ = std::move(id);
  for (auto* card : std::as_const(visible_))
    card->setChecked(card->property("id").toString() == selectedId_);
}

bool LibraryGrid::eventFilter(QObject* object, QEvent* event) {
  if (object == scroll_->viewport()) {
    if (event->type() == QEvent::Resize || event->type() == QEvent::Show)
      QTimer::singleShot(0, this, &LibraryGrid::layoutVisible);
  } else if (event->type() == QEvent::MouseButtonDblClick &&
             static_cast<QMouseEvent*>(event)->button() == Qt::LeftButton) {
    auto* card = static_cast<QWidget*>(object);
    const auto image = card->property("cover").toString();
    const auto* cover = card->findChild<QLabel*>("libraryCover");
    const auto point = static_cast<QMouseEvent*>(event)->position().toPoint();
    if (opened && !image.isEmpty() && (images_ || (cover && cover->geometry().contains(point))))
      opened(image, card->accessibleName());
    else if (!images_ && gallery)
      gallery(card->property("id").toString());
    return true;
  }
  return QWidget::eventFilter(object, event);
}

void LibraryGrid::layoutVisible() {
  // Keep the full scroll range, but only allocate cards and request image bytes
  // for visible rows. Each label belongs to exactly one reference for its lifetime.
  auto* view = scroll_->viewport();
  if (!view->isVisible()) return;
  auto* canvas = scroll_->widget();
  const int width = images_ ? 192 : 180;
  const int height = images_ ? 152 : 228;
  const int stride = height + 10;
  const int columns = std::max(1, (view->width() - 10) / (width + 10));
  const int count = static_cast<int>(filtered_.size());
  const int lines = (count + columns - 1) / columns;
  canvas->resize(view->width(), std::max(view->height(), lines * stride + 10));
  const int top = scroll_->verticalScrollBar()->value();
  const int first = top / stride * columns;
  const int last = std::min(count, ((top + view->height()) / stride + 1) * columns);
  for (auto it = visible_.begin(); it != visible_.end();) {
    if (it.key() < first || it.key() >= last) {
      delete it.value();
      it = visible_.erase(it);
    } else {
      ++it;
    }
  }
  for (int i = first; i < last; ++i) {
    auto*& card = visible_[i];
    if (!card) card = makeCard(filtered_.at(i));
    card->setGeometry(10 + (i % columns) * (width + 10), 10 + i / columns * stride, width, height);
    card->show();
  }
}

QPushButton* LibraryGrid::makeCard(const QJsonObject& row) {
  const QString id = row.value("id").toString();
  const QString name = row.value("name").toString();
  auto* card = new QPushButton(scroll_->widget());
  card->setObjectName(images_ ? "libraryThumbnail" : "libraryCard");
  card->setProperty("id", id);
  card->setAccessibleName(name);
  card->setToolTip(name.toHtmlEscaped());
  card->setCheckable(true);
  card->setChecked(id == selectedId_);
  card->setCursor(Qt::PointingHandCursor);
  connect(card, &QPushButton::clicked, this, [this, id] {
    setSelected(id);
    if (selected) selected(id);
  });
  auto* layout = new QVBoxLayout(card);
  layout->setContentsMargins(6, 6, 6, 6);
  layout->setSpacing(4);
  auto label = [card](const QString& text) {
    auto* out = new QLabel(text, card);
    out->setTextFormat(Qt::PlainText);
    out->setAlignment(Qt::AlignCenter);
    out->setAttribute(Qt::WA_TransparentForMouseEvents);
    return out;
  };
  auto* cover = label(tr("No image"));
  cover->setObjectName("libraryCover");
  cover->setFixedSize(images_ ? QSize(180, 140) : QSize(130, 130));
  layout->addWidget(cover, 0, Qt::AlignHCenter);
  const QString ref = row.value("cover").toString();
  if (thumbnail && !ref.isEmpty()) thumbnail(cover, ref);
  card->setProperty("cover", ref);
  card->installEventFilter(this);
  if (images_) {
    const auto via = row.value("via").toString();
    if (!via.isEmpty()) {
      cover->setFixedSize(180, 118);
      auto* from = label({});
      from->setObjectName("libraryVia");
      from->setFixedSize(180, 18);
      from->setText(from->fontMetrics().elidedText(via, Qt::ElideRight, 176));
      from->setToolTip(via);
      layout->addWidget(from, 0, Qt::AlignHCenter);
      card->setToolTip((name + '\n' + via).toHtmlEscaped());
    }
    if (imageActions) {
      card->setContextMenuPolicy(Qt::CustomContextMenu);
      connect(card, &QWidget::customContextMenuRequested, card, [this, card, id](QPoint pos) {
        auto* menu = new QMenu(card);
        menu->setAttribute(Qt::WA_DeleteOnClose);
        imageActions(menu, {}, id);
        menu->popup(card->mapToGlobal(pos));
      });
    }
    return card;
  }

  if (droppedCharacter(kind_, row)) {
    auto* dim = new QGraphicsOpacityEffect(card);
    dim->setOpacity(0.5);
    card->setGraphicsEffect(dim);
    card->setProperty("dropped", true);
  }
  auto* title = label({});
  title->setObjectName("libraryName");
  title->setFixedWidth(168);
  title->setText(title->fontMetrics().elidedText(name, Qt::ElideRight, 164));
  layout->addWidget(title, 0, Qt::AlignHCenter);

  auto* chips = new QHBoxLayout;
  chips->setSpacing(4);
  for (const auto* key : {"type", "status"}) {
    const auto text = caption(row.value(key).toString());
    auto* chip = label({});
    chip->setFixedSize(82, 18);
    chip->setObjectName("libraryBadge");
    chip->setText(text.isEmpty() ? tr("Unset") : chip->fontMetrics().elidedText(text, Qt::ElideRight, 78));
    chips->addWidget(chip);
  }
  layout->addLayout(chips);

  auto open = [this, id] { if (gallery) gallery(id); };
  auto* refs = new QPushButton(tr("References (%1)").arg(row.value("refs").toArray().size()), card);
  refs->setObjectName("libraryReferences");
  refs->setProperty("id", id);
  refs->setFixedHeight(23);
  layout->addWidget(refs, 0, Qt::AlignHCenter);
  connect(refs, &QPushButton::clicked, this, open);
  card->setContextMenuPolicy(Qt::CustomContextMenu);
  connect(card, &QPushButton::customContextMenuRequested, card, [this, card, cover, ref, open, id](QPoint pos) {
    auto* menu = new QMenu(card);
    menu->setObjectName("libraryMenu");
    menu->setAttribute(Qt::WA_DeleteOnClose);
    menu->addAction(tr("View references"), card, open)->setObjectName("libraryViewReferences");
    if (imageActions && cover->geometry().contains(pos) && !ref.isEmpty() && !ref.startsWith("cover:")) {
      menu->addSeparator();
      imageActions(menu, id, ref);
    }
    if (!remove) { menu->popup(card->mapToGlobal(pos)); return; }
    menu->addSeparator();
    menu->addAction(tr("Delete entry…"), card, [this, id] {
      if (remove) remove(id);
    })->setObjectName("libraryDeleteEntry");
    menu->popup(card->mapToGlobal(pos));
  });
  return card;
}

}  // namespace rp::dashboard::private_catalog
