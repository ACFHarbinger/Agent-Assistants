#include "member_gallery.hpp"

#include <QBuffer>
#include <QDialog>
#include <QGraphicsPixmapItem>
#include <QGraphicsView>
#include <QHBoxLayout>
#include <QImageReader>
#include <QJsonObject>
#include <QLabel>
#include <QListWidget>
#include <QPushButton>
#include <QScreen>
#include <QShortcut>
#include <QStyle>
#include <QToolButton>
#include <QUrl>
#include <QVBoxLayout>
#include <QWheelEvent>

#include <algorithm>
#include <cmath>

namespace rp::dashboard::caption_review {
namespace {

QString image_path(const QString& bundle, const QString& file, bool thumb) {
  return QStringLiteral("/caption-review/image?bundle=") + QUrl::toPercentEncoding(bundle) +
         "&file=" + QUrl::toPercentEncoding(file) + "&size=" + (thumb ? "thumb" : "full");
}

// Keep the original pixels and zoom the view. A large zoom never allocates a scaled copy.
class Canvas final : public QGraphicsView {
 public:
  explicit Canvas(QWidget* parent) : QGraphicsView(parent) {
    setObjectName("captionReviewCanvas");
    setScene(new QGraphicsScene(this));
    setDragMode(ScrollHandDrag);
    setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    setVerticalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    setTransformationAnchor(AnchorUnderMouse);
    setAccessibleName(tr("Original image"));
    setToolTip(tr("Scroll to zoom, drag to pan, double-click for actual size or fit"));
  }

  void display(const QImage& image) {
    scene()->clear();
    if (image.isNull()) return;
    auto* item = scene()->addPixmap(QPixmap::fromImage(image));
    item->setShapeMode(QGraphicsPixmapItem::BoundingRectShape);
    scene()->setSceneRect(item->boundingRect());
    fit();
  }

  void fit() {
    fitting_ = true;
    setRenderHint(QPainter::SmoothPixmapTransform, true);
    fitInView(sceneRect(), Qt::KeepAspectRatio);
  }

  void actual() { zoom_to(1.0 / devicePixelRatioF()); }
  void zoom(double factor) { zoom_to(transform().m11() * factor); }

 protected:
  void wheelEvent(QWheelEvent* event) override {
    const auto delta = event->pixelDelta().y() ? event->pixelDelta().y() : event->angleDelta().y();
    zoom(std::pow(1.25, delta / 120.0));
    event->accept();
  }
  void mouseDoubleClickEvent(QMouseEvent*) override {
    if (fitting_) actual();
    else fit();
  }
  void resizeEvent(QResizeEvent* event) override {
    QGraphicsView::resizeEvent(event);
    if (fitting_) fit();
  }

 private:
  void zoom_to(double amount) {
    fitting_ = false;
    const auto ratio = std::clamp(amount * devicePixelRatioF(), 0.01, 32.0);
    setRenderHint(QPainter::SmoothPixmapTransform, ratio < 1.0);
    setTransform(QTransform::fromScale(ratio / devicePixelRatioF(), ratio / devicePixelRatioF()));
  }
  bool fitting_ = true;
};

class Lightbox final : public QDialog {
 public:
  Lightbox(MemberGallery* parent, const QStringList& files, int row)
      : QDialog(parent), files_(files), row_(row) {
    setObjectName("captionReviewLightbox");
    setWindowTitle(tr("Image inspection"));
    setAttribute(Qt::WA_DeleteOnClose);
    resize(QSize(1160, 860).boundedTo(screen()->availableGeometry().size() * 0.9));
    auto* layout = new QVBoxLayout(this);
    auto* header = new QHBoxLayout;
    layout->addLayout(header);
    auto* previous = button(header, tr("Previous"), "Previous");
    name_ = new QLabel(this);
    name_->setObjectName("captionReviewFilename");
    name_->setTextFormat(Qt::PlainText);
    name_->setAlignment(Qt::AlignCenter);
    name_->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
    header->addWidget(name_, 1);
    auto* next = button(header, tr("Next"), "Next");
    previous->setEnabled(files_.size() > 1);
    next->setEnabled(files_.size() > 1);
    connect(previous, &QPushButton::clicked, this, [this] { step(-1); });
    connect(next, &QPushButton::clicked, this, [this] { step(1); });
    canvas_ = new Canvas(this);
    layout->addWidget(canvas_, 1);
    info_ = new QLabel(this);
    info_->setTextFormat(Qt::PlainText);
    info_->setAlignment(Qt::AlignCenter);
    info_->setWordWrap(true);
    layout->addWidget(info_);
    auto* tools = new QHBoxLayout;
    layout->addLayout(tools);
    auto* smaller = button(tools, tr("Zoom out"), "ZoomOut");
    auto* larger = button(tools, tr("Zoom in"), "ZoomIn");
    connect(smaller, &QPushButton::clicked, this, [this] { canvas_->zoom(0.8); });
    connect(larger, &QPushButton::clicked, this, [this] { canvas_->zoom(1.25); });
    connect(button(tools, tr("100%"), "Actual"), &QPushButton::clicked, canvas_, &Canvas::actual);
    connect(button(tools, tr("Fit"), "Fit"), &QPushButton::clicked, canvas_, &Canvas::fit);
    tools->addStretch();
    auto* edit = button(tools, tr("Edit image caption"), "Override");
    connect(edit, &QPushButton::clicked, this, [this, parent] {
      const QString file = files_[row_];
      accept();
      emit parent->override_requested(file);
    });
    connect(button(tools, tr("Close"), "Close"), &QPushButton::clicked, this, &QDialog::reject);
    new QShortcut(Qt::Key_Left, this, previous, &QPushButton::click);
    new QShortcut(Qt::Key_Right, this, next, &QPushButton::click);
    new QShortcut(Qt::Key_Minus, this, smaller, &QPushButton::click);
    new QShortcut(Qt::Key_Plus, this, larger, &QPushButton::click);
  }

  std::function<void(int)> selected;
  std::function<void(int)> fetch;

  void step(int delta) {
    row_ = (row_ + delta + files_.size()) % files_.size();
    canvas_->display({});
    info_->setText(tr("Loading original image…"));
    name_->setText(tr("%1 / %2  ·  %3").arg(row_ + 1).arg(files_.size()).arg(files_[row_]));
    name_->setToolTip(files_[row_]);
    selected(row_);
    if (!loading_) {
      loading_ = true;
      fetch(row_);
    }
  }

  void display(int row, const QImage& image, const QString& error) {
    if (!isVisible()) return;
    // Coalesce rapid navigation to one in-flight original and the latest requested row.
    if (row != row_) {
      fetch(row_);
      return;
    }
    loading_ = false;
    canvas_->display(image);
    info_->setText(image.isNull() ? error :
                   tr("%1 × %2 pixels · Scroll to zoom, drag to pan")
                       .arg(image.width()).arg(image.height()));
  }

 private:
  QPushButton* button(QHBoxLayout* bar, const QString& title, const QString& suffix) {
    auto* b = new QPushButton(title, this);
    b->setObjectName("captionReview" + suffix);
    b->setAutoDefault(false);
    bar->addWidget(b);
    return b;
  }

  const QStringList files_;
  int row_;
  bool loading_ = false;
  QLabel* name_;
  QLabel* info_;
  Canvas* canvas_;
};

}  // namespace

MemberGallery::MemberGallery(QWidget* parent) : QWidget(parent) {
  decoders_.setMaxThreadCount(2);
  auto* layout = new QVBoxLayout(this);
  layout->setContentsMargins(0, 0, 0, 0);
  expand_ = new QToolButton(this);
  expand_->setObjectName("captionReviewExpand");
  expand_->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
  expand_->setCheckable(true);
  layout->addWidget(expand_);
  grid_ = new QListWidget(this);
  grid_->setObjectName("captionReviewGrid");
  grid_->setAccessibleName(tr("Group images"));
  grid_->setViewMode(QListView::IconMode);
  grid_->setMovement(QListView::Static);
  grid_->setResizeMode(QListView::Adjust);
  grid_->setUniformItemSizes(true);
  grid_->setIconSize(QSize(116, 94));
  grid_->setGridSize(QSize(130, 124));
  grid_->setMinimumHeight(135);
  grid_->setTextElideMode(Qt::ElideMiddle);
  grid_->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
  layout->addWidget(grid_, 1);
  connect(expand_, &QToolButton::toggled, this, [this](bool open) {
    expand_->setArrowType(open ? Qt::DownArrow : Qt::RightArrow);
    grid_->setVisible(open);
    setSizePolicy(QSizePolicy::Expanding, open ? QSizePolicy::Expanding : QSizePolicy::Fixed);
  });
  expand_->setChecked(true);
  show_group({}, {});
  connect(grid_, &QListWidget::itemClicked, this, [this](QListWidgetItem* item) {
    inspect(grid_->row(item));
  });
  new QShortcut(Qt::Key_Return, grid_, [this] { inspect(grid_->currentRow()); },
                Qt::WidgetShortcut);
}

void MemberGallery::set_api_client(ApiClient* client) {
  api_.use(client);
  clear_cache();
}

void MemberGallery::clear_cache() {
  if (viewer_) viewer_->reject();
  ++generation_;
  cache_.clear();
  queue_.clear();
  waiting_.clear();
}

void MemberGallery::show_group(const QString& bundle, const QStringList& files) {
  if (viewer_ && (bundle_ != bundle || files_ != files)) viewer_->reject();
  bundle_ = bundle;
  files_ = files;
  expand_->setText(tr("Inspect images (%1)").arg(files.size()));
  expand_->setEnabled(!files.isEmpty());
  grid_->clear();
  for (const auto& file : files) {
    auto* item = new QListWidgetItem(file, grid_);
    // Reserve the entire cell before the asynchronous icon arrives.
    item->setSizeHint(grid_->gridSize());
    item->setToolTip(file);
    load_lead(bundle, file, grid_, grid_->row(item));
  }
}

void MemberGallery::load_lead(const QString& bundle, const QString& file, QListWidget* list, int row) {
  auto* item = list->item(row);
  if (!item) return;
  const auto path = image_path(bundle, file, true);
  if (const auto* icon = cache_.object(path)) {
    item->setIcon(*icon);
    return;
  }
  // Persistent indices turn invalid when a filter, save or group switch rebuilds the list.
  if (!waiting_.contains(path)) {
    if (list == grid_) queue_.prepend(path);
    else queue_.enqueue(path);
  }
  waiting_[path].append(Target{list, list->indexFromItem(item)});
  pump_thumbnails();
}

void MemberGallery::pump_thumbnails() {
  while (active_ < 4 && !queue_.isEmpty()) {
    const QString path = queue_.dequeue();
    const auto& targets = waiting_[path];
    if (std::none_of(targets.begin(), targets.end(), [](const Target& t) {
          return t.list && t.index.isValid();
        })) {
      waiting_.remove(path);
      continue;
    }
    ++active_;
    request(path, true, [this, path, generation = generation_](const QImage& image, const QString& error) {
      --active_;
      if (generation == generation_) {
        const auto icon = image.isNull() ? style()->standardIcon(QStyle::SP_MessageBoxWarning)
                                         : QIcon(QPixmap::fromImage(image));
        if (!image.isNull()) cache_.insert(path, new QIcon(icon), 1 + image.sizeInBytes() / 1024);
        const auto recipients = waiting_.take(path);
        for (const auto& target : recipients) {
          if (!target.list || !target.index.isValid()) continue;
          if (auto* item = target.list->itemFromIndex(target.index)) {
            item->setIcon(icon);
            if (!error.isEmpty()) item->setToolTip(item->text() + "\n" + error);
          }
        }
      }
      pump_thumbnails();
    });
  }
}

void MemberGallery::request(const QString& path, bool thumbnail,
                            std::function<void(const QImage&, const QString&)> done) {
  ApiRequest req;
  req.path = path;
  req.parse_json = false;
  req.timeout_ms = 30000;
  api_.send(req, [this, thumbnail, done = std::move(done)](const ApiResponse& reply) {
    if (!reply.ok) {
      const auto json = QJsonDocument::fromJson(reply.raw_body).object();
      done({}, json.value("error").toString(reply.error));
      return;
    }
    decoders_.start([this, thumbnail, done, bytes = reply.raw_body] {
      QBuffer source;
      source.setData(bytes);
      source.open(QIODevice::ReadOnly);
      QImageReader reader(&source);
      reader.setAutoTransform(true);
      const QSize limit(240, 240);
      const QSize size = reader.size();
      if (thumbnail && size.isValid() && size.boundedTo(limit) != size) {
        reader.setScaledSize(size.scaled(limit, Qt::KeepAspectRatio).expandedTo(QSize(1, 1)));
      }
      const QImage image = reader.read();
      const QString error = image.isNull() ? reader.errorString() : QString{};
      QMetaObject::invokeMethod(this, [done, image, error] { done(image, error); }, Qt::QueuedConnection);
    });
  });
}

void MemberGallery::inspect(int row) {
  if (row < 0 || row >= files_.size()) return;
  auto* box = new Lightbox(this, files_, row);
  viewer_ = box;
  box->selected = [this](int index) {
    grid_->setCurrentRow(index);
    emit member_selected(files_[index]);
  };
  box->fetch = [this, box](int index) {
    request(image_path(bundle_, files_[index], false), false,
            [viewer = QPointer<Lightbox>(box), index](const QImage& image, const QString& error) {
              if (viewer) viewer->display(index, image, error);
            });
  };
  box->open();
  box->step(0);
}

}  // namespace rp::dashboard::caption_review
