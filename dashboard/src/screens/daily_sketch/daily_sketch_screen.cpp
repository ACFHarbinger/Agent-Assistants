#include "daily_sketch_screen.hpp"

#include <QHBoxLayout>
#include <QBuffer>
#include <QFile>
#include <QFileDialog>
#include <QJsonDocument>
#include <QListWidgetItem>
#include <QMouseEvent>
#include <QPainter>
#include <QPaintEvent>
#include <QPen>

#include "core/json/json_lite.hpp"

#if defined(RP_DASHBOARD_HAS_API_CLIENT) && RP_DASHBOARD_HAS_API_CLIENT
#include "net/api_client.hpp"
#endif

namespace rp::dashboard::daily_sketch {

DailySketchCanvas::DailySketchCanvas(QWidget* parent) : QWidget(parent) {
  setObjectName(QStringLiteral("dailySketchCanvas"));
  setMinimumSize(480, 320);
  image_ = QImage(480, 320, QImage::Format_RGB32);
  image_.fill(Qt::white);
}

QByteArray DailySketchCanvas::png_bytes() const {
  QByteArray bytes;
  QBuffer buffer(&bytes);
  buffer.open(QIODevice::WriteOnly);
  image_.save(&buffer, "PNG");
  return bytes;
}

void DailySketchCanvas::clear_canvas() {
  image_.fill(Qt::white);
  has_ink_ = false;
  update();
}

bool DailySketchCanvas::load_png(const QByteArray& png) {
  QImage loaded;
  if (!loaded.loadFromData(png, "PNG")) return false;
  image_ = loaded.convertToFormat(QImage::Format_RGB32)
               .scaled(image_.size(), Qt::KeepAspectRatio, Qt::SmoothTransformation);
  if (image_.size() != QSize(480, 320)) {
    QImage fitted(480, 320, QImage::Format_RGB32);
    fitted.fill(Qt::white);
    QPainter painter(&fitted);
    painter.drawImage((480 - image_.width()) / 2, (320 - image_.height()) / 2, image_);
    image_ = fitted;
  }
  has_ink_ = true;
  update();
  return true;
}

void DailySketchCanvas::paintEvent(QPaintEvent*) {
  QPainter painter(this);
  painter.fillRect(rect(), Qt::white);
  painter.drawImage(0, 0, image_);
}

void DailySketchCanvas::stroke_to(const QPoint& point) {
  QPainter painter(&image_);
  painter.setPen(QPen(Qt::black, 3, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
  painter.drawLine(last_, point);
  last_ = point;
  has_ink_ = true;
  update();
}

void DailySketchCanvas::mousePressEvent(QMouseEvent* event) {
  if (event->button() != Qt::LeftButton) return;
  drawing_ = true;
  last_ = event->pos();
  stroke_to(event->pos());
}

void DailySketchCanvas::mouseMoveEvent(QMouseEvent* event) {
  if (!drawing_) return;
  stroke_to(event->pos());
}

void DailySketchCanvas::mouseReleaseEvent(QMouseEvent* event) {
  if (event->button() != Qt::LeftButton) return;
  drawing_ = false;
}

DailySketchWidget::DailySketchWidget(QWidget* parent) : QWidget(parent) { build_ui(); }

void DailySketchWidget::build_ui() {
  auto* layout = new QVBoxLayout(this);
  status_strip_ = new rp::dashboard::common::ScreenStatusStrip(this);
  layout->addWidget(status_strip_);
  connect(status_strip_, &rp::dashboard::common::ScreenStatusStrip::retry_clicked, this,
          [this] { reload(); });

  notice_ = new QLabel(
      QStringLiteral("One timed prompt per day. Draw and save your own sketch. "
                     "Agents may show the prompt and the timer. They never draw or fill the gallery."),
      this);
  notice_->setObjectName(QStringLiteral("dailySketchNotice"));
  notice_->setWordWrap(true);
  layout->addWidget(notice_);

  error_label_ = new QLabel(this);
  error_label_->setObjectName(QStringLiteral("dailySketchError"));
  layout->addWidget(error_label_);

  prompt_ = new QLabel(this);
  prompt_->setObjectName(QStringLiteral("dailySketchPrompt"));
  prompt_->setWordWrap(true);
  layout->addWidget(prompt_);

  timer_ = new QLabel(QStringLiteral("Timer 10:00"), this);
  timer_->setObjectName(QStringLiteral("dailySketchTimer"));
  layout->addWidget(timer_);

  clock_ = new QTimer(this);
  clock_->setInterval(1000);
  connect(clock_, &QTimer::timeout, this, [this] { tick_timer(); });

  auto* actions = new QHBoxLayout();
  auto* start_btn = new QPushButton(QStringLiteral("Start timer"), this);
  start_btn->setObjectName(QStringLiteral("dailySketchStart"));
  connect(start_btn, &QPushButton::clicked, this, [this] { start_timer(); });
  auto* clear_btn = new QPushButton(QStringLiteral("Clear canvas"), this);
  clear_btn->setObjectName(QStringLiteral("dailySketchClear"));
  connect(clear_btn, &QPushButton::clicked, this, [this] { canvas_->clear_canvas(); });
  auto* open_btn = new QPushButton(QStringLiteral("Open PNG I drew"), this);
  open_btn->setObjectName(QStringLiteral("dailySketchOpen"));
  connect(open_btn, &QPushButton::clicked, this, [this] { open_png(); });
  save_btn_ = new QPushButton(QStringLiteral("Save my drawing"), this);
  save_btn_->setObjectName(QStringLiteral("dailySketchSave"));
  connect(save_btn_, &QPushButton::clicked, this, [this] { save_drawing(); });
  auto* reload_btn = new QPushButton(QStringLiteral("Reload"), this);
  reload_btn->setObjectName(QStringLiteral("dailySketchReload"));
  connect(reload_btn, &QPushButton::clicked, this, [this] { reload(); });
  actions->addWidget(start_btn);
  actions->addWidget(clear_btn);
  actions->addWidget(open_btn);
  actions->addWidget(save_btn_);
  actions->addWidget(reload_btn);
  actions->addStretch();
  layout->addLayout(actions);

  canvas_ = new DailySketchCanvas(this);
  layout->addWidget(canvas_);

  form_message_ = new QLabel(this);
  form_message_->setObjectName(QStringLiteral("dailySketchFormMessage"));
  layout->addWidget(form_message_);

  layout->addWidget(new QLabel(QStringLiteral("Progress gallery (saved drawings only)"), this));
  gallery_ = new QListWidget(this);
  gallery_->setObjectName(QStringLiteral("dailySketchGallery"));
  connect(gallery_, &QListWidget::itemClicked, this, [this](QListWidgetItem*) { show_gallery_item(); });
  layout->addWidget(gallery_);
}

void DailySketchWidget::set_api(ApiClient* api) { api_ = api; }

void DailySketchWidget::apply_reply(const std::string& json, const char* fail_prefix) {
  rp::dashboard::json_lite::Value root;
  if (!rp::dashboard::json_lite::parse(json, root)) {
    error_label_->setText(QString::fromUtf8(fail_prefix) + QStringLiteral(": invalid JSON"));
    return;
  }
  Store store;
  if (!parse_store(root, store)) {
    error_label_->setText(QString::fromUtf8(fail_prefix) + QStringLiteral(": unexpected shape"));
    return;
  }
  error_label_->clear();
  set_store(store);
}

void DailySketchWidget::reload() {
#if defined(RP_DASHBOARD_HAS_API_CLIENT) && RP_DASHBOARD_HAS_API_CLIENT
  if (!api_) return;
  status_strip_->set_loading(QStringLiteral("Loading today's sketch prompt…"));
  ++in_flight_;
  api_->get_json("/daily-sketch", [this](const ApiResponse& resp) {
    if (in_flight_ > 0 && --in_flight_ == 0) status_strip_->settle();
    if (!resp.ok) {
      status_strip_->set_error(resp.error.isEmpty()
                                   ? QStringLiteral("Cannot reach the control server")
                                   : resp.error);
      error_label_->setText(QStringLiteral("daily sketch failed: ") + resp.error);
      return;
    }
    apply_reply(resp.json.toJson(QJsonDocument::Compact).toStdString(), "daily sketch");
  });
#endif
}

void DailySketchWidget::save_drawing() {
  if (!canvas_->has_ink()) {
    form_message_->setText(QStringLiteral("Draw first. An empty day stays empty."));
    return;
  }
#if defined(RP_DASHBOARD_HAS_API_CLIENT) && RP_DASHBOARD_HAS_API_CLIENT
  if (!api_) return;
  const QByteArray png = canvas_->png_bytes();
  api_->post_bytes("/daily-sketch/image?drawn_by=cross", png, {}, [this](const ApiResponse& resp) {
    if (!resp.ok) {
      form_message_->setText(QStringLiteral("save failed: ") + resp.error);
      return;
    }
    form_message_->setText(QStringLiteral("Saved your drawing. Nothing was generated."));
    apply_reply(resp.json.toJson(QJsonDocument::Compact).toStdString(), "save");
  });
#endif
}

void DailySketchWidget::open_png() {
  const QString path = QFileDialog::getOpenFileName(this, QStringLiteral("Open a PNG you drew"),
                                                    QString(), QStringLiteral("PNG (*.png)"));
  if (path.isEmpty()) return;
  QFile file(path);
  if (!file.open(QIODevice::ReadOnly) || !canvas_->load_png(file.readAll())) {
    form_message_->setText(QStringLiteral("That file is not a PNG you can load."));
    return;
  }
  form_message_->setText(QStringLiteral("Loaded your PNG. Save it when you are ready."));
}

void DailySketchWidget::show_gallery_item() {
#if defined(RP_DASHBOARD_HAS_API_CLIENT) && RP_DASHBOARD_HAS_API_CLIENT
  if (!api_ || !gallery_->currentItem()) return;
  const std::string date = gallery_->currentItem()->data(Qt::UserRole).toString().toStdString();
  api_->get_bytes(QString::fromStdString(image_path(date)), [this](const ApiResponse& resp) {
    if (!resp.ok) {
      form_message_->setText(QStringLiteral("gallery image failed: ") + resp.error);
      return;
    }
    canvas_->load_png(resp.raw_body);
    form_message_->setText(QStringLiteral("Showing a drawing you saved."));
  });
#endif
}

void DailySketchWidget::start_timer() {
  remaining_ = store_.day.timer_seconds > 0 ? store_.day.timer_seconds : store_.timer_seconds;
  if (remaining_ <= 0) remaining_ = 600;
  timer_->setText(QStringLiteral("Timer ") + QString::fromStdString(format_timer(remaining_)));
  clock_->start();
}

void DailySketchWidget::tick_timer() {
  if (remaining_ > 0) --remaining_;
  timer_->setText(QStringLiteral("Timer ") + QString::fromStdString(format_timer(remaining_)));
  if (remaining_ <= 0) clock_->stop();
}

void DailySketchWidget::set_store(const Store& store) {
  store_ = store;
  loaded_ = true;
  render();
}

void DailySketchWidget::render() {
  if (!loaded_) return;
  if (!store_.notice.empty()) notice_->setText(QString::fromStdString(store_.notice));
  prompt_->setText(QStringLiteral("Today's prompt: ") + QString::fromStdString(store_.day.prompt));
  if (!clock_->isActive()) {
    remaining_ = store_.day.timer_seconds > 0 ? store_.day.timer_seconds : store_.timer_seconds;
    timer_->setText(QStringLiteral("Timer ") + QString::fromStdString(format_timer(remaining_)));
  }
  gallery_->clear();
  for (const auto& row : store_.gallery) {
    auto* item = new QListWidgetItem(
        QString::fromStdString(row.date + " — " + row.prompt), gallery_);
    item->setData(Qt::UserRole, QString::fromStdString(row.date));
  }
}

DailySketchScreen::DailySketchScreen(QWidget* parent) { widget_ = new DailySketchWidget(parent); }

rp::dashboard::ScreenDescriptor DailySketchScreen::descriptor() const {
  return {"daily_sketch", "Daily Sketch", "Command & Telemetry",
          "Timed daily prompt; Cross saves his own drawing; gallery shows only saved sketches"};
}

void DailySketchScreen::attach(const rp::dashboard::ScreenContext& ctx) {
  ctx_ = ctx;
  widget_->set_api(ctx.api);
}

void DailySketchScreen::on_activated(const rp::dashboard::NavigationRequest&) { widget_->reload(); }

}  // namespace rp::dashboard::daily_sketch
