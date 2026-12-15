#include "screens/private_catalog/library_grid.hpp"

#include <QComboBox>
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

QString chipColor(const QString& text, bool status) {
  static const QHash<QString, QString> colors = {
      {"anime", "#e91e63"}, {"manga", "#9c27b0"}, {"hentai", "#8e44ad"},
      {"character", "#d77800"}, {"fictional character", "#d77800"}, {"person", "#e91e63"},
      {"completed", "#219653"}, {"watching / reading", "#2980b9"},
      {"on hold", "#bf7000"}, {"dropped", "#c0392b"}};
  return colors.value(text.toLower(), status ? "#657779" : "#607d8b");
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
  setStyleSheet(R"(
    QWidget { background: #1e1e1e; color: #ddd; }
    QLabel { background: transparent; padding: 0; border: 0; }
    QLabel#libraryHeading { color: #00bcd4; font-weight: bold; font-size: 18px; }
    QLabel#libraryStats { color: #aaa; font-size: 12px; }
    QLineEdit, QComboBox { background: #2d2d30; border: 1px solid #444;
                           border-radius: 3px; padding: 5px; min-height: 21px; }
    QLineEdit:focus, QComboBox:focus { border-color: #00bcd4; }
    QPushButton#libraryAdd { background: qlineargradient(x1:0,y1:0,x2:0,y2:1,stop:0 #667eea,stop:1 #764ba2);
                             color: white; font-weight: bold; border-radius: 8px; padding: 10px 14px; }
    QPushButton#libraryAdd:hover { background: #775dc6; }
    QScrollArea { border: 1px solid #363636; }
    QPushButton#libraryCard, QPushButton#libraryThumbnail {
        background: transparent; padding: 0; border: 2px solid transparent; border-radius: 5px; }
    QPushButton#libraryCard:hover, QPushButton#libraryThumbnail:hover,
    QPushButton#libraryCard:focus, QPushButton#libraryThumbnail:focus,
    QPushButton#libraryCard:checked, QPushButton#libraryThumbnail:checked {
        border-color: #00bcd4; background: #183137; }
    QLabel#libraryCover { border-radius: 5px; color: #777; background: #2d2d30; }
    QLabel#libraryName { font-size: 12px; font-weight: bold; }
    QPushButton#libraryReferences { border: 1px solid #00bcd4; border-radius: 3px;
        padding: 1px 6px; color: #00cce5; font-size: 11px; font-weight: bold; background: #29292d; }
    QPushButton#libraryReferences:hover, QPushButton#libraryReferences:focus { background: #154e59; }
    QScrollBar:vertical { background: #29292d; width: 10px; }
    QScrollBar::handle:vertical { background: #00bcd4; min-height: 20px; }
    QScrollBar::add-line:vertical, QScrollBar::sub-line:vertical { height: 0; }
    QMenu::item:selected, QComboBox QAbstractItemView { selection-background-color: #006579; }
    QMenu::item:selected { background: #006579; }
  )");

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
    auto* heading = new QLabel(kind_ == "source" ? tr("Sources") : tr("Characters"), this);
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
    connect(create, &QPushButton::clicked, this, [this] { if (add) add(); });
    toolbar->addWidget(create, 0, 3);
  }
  stats_ = new QLabel(this);
  stats_->setObjectName("libraryStats");
  root->addWidget(stats_);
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
  const bool compact = width() < 865;
  if (compact == (toolbar->itemAtPosition(1, 0) != nullptr)) return;
  toolbar->removeWidget(filters_);
  toolbar->setColumnStretch(2, compact ? 0 : 3);
  toolbar->addWidget(filters_, compact ? 1 : 0, compact ? 0 : 2, 1, compact ? 4 : 1);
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
    if (kind_ == "source") types = {"anime", "hentai", "manga", "other"};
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
  for (const auto& value : rows_) {
    const auto row = value.toObject();
    if (!images_ && ((type_->currentIndex() > 0 && row.value("type") != type_->currentData().toString()) ||
                     (status_->currentIndex() > 0 && row.value("status") != status_->currentData().toString())))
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
  stats_->setText((images_ ? tr("%1 images total · showing %2") : tr("%1 entries total · showing %2"))
                      .arg(rows_.size()).arg(filtered_.size()));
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
    if (gallery) gallery(object->property("id").toString());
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
  if (images_) return card;

  card->installEventFilter(this);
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
    chip->setStyleSheet(QString("background: %1; color: white; border-radius: 3px;"
                                "font-size: 11px; font-weight: bold;")
                            .arg(chipColor(text, QString(key) == "status")));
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
  connect(card, &QPushButton::customContextMenuRequested, card, [card, open](QPoint pos) {
    auto* menu = new QMenu(card);
    menu->setObjectName("libraryMenu");
    menu->setAttribute(Qt::WA_DeleteOnClose);
    menu->addAction(tr("View references"), card, open)->setObjectName("libraryViewReferences");
    menu->popup(card->mapToGlobal(pos));
  });
  return card;
}

}  // namespace rp::dashboard::private_catalog
