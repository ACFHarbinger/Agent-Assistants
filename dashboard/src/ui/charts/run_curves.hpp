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
#include <QPlainTextEdit>
#include <QPushButton>
#include <QScrollArea>
#include <QTableView>
#include <QVBoxLayout>
#include <algorithm>
#include <cmath>

namespace rp::dashboard::records {

// The server thins a curve of more than 2,000 points: it cuts the points into 999 even runs and
// keeps the lowest and the highest of each, at most 2,000 in all (curves() in
// control/src/dashboard/bench/training.py). Folders are read here whole. The reply does not say which
// curves it thinned: one of 1,001 to 2,000 points in a longer run may be whole, and is taken as thinned.
inline bool thinned(const QJsonObject& data, const QJsonArray& curve) {
  return data["curves"].isObject() && data["steps"].toInt() > 2000 && curve.size() > 1000;
}

// The widest step that a thinned curve's line may cross. Points kept from neighbouring runs lie less
// than two runs apart, and the point after next lies about one run on, or two where a run kept a
// single point. That makes this two to five runs wide. A shorter gap cannot be told from thinning and is
// drawn as a line. It is one width for the whole curve, from its middle spacing: where a run logged much
// more sparsely for a while, the line is broken though no point is missing.
inline int thinned_reach(const QList<int>& steps) {
  if (steps.size() < 3) return INT_MAX;
  int spacing = INT_MAX;
  QList<int> spans;
  for (int i = 1; i < steps.size(); ++i) {
    spacing = std::min(spacing, steps[i] - steps[i-1]);
    if (i > 1) spans << steps[i] - steps[i-2];
  }
  std::nth_element(spans.begin(), spans.begin() + spans.size() / 2, spans.end());
  return 2 * spans[spans.size() / 2] + spacing;
}

class Samples : public QAbstractTableModel {
 public:
  explicit Samples(QObject* parent) : QAbstractTableModel(parent) {}
  QMap<int, double> points;
  QList<int> steps;
  int reach = 0;  // the widest step a line may cross; 0 when the curve is whole
  void reset(const QJsonArray& rows, bool thinned = false) {
    beginResetModel();
    points.clear();
    for (auto v : rows) {
      auto pair = v.toArray();
      if (pair.size() == 2 && pair.at(0).toInt(-1) >= 0)
        points[pair.at(0).toInt()] = pair.at(1).toDouble(qQNaN());
    }
    steps = points.keys();
    reach = thinned ? thinned_reach(steps) : 0;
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
    }
    // A few points beyond the view, or a view of only two would take the gap between them for the spacing.
    for (int i = std::max(1, first - 3); i < std::min<int>(steps.size(), end + 4); ++i)
      cadence = std::min(cadence, steps[i] - steps[i-1]);
    const double reach = samples->reach ? samples->reach : cadence * 1.5;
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
      if (valid && steps[i] - steps[i-1] <= reach) p.drawLine(previous, point);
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

inline void show_record(QWidget* parent, const Run& run, QString root = {}) {
  const auto record = project(run);
  const auto data = run.data;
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
  if (!record.settings.isEmpty()) {
    auto* settings = new QPlainTextEdit(record.settings.join("\n"), dialog);
    settings->setObjectName("savedSettings");
    settings->setAccessibleName("Other saved settings, with each shot's and seed's own");
    settings->setReadOnly(true);
    settings->setTabChangesFocus(true);
    settings->setMaximumHeight(120);
    column->addWidget(settings);
  }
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
  message->setObjectName("curveMessage");
  message->setTextFormat(Qt::PlainText);
  message->setWordWrap(true);
  column->addWidget(message);
  plot->activate = [=] {
    if (plot->index() < 0) return;
    if (metric->currentText().startsWith("Norm by epoch")) {
      message->setText("This curve counts epochs. Checkpoints are recorded by step.");
      return;
    }
    if (!data["checkpoints"].isArray()) {
      message->setText("This record carries no checkpoint list, so it cannot say what was saved.");
      return;
    }
    const auto rows = data["checkpoints"].toArray();
    if (rows.isEmpty()) { message->setText("This record lists no checkpoints."); return; }
    const int step = plot->samples->steps.at(plot->index());
    const auto ck = checkpoint(rows, step);
    if (ck.isEmpty()) {
      const auto unplaced = std::count_if(rows.begin(), rows.end(), [](const QJsonValue& r) { return !r["step"].isDouble(); });
      message->setText(QString("No checkpoint is recorded at or before step %1.").arg(step) +
                       (unplaced ? QString(" %1 %2 no recorded step.").arg(unplaced).arg(unplaced == 1 ? "has" : "have") : ""));
      return;
    }
    QStringList names;
    for (const QJsonValue s : ck["samples"].toArray()) {
      auto path = s.isString() ? s.toString() : s["path"].toString();
      if (!path.isEmpty()) names << path;
    }
    if (names.isEmpty()) {
      const auto path = ck["path"].toString();
      message->setText(QString("Checkpoint at step %1%2. It lists no samples.")
                           .arg(ck["step"].toInt()).arg(path.isEmpty() ? "" : " · " + path));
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
    const auto points = curves.value(metric->currentText());
    plot->samples->reset(points, thinned(data, points));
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
      "Run metadata (summary.json run.json study.json hpo.json meta.json run_meta.json config.json config_used.json "
      "records.jsonl trials.jsonl);;JSON (*.json)");
  if (file.isEmpty()) return;
  auto run = read_run(file);
  if (run.docs.isEmpty() && run.data.isEmpty()) {
    QMessageBox::warning(parent, "Run unavailable", "Choose a readable JSON record up to 32 MiB.");
    return;
  }
  const auto trials = run.docs.value("trials").toArray();
  if (!trials.isEmpty()) {
    QStringList options;
    for (const QJsonValue trial : trials) options << "Trial " + QString::number(trial["index"].toInt(options.size()));
    const auto chosen = QInputDialog::getItem(parent, "Tuning", "Recorded trial", options, 0, false);
    if (chosen.isEmpty()) return;
    run = with_trial(run, options.indexOf(chosen));
  }
  show_record(parent, run, QFileInfo(file).canonicalPath());
}
}  // namespace rp::dashboard::records
