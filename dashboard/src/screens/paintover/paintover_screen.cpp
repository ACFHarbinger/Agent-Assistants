#include "paintover_screen.hpp"

#include "paintover_canvas.hpp"

#include <QFile>
#include <QHBoxLayout>
#include <QImage>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QPushButton>
#include <QSpinBox>
#include <QVBoxLayout>

#if defined(RP_DASHBOARD_HAS_API_CLIENT) && RP_DASHBOARD_HAS_API_CLIENT
#include "net/api_client.hpp"
#endif

namespace rp::dashboard::paintover {

PaintoverWidget::PaintoverWidget(QWidget* parent) : QWidget(parent) { build_ui(); }

void PaintoverWidget::build_ui() {
  auto* layout = new QVBoxLayout(this);
  auto* intro = new QLabel(
      "Cross paints every layer over the still. Save and reload keep those layers. "
      "Measure reports coverage only. Inpaint, heal, and auto-fix are refused.",
      this);
  intro->setWordWrap(true);
  intro->setObjectName(QStringLiteral("paintoverIntro"));
  layout->addWidget(intro);

  auto* paths = new QHBoxLayout();
  still_edit_ = new QLineEdit(this);
  still_edit_->setObjectName(QStringLiteral("paintoverStillPath"));
  still_edit_->setPlaceholderText("Still PNG");
  auto* open_btn = new QPushButton("Open still", this);
  open_btn->setObjectName(QStringLiteral("paintoverOpenStill"));
  paths->addWidget(still_edit_);
  paths->addWidget(open_btn);
  layout->addLayout(paths);

  auto* tools = new QHBoxLayout();
  brush_spin_ = new QSpinBox(this);
  brush_spin_->setObjectName(QStringLiteral("paintoverBrush"));
  brush_spin_->setRange(0, 32);
  brush_spin_->setValue(1);
  auto* paint_btn = new QPushButton("Paint", this);
  paint_btn->setObjectName(QStringLiteral("paintoverPaint"));
  auto* erase_btn = new QPushButton("Erase", this);
  erase_btn->setObjectName(QStringLiteral("paintoverErase"));
  auto* add_layer_btn = new QPushButton("Add layer", this);
  add_layer_btn->setObjectName(QStringLiteral("paintoverAddLayer"));
  tools->addWidget(new QLabel("Brush", this));
  tools->addWidget(brush_spin_);
  tools->addWidget(paint_btn);
  tools->addWidget(erase_btn);
  tools->addWidget(add_layer_btn);
  tools->addStretch();
  layout->addLayout(tools);

  auto* body = new QHBoxLayout();
  canvas_ = new PaintoverCanvas(this);
  layers_list_ = new QListWidget(this);
  layers_list_->setObjectName(QStringLiteral("paintoverLayers"));
  layers_list_->setFixedWidth(160);
  body->addWidget(canvas_, 1);
  body->addWidget(layers_list_);
  layout->addLayout(body, 1);

  auto* save_row = new QHBoxLayout();
  save_edit_ = new QLineEdit(this);
  save_edit_->setObjectName(QStringLiteral("paintoverSavePath"));
  save_edit_->setPlaceholderText("Save hand-painted layers JSON");
  auto* save_btn = new QPushButton("Save layers", this);
  save_btn->setObjectName(QStringLiteral("paintoverSave"));
  auto* reload_btn = new QPushButton("Reload layers", this);
  reload_btn->setObjectName(QStringLiteral("paintoverReload"));
  auto* measure_btn = new QPushButton("Measure", this);
  measure_btn->setObjectName(QStringLiteral("paintoverMeasure"));
  auto_fix_btn_ = new QPushButton("Auto-fix", this);
  auto_fix_btn_->setObjectName(QStringLiteral("paintoverAutoFix"));
  save_row->addWidget(save_edit_);
  save_row->addWidget(save_btn);
  save_row->addWidget(reload_btn);
  save_row->addWidget(measure_btn);
  save_row->addWidget(auto_fix_btn_);
  layout->addLayout(save_row);

  measure_label_ = new QLabel(this);
  measure_label_->setObjectName(QStringLiteral("paintoverMeasureText"));
  measure_label_->setWordWrap(true);
  status_label_ = new QLabel(this);
  status_label_->setObjectName(QStringLiteral("paintoverStatus"));
  layout->addWidget(measure_label_);
  layout->addWidget(status_label_);

  connect(open_btn, &QPushButton::clicked, this, [this] {
    if (!open_still_file(still_edit_->text())) {
      status_label_->setText("Need a still image Cross chose.");
    }
  });
  connect(brush_spin_, &QSpinBox::valueChanged, this,
          [this](int v) { canvas_->set_brush_radius(v); });
  connect(paint_btn, &QPushButton::clicked, this, [this] { canvas_->set_erase(false); });
  connect(erase_btn, &QPushButton::clicked, this, [this] { canvas_->set_erase(true); });
  connect(add_layer_btn, &QPushButton::clicked, this, [this] {
    add_layer(canvas_->doc(), "layer");
    canvas_->set_layer_index(static_cast<int>(canvas_->doc().layers.size()) - 1);
    refresh_layers();
  });
  connect(layers_list_, &QListWidget::currentRowChanged, this,
          [this](int row) { canvas_->set_layer_index(row); });
  connect(canvas_, &PaintoverCanvas::edited, this, [this] { refresh_measure(); });
  connect(save_btn, &QPushButton::clicked, this, [this] {
    QString err;
    if (!save_to(save_edit_->text(), &err)) status_label_->setText(err);
    else status_label_->setText("Saved hand-painted layers. The still was not rewritten.");
  });
  connect(reload_btn, &QPushButton::clicked, this, [this] {
    QString err;
    if (!load_from(save_edit_->text(), &err)) status_label_->setText(err);
    else status_label_->setText("Reloaded hand-painted layers.");
  });
  connect(measure_btn, &QPushButton::clicked, this, [this] { refresh_measure(); });
  connect(auto_fix_btn_, &QPushButton::clicked, this, [this] {
    QString err;
    request_auto_fix(&err);
    status_label_->setText(err);
  });
}

void PaintoverWidget::set_api(ApiClient* api) { api_ = api; }

bool PaintoverWidget::open_still_file(const QString& path) {
  const QImage still(path);
  if (still.isNull()) return false;
  still_edit_->setText(path);
  open_still_image(still, path);
  return true;
}

void PaintoverWidget::open_still_image(const QImage& still, const QString& path) {
  canvas_->set_still(still);
  canvas_->doc().still = path.toStdString();
  canvas_->doc().painted_by = kPaintedByCross;
  refresh_layers();
  refresh_measure();
#if defined(RP_DASHBOARD_HAS_API_CLIENT) && RP_DASHBOARD_HAS_API_CLIENT
  if (api_ && !path.isEmpty()) {
    QJsonObject body;
    body.insert(QStringLiteral("name"), QStringLiteral("hand"));
    body.insert(QStringLiteral("still"), path);
    body.insert(QStringLiteral("width"), still.width());
    body.insert(QStringLiteral("height"), still.height());
    api_->post_json("/paintover/open", body, [this](const ApiResponse& resp) {
      if (!resp.ok) status_label_->setText("Control open failed: " + resp.error);
    });
  }
#endif
}

bool PaintoverWidget::save_to(const QString& path, QString* error) {
  if (path.isEmpty()) {
    if (error) *error = "Save path is empty.";
    return false;
  }
  PaintDoc doc = canvas_->doc();
  doc.painted_by = kPaintedByCross;
  const std::string json = dump_doc(doc);
  QFile file(path);
  if (!file.open(QFile::WriteOnly | QFile::Truncate)) {
    if (error) *error = "Could not write " + path;
    return false;
  }
  file.write(QByteArray::fromStdString(json));
  file.close();
#if defined(RP_DASHBOARD_HAS_API_CLIENT) && RP_DASHBOARD_HAS_API_CLIENT
  if (api_) {
    const QJsonObject obj = QJsonDocument::fromJson(QByteArray::fromStdString(json)).object();
    api_->post_json("/paintover/save", obj, [this](const ApiResponse& resp) {
      if (!resp.ok) status_label_->setText("Control save failed: " + resp.error);
    });
  }
#endif
  return true;
}

bool PaintoverWidget::load_from(const QString& path, QString* error) {
  QFile file(path);
  if (!file.open(QFile::ReadOnly)) {
    if (error) *error = "Could not read " + path;
    return false;
  }
  PaintDoc doc;
  std::string parse_error;
  if (!parse_doc(file.readAll().toStdString(), doc, &parse_error)) {
    if (error) *error = QString::fromStdString(parse_error);
    return false;
  }
  canvas_->set_doc(doc);
  if (!doc.still.empty()) {
    const QImage still(QString::fromStdString(doc.still));
    if (!still.isNull()) canvas_->set_still(still);
    canvas_->set_doc(doc);
    still_edit_->setText(QString::fromStdString(doc.still));
  }
  refresh_layers();
  refresh_measure();
  return true;
}

bool PaintoverWidget::request_auto_fix(QString* error) {
  const QString message =
      QStringLiteral("refused auto-fix: Cross paints the fix; agents never inpaint, heal, or rewrite the still");
  if (error) *error = message;
#if defined(RP_DASHBOARD_HAS_API_CLIENT) && RP_DASHBOARD_HAS_API_CLIENT
  if (api_) {
    api_->post_json("/paintover/auto-fix", QJsonObject{}, [this, message](const ApiResponse& resp) {
      status_label_->setText(resp.ok ? message : (QStringLiteral("refused auto-fix: ") + resp.error));
    });
  }
#endif
  return false;
}

QString PaintoverWidget::measure_text() const { return measure_label_->text(); }

const PaintDoc& PaintoverWidget::doc() const { return canvas_->doc(); }

void PaintoverWidget::refresh_layers() {
  layers_list_->clear();
  for (const Layer& layer : canvas_->doc().layers) {
    layers_list_->addItem(QString::fromStdString(layer.name.empty() ? layer.id : layer.name));
  }
  if (layers_list_->count() > 0) layers_list_->setCurrentRow(canvas_->layer_index());
}

void PaintoverWidget::refresh_measure() {
  const Measure m = measure(canvas_->doc());
  measure_label_->setText(QString::fromStdString(m.hint));
}

PaintoverScreen::PaintoverScreen(QWidget* parent) : widget_(new PaintoverWidget(parent)) {}

rp::dashboard::ScreenDescriptor PaintoverScreen::descriptor() const {
  return {"paintover", "Paintover", "Art Review",
          "Layered canvas over a still; Cross paints, agents only measure"};
}

void PaintoverScreen::attach(const rp::dashboard::ScreenContext& ctx) {
  widget_->set_api(ctx.api);
}

void PaintoverScreen::on_activated(const rp::dashboard::NavigationRequest& request) {
  const auto still = request.params.find("still");
  if (still != request.params.end()) {
    widget_->open_still_file(QString::fromStdString(still->second));
  }
}

}  // namespace rp::dashboard::paintover
