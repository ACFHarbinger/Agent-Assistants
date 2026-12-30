#include "stitch_repair_screen.hpp"

#include "stitch_repair_canvas.hpp"

#include <QComboBox>
#include <QFile>
#include <QHBoxLayout>
#include <QImage>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLabel>
#include <QLineEdit>
#include <QPixmap>
#include <QPushButton>
#include <QSpinBox>
#include <QVBoxLayout>

#include <algorithm>

#if defined(RP_DASHBOARD_HAS_API_CLIENT) && RP_DASHBOARD_HAS_API_CLIENT
#include "net/api_client.hpp"
#endif

namespace rp::dashboard::stitch_repair {

StitchRepairWidget::StitchRepairWidget(QWidget* parent) : QWidget(parent) { build_ui(); }

void StitchRepairWidget::build_ui() {
  auto* layout = new QVBoxLayout(this);
  auto* intro = new QLabel(
      "Cross places every seam and mask. Compare views show original, repair, swipe, blink, "
      "difference and signed residual. Measure reports length and coverage only.",
      this);
  intro->setWordWrap(true);
  intro->setObjectName(QStringLiteral("stitchRepairIntro"));
  layout->addWidget(intro);

  auto* paths = new QHBoxLayout();
  original_edit_ = new QLineEdit(this);
  original_edit_->setObjectName(QStringLiteral("stitchRepairOriginalPath"));
  original_edit_->setPlaceholderText("Original panorama PNG");
  repair_edit_ = new QLineEdit(this);
  repair_edit_->setObjectName(QStringLiteral("stitchRepairRepairPath"));
  repair_edit_->setPlaceholderText("Repair panorama PNG");
  auto* load_btn = new QPushButton("Load pair", this);
  load_btn->setObjectName(QStringLiteral("stitchRepairLoadPair"));
  paths->addWidget(original_edit_);
  paths->addWidget(repair_edit_);
  paths->addWidget(load_btn);
  layout->addLayout(paths);

  auto* tools = new QHBoxLayout();
  mode_box_ = new QComboBox(this);
  mode_box_->setObjectName(QStringLiteral("stitchRepairMode"));
  mode_box_->addItems({"Original", "Repair", "Swipe", "Blink", "Difference", "Signed residual"});
  mode_box_->setCurrentText("Swipe");
  tool_box_ = new QComboBox(this);
  tool_box_->setObjectName(QStringLiteral("stitchRepairTool"));
  tool_box_->addItems({"Seam", "Mask", "Erase"});
  brush_spin_ = new QSpinBox(this);
  brush_spin_->setRange(0, 32);
  brush_spin_->setValue(2);
  swipe_spin_ = new QSpinBox(this);
  swipe_spin_->setObjectName(QStringLiteral("stitchRepairSwipe"));
  swipe_spin_->setRange(0, 100000);
  tools->addWidget(new QLabel("View", this));
  tools->addWidget(mode_box_);
  tools->addWidget(new QLabel("Tool", this));
  tools->addWidget(tool_box_);
  tools->addWidget(new QLabel("Brush", this));
  tools->addWidget(brush_spin_);
  tools->addWidget(new QLabel("Swipe", this));
  tools->addWidget(swipe_spin_);
  tools->addStretch();
  layout->addLayout(tools);

  auto* body = new QHBoxLayout();
  canvas_ = new StitchRepairCanvas(this);
  loupe_label_ = new QLabel(this);
  loupe_label_->setObjectName(QStringLiteral("stitchRepairLoupe"));
  loupe_label_->setFixedSize(160, 160);
  loupe_label_->setAlignment(Qt::AlignCenter);
  loupe_label_->setText("Loupe");
  body->addWidget(canvas_, 1);
  body->addWidget(loupe_label_);
  layout->addLayout(body, 1);

  auto* save_row = new QHBoxLayout();
  save_edit_ = new QLineEdit(this);
  save_edit_->setObjectName(QStringLiteral("stitchRepairSavePath"));
  save_edit_->setPlaceholderText("Save hand-placed seam/mask JSON");
  auto* save_btn = new QPushButton("Save hand placement", this);
  save_btn->setObjectName(QStringLiteral("stitchRepairSave"));
  auto* open_btn = new QPushButton("Reload saved", this);
  auto* measure_btn = new QPushButton("Measure", this);
  measure_btn->setObjectName(QStringLiteral("stitchRepairMeasure"));
  save_row->addWidget(save_edit_);
  save_row->addWidget(save_btn);
  save_row->addWidget(open_btn);
  save_row->addWidget(measure_btn);
  layout->addLayout(save_row);

  measure_label_ = new QLabel(this);
  measure_label_->setObjectName(QStringLiteral("stitchRepairMeasureText"));
  measure_label_->setWordWrap(true);
  status_label_ = new QLabel(this);
  status_label_->setObjectName(QStringLiteral("stitchRepairStatus"));
  layout->addWidget(measure_label_);
  layout->addWidget(status_label_);

  connect(load_btn, &QPushButton::clicked, this, [this] {
    if (!load_pair_files(original_edit_->text(), repair_edit_->text())) {
      status_label_->setText("Need both original and repair images.");
    }
  });
  connect(mode_box_, &QComboBox::currentIndexChanged, this, [this](int idx) {
    canvas_->set_mode(static_cast<StitchRepairCanvas::Mode>(idx));
  });
  connect(tool_box_, &QComboBox::currentIndexChanged, this, [this](int idx) {
    canvas_->set_tool(static_cast<StitchRepairCanvas::Tool>(idx));
  });
  connect(brush_spin_, &QSpinBox::valueChanged, this,
          [this](int v) { canvas_->set_brush_radius(v); });
  connect(swipe_spin_, &QSpinBox::valueChanged, this, [this](int v) { canvas_->set_swipe(v); });
  connect(canvas_, &StitchRepairCanvas::edited, this, [this] { refresh_measure(); });
  connect(canvas_, &StitchRepairCanvas::hover_pixel, this,
          [this](int x, int y) { refresh_loupe(x, y); });
  connect(save_btn, &QPushButton::clicked, this, [this] {
    QString err;
    if (!save_to(save_edit_->text(), &err)) status_label_->setText(err);
    else status_label_->setText("Saved hand-placed seam and mask.");
  });
  connect(open_btn, &QPushButton::clicked, this, [this] {
    QString err;
    if (!load_from(save_edit_->text(), &err)) status_label_->setText(err);
    else status_label_->setText("Reloaded hand-placed seam and mask.");
  });
  connect(measure_btn, &QPushButton::clicked, this, [this] { refresh_measure(); });
}

void StitchRepairWidget::set_api(ApiClient* api) { api_ = api; }

bool StitchRepairWidget::load_pair_files(const QString& original, const QString& repair) {
  const QImage a(original);
  const QImage b(repair);
  if (a.isNull() || b.isNull()) return false;
  original_edit_->setText(original);
  repair_edit_->setText(repair);
  load_pair_images(a, b);
  canvas_->doc().original = original.toStdString();
  canvas_->doc().repair = repair.toStdString();
  return true;
}

void StitchRepairWidget::load_pair_images(const QImage& original, const QImage& repair) {
  canvas_->set_pair(original, repair);
  swipe_spin_->setMaximum(std::max(0, canvas_->doc().width));
  swipe_spin_->setValue(canvas_->doc().width / 2);
  refresh_measure();
}

bool StitchRepairWidget::save_to(const QString& path, QString* error) {
  if (path.isEmpty()) {
    if (error) *error = "Save path is empty.";
    return false;
  }
  RepairDoc doc = canvas_->doc();
  doc.placed_by = kPlacedByHuman;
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
    api_->post_json("/stitch-repair/save", obj, [this](const ApiResponse& resp) {
      if (!resp.ok) status_label_->setText("Control save failed: " + resp.error);
    });
  }
#endif
  return true;
}

bool StitchRepairWidget::load_from(const QString& path, QString* error) {
  QFile file(path);
  if (!file.open(QFile::ReadOnly)) {
    if (error) *error = "Could not read " + path;
    return false;
  }
  RepairDoc doc;
  std::string parse_error;
  if (!parse_doc(file.readAll().toStdString(), doc, &parse_error)) {
    if (error) *error = QString::fromStdString(parse_error);
    return false;
  }
  canvas_->set_doc(doc);
  refresh_measure();
  return true;
}

QString StitchRepairWidget::measure_text() const { return measure_label_->text(); }

const RepairDoc& StitchRepairWidget::doc() const { return canvas_->doc(); }

void StitchRepairWidget::refresh_measure() {
  const Measure m = measure(canvas_->doc());
  measure_label_->setText(QString::fromStdString(m.hint));
}

void StitchRepairWidget::refresh_loupe(int x, int y) {
  const QImage crop = canvas_->loupe_image(x, y);
  if (crop.isNull()) return;
  loupe_label_->setPixmap(QPixmap::fromImage(crop).scaled(
      loupe_label_->size(), Qt::KeepAspectRatio, Qt::FastTransformation));
}

StitchRepairScreen::StitchRepairScreen(QWidget* parent)
    : widget_(new StitchRepairWidget(parent)) {}

rp::dashboard::ScreenDescriptor StitchRepairScreen::descriptor() const {
  return {"stitch-repair", "Stitch Repair", "Dataset & Models",
          "Hand-placed seams and masks with stitch compare views"};
}

void StitchRepairScreen::attach(const rp::dashboard::ScreenContext& ctx) {
  widget_->set_api(ctx.api);
}

void StitchRepairScreen::on_activated(const rp::dashboard::NavigationRequest& request) {
  const auto original = request.params.find("original");
  const auto repair = request.params.find("repair");
  if (original != request.params.end() && repair != request.params.end()) {
    widget_->load_pair_files(QString::fromStdString(original->second),
                             QString::fromStdString(repair->second));
  }
}

}  // namespace rp::dashboard::stitch_repair
