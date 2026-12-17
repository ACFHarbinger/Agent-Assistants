#pragma once

// Chart interaction and fallback contract: dashboard/CHARTS.md
#include "ui/data/run_record.hpp"
#include <QComboBox>
#include <QDialog>
#include <QInputDialog>
#include <QDir>
#include <QFileDialog>
#include <QHeaderView>
#include <QKeyEvent>
#include <QLabel>
#include <QMessageBox>
#include <QMouseEvent>
#include <QPainter>
#include <QPushButton>
#include <QScrollArea>
#include <QTableView>
#include <QVBoxLayout>
#include <algorithm>
#include <cmath>

namespace rp::dashboard::records {

class Samples : public QAbstractTableModel {
 public:
  explicit Samples(QObject* parent) : QAbstractTableModel(parent) {}
  QMap<int, double> points;
  QList<int> steps;
  void reset(const QJsonArray& rows) {
    beginResetModel();
    points.clear();
    for (auto v : rows) {
      auto pair = v.toArray();
      if (pair.size() == 2 && pair.at(0).toInt(-1) >= 0)
        points[pair.at(0).toInt()] = pair.at(1).toDouble(qQNaN());
    }
    steps = points.keys();
    endResetModel();
  }
  int rowCount(const QModelIndex& = {}) const override { return steps.size(); }
  int columnCount(const QModelIndex& = {}) const override { return 2; }
  QVariant headerData(int i, Qt::Orientation orientation, int role) const override {
    if (role != Qt::DisplayRole || orientation != Qt::Horizontal) return {};
    return i ? "Recorded value" : "Step / epoch";
  }
  QVariant data(const QModelIndex& i, int role) const override {
    if (!i.isValid() || role != Qt::DisplayRole) return {};
    const int step = steps.at(i.row());
    const double v = points.value(step);
    if (!i.column()) return step;
    return std::isfinite(v) ? QString::number(v, 'g', 17) : tr("Gap");
  }
};

class Plot : public QWidget {
 public:
  Samples* samples;
  QTableView* table;
  int zoom = 1;
  std::function<void()> activate;

  explicit Plot(QTableView* view) : samples(new Samples(view)), table(view) {
    table->setModel(samples);
    table->setSelectionBehavior(QAbstractItemView::SelectRows);
    table->setSelectionMode(QAbstractItemView::SingleSelection);
    table->horizontalHeader()->setSectionResizeMode(QHeaderView::Stretch);
    setFocusPolicy(Qt::StrongFocus);
    setMouseTracking(true);
    setAccessibleName(tr("Training curve. Left and right move one point. Enter opens samples."));
    setMinimumHeight(155);
  }
  int index() const { return table->currentIndex().row(); }
  QRectF area() const { return QRectF(rect()).adjusted(14, 14, -14, -14); }
  std::pair<int, int> range() const {
    int width = std::max(2, samples->rowCount() / zoom);
    int left = std::clamp(index() - width / 2, 0, std::max(0, samples->rowCount() - width));
    return {left, std::min(samples->rowCount(), left + width)};
  }
  void paintEvent(QPaintEvent*) override {
    QPainter p(this);
    p.fillRect(rect(), palette().base());
    p.setPen(QPen(hasFocus() ? palette().highlight() : palette().mid(), 2));
    p.drawRect(rect().adjusted(1, 1, -2, -2));
    auto [first, end] = range();
    double lo = qInf(), hi = -qInf();
    int cadence = INT_MAX;
    const auto& steps = samples->steps;
    for (int i = first; i < end; ++i) {
      const auto v = samples->points.value(steps[i]);
      if (std::isfinite(v)) { lo = std::min(lo, v); hi = std::max(hi, v); }
      if (i > first) cadence = std::min(cadence, steps[i] - steps[i-1]);
    }
    p.setPen(palette().text().color());
    if (hi < lo) {
      p.drawText(rect(), Qt::AlignCenter, tr("No recorded values"));
      return;
    }
    const QRectF box = area();
    QPointF previous;
    bool valid = false;
    for (int i = first; i < end; ++i) {
      const auto v = samples->points.value(steps[i]);
      if (!std::isfinite(v)) { valid = false; continue; }
      const double x = box.left() + box.width() * (steps[i] - steps[first]) / std::max(1, steps[end-1] - steps[first]);
      const double y = lo == hi ? box.center().y() : box.bottom() - box.height() * (v - lo) / (hi - lo);
      const QPointF point(x, y);
      p.setPen(QPen(palette().text(), 2));
      if (valid && steps[i] - steps[i-1] <= cadence * 1.5) p.drawLine(previous, point);
      p.drawPoint(point);
      if (i == index()) {
        p.setPen(QPen(palette().highlight(), 2, Qt::DashLine));
        p.drawLine(QPointF(x, box.top()), QPointF(x, box.bottom()));
        p.drawEllipse(point, 5, 5);
      }
      previous = point;
      valid = true;
    }
  }
  void keyPressEvent(QKeyEvent* e) override {
    if (!samples->rowCount()) return;
    switch (e->key()) {
      case Qt::Key_Return: case Qt::Key_Enter: activate(); break;
      case Qt::Key_Home: table->selectRow(0); break;
      case Qt::Key_End: table->selectRow(samples->rowCount()-1); break;
      case Qt::Key_Left: table->selectRow(std::max(0, index()-1)); break;
      case Qt::Key_Right: table->selectRow(std::min(samples->rowCount()-1, index()+1)); break;
      default: QWidget::keyPressEvent(e);
    }
  }
  void mouseMoveEvent(QMouseEvent* e) override {
    const auto [first, end] = range();
    const auto& steps = samples->steps;
    if (first >= end) return;
    const double t = std::clamp((e->position().x() - area().left()) / area().width(), 0., 1.);
    const double step = steps[first] + t * (steps[end-1] - steps[first]);
    int i = std::lower_bound(steps.begin()+first, steps.begin()+end, step) - steps.begin();
    if (i > first && (i == end || step - steps[i-1] < steps[i] - step)) --i;
    table->selectRow(i);
  }
  void mousePressEvent(QMouseEvent* e) override {
    if (e->button() == Qt::LeftButton) { mouseMoveEvent(e); activate(); }
  }
};

inline void show_adapter(QWidget* parent, const QString& model) {
  const auto file = QFileDialog::getOpenFileName(parent, "Read adapter header", {}, "Adapters (*.safetensors)");
  if (file.isEmpty()) return;
  QFile input(file);
  QMessageBox box(parent);
  box.setWindowTitle("Adapter metadata");
  box.setTextFormat(Qt::PlainText);
  box.setText(adapter_card(input, model));
  box.exec();
}

inline void show_record(QWidget* parent, QJsonObject data, QString source = {}, QString root = {}) {
  const auto record = project(data, source);
  auto* dialog = new QDialog(parent);
  dialog->setAttribute(Qt::WA_DeleteOnClose);
  dialog->setWindowTitle("Run details · " + record.id);
  dialog->resize(760, 650);
  auto* column = new QVBoxLayout(dialog);
  auto* config = new QLabel(dialog);
  config->setWordWrap(true);
  config->setTextFormat(Qt::PlainText);
  config->setTextInteractionFlags(Qt::TextSelectableByMouse | Qt::TextSelectableByKeyboard);
  config->setText(record.summary());
  column->addWidget(config);
  auto* adapter = new QPushButton("Read adapter header…", dialog);
  QObject::connect(adapter, &QPushButton::clicked, dialog, [dialog, record] { show_adapter(dialog, record.model); });
  column->addWidget(adapter);
  const auto curves = series(data);
  auto* row = new QHBoxLayout();
  auto* metric = new QComboBox(dialog);
  metric->setAccessibleName("Metric");
  metric->addItems(curves.keys());
  auto* scale = new QComboBox(dialog);
  scale->setAccessibleName("Chart zoom");
  scale->addItems({"1×", "2×", "4×", "8×"});
  auto* open = new QPushButton("Checkpoint samples", dialog);
  row->addWidget(metric, 1);
  row->addWidget(scale);
  row->addWidget(open);
  column->addLayout(row);
  auto* table = new QTableView(dialog);
  table->setAccessibleName("Recorded samples");
  auto* plot = new Plot(table);
  column->addWidget(plot, 2);
  auto* readout = new QLabel(dialog);
  column->addWidget(readout);
  column->addWidget(table, 1);
  auto* message = new QLabel(dialog);
  message->setTextFormat(Qt::PlainText);
  message->setWordWrap(true);
  column->addWidget(message);
  plot->activate = [=] {
    if (plot->index() < 0) return;
    const auto ck = checkpoint(data["checkpoints"].toArray(), plot->samples->steps.at(plot->index()));
    QStringList names;
    for (const QJsonValue s : ck["samples"].toArray()) {
      auto path = s.isString() ? s.toString() : s["path"].toString();
      if (!path.isEmpty()) names << path;
    }
    if (names.isEmpty() || metric->currentText().startsWith("Norm by epoch")) {
      message->setText("No samples saved for this step or any earlier checkpoint.");
      return;
    }
    message->setText("Step " + QString::number(ck["step"].toInt()) + " · " + names.join(" · "));
    if (root.isEmpty()) return; // Server paths are never opened as desktop files.
    auto* viewport = new QScrollArea(dialog);
    viewport->setWindowFlag(Qt::Window);
    viewport->setAttribute(Qt::WA_DeleteOnClose);
    viewport->resize(600, 500);
    auto* content = new QWidget(viewport);
    auto* images = new QVBoxLayout(content);
    for (auto name : names.mid(0, 24)) {
      auto path = QFileInfo(QDir(root), name).canonicalFilePath();
      if (!path.startsWith(root + "/") || !QFileInfo(path).isFile()) continue;
      auto image = QImage(path);
      if (image.isNull()) continue;
      auto* label = new QLabel(content);
      label->setPixmap(QPixmap::fromImage(image).scaled(540, 540, Qt::KeepAspectRatio, Qt::SmoothTransformation));
      images->addWidget(label);
    }
    if (!images->count()) { message->setText("The saved samples are unavailable."); viewport->deleteLater(); return; }
    viewport->setWidget(content);
    viewport->show();
  };
  QObject::connect(open, &QPushButton::clicked, dialog, plot->activate);
  QObject::connect(table, &QTableView::activated, dialog, [=] { plot->activate(); });
  QObject::connect(table->selectionModel(), &QItemSelectionModel::currentRowChanged, dialog, [=](QModelIndex i) {
    if (!i.isValid()) return;
    auto* values = plot->samples;
    readout->setText(QString("%1    ·    %2").arg(values->steps.at(i.row())).arg(values->data(values->index(i.row(),1),Qt::DisplayRole).toString()));
    plot->setAccessibleDescription(readout->text());
    plot->update();
  });
  QObject::connect(scale, &QComboBox::currentIndexChanged, plot, [=](int index) { plot->zoom = 1 << index; plot->update(); });
  auto refresh = [=] {
    plot->samples->reset(curves.value(metric->currentText()));
    open->setEnabled(plot->samples->rowCount() > 0);
    readout->clear();
    message->clear();
    if (open->isEnabled()) table->selectRow(0);
    plot->update();
  };
  QObject::connect(metric, &QComboBox::currentIndexChanged, plot, refresh);
  refresh();
  dialog->show();
}

inline void browse(QWidget* parent) {
  const auto file = QFileDialog::getOpenFileName(parent, "Open a recorded run", {},
      "Run metadata (summary.json run.json study.json meta.json run_meta.json);;JSON (*.json)");
  if (file.isEmpty()) return;
  const auto root = QFileInfo(file).canonicalPath();
  auto read = [root](const QString& name) {
    QFile f(root + "/" + name);
    if (!QFileInfo(f).isFile() || QFileInfo(f).isSymLink() || f.size() > 32*1024*1024 || !f.open(QIODevice::ReadOnly))
      return QJsonObject{};
    return QJsonDocument::fromJson(f.readAll()).object();
  };
  auto row = read(QFileInfo(file).fileName());
  if (row.isEmpty()) {
    QMessageBox::warning(parent, "Run unavailable", "Choose a readable JSON record up to 32 MiB.");
    return;
  }
  const auto kind = QMap<QString, QString>{{"summary.json","Style lab"}, {"run.json","Workbench"},
      {"study.json","Tuning"}, {"meta.json","Training"}, {"run_meta.json","Paper bench"}}
      .value(QFileInfo(file).fileName());
  if (row.contains("trials")) {
    const auto trials = row["trials"].toArray();
    QStringList options;
    for (const QJsonValue trial : trials) options << "Trial " + QString::number(trial["index"].toInt(options.size()));
    if (!options.isEmpty()) {
      auto chosen = QInputDialog::getItem(parent, "Tuning", "Recorded trial", options, 0, false);
      if (chosen.isEmpty()) return;
      row = trials.at(options.indexOf(chosen)).toObject();
      row["id"] = QDir(root).dirName() + "/" + chosen;
    }
  }
  if (!row.contains("config")) row["config"] = read("config.json");
  auto resolved = read("resolved_config.json");
  if (!resolved.isEmpty()) row["resolved_config"] = resolved;
  for (auto key : {"metrics", "checkpoints"}) {
    QFile f(root + "/" + key + ".jsonl");
    if (row.contains(key) || !QFileInfo(f).isFile() || QFileInfo(f).isSymLink()) continue;
    if (f.size() > 32*1024*1024 || !f.open(QIODevice::ReadOnly)) { row["partial"] = true; continue; }
    QJsonArray rows;
    while (!f.atEnd()) {
      auto line = QJsonDocument::fromJson(f.readLine()).object();
      if (line.isEmpty()) row["partial"] = true;
      else rows.append(line);
    }
    row[key] = rows;
  }
  show_record(parent, row, kind, root);
}
}  // namespace rp::dashboard::records
