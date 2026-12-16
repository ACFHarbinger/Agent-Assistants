#include "library_dedup.hpp"

#include <QCoreApplication>
#include <QDialog>
#include <QDir>
#include <QFileDialog>
#include <QFileInfo>
#include <QHBoxLayout>
#include <QListWidget>
#include <QJsonDocument>
#include <QProcessEnvironment>
#include <QMessageBox>
#include <QProcess>
#include <QVBoxLayout>

#include <filesystem>

#include "core/server_config.hpp"
#include "private_catalog_controls.hpp"

namespace rp::dashboard::private_catalog {
namespace {

namespace fs = std::filesystem;

struct Preview {
  QLabel* image;
  QLabel* details;

  void show(const QJsonObject& photo) const {
    const auto path = photo.value("path").toString();
    image->clear();
    details->clear();
    if (path.isEmpty()) return;
    QImageReader reader(path);
    reader.setAutoTransform(true);
    reader.setScaledSize(reader.size().scaled(330, 300, Qt::KeepAspectRatio));
    const auto pixmap = QPixmap::fromImage(reader.read());
    if (pixmap.isNull()) image->setText("Preview unavailable");
    else image->setPixmap(pixmap);
    details->setText(QString("%1 × %2   %3\n%4")
                         .arg(photo.value("width").toInt())
                         .arg(photo.value("height").toInt())
                         .arg(photo.value("reason").toString(), path));
    details->setToolTip(path);
  }
};

class DedupDialog final : public QDialog {
 public:
  explicit DedupDialog(QWidget* parent) : QDialog(parent) {
    setObjectName("libraryDedupDialog");
    setWindowTitle("Review duplicate images");
    resize(1000, 680);
    auto* layout = new QVBoxLayout(this);
    auto* inputs = new QVBoxLayout;
    form_->setLayout(inputs);
    layout->addWidget(form_);
    folder_ = folderRow(inputs, "dedupFolder", "Folder to scan");
    against_ = folderRow(inputs, "dedupAgainst", "Compare with another folder (optional)");
    auto* scan = button("Scan folders", "dedupScan", form_);
    inputs->addWidget(scan);
    status_->setObjectName("dedupStatus");
    status_->setText("Scanning includes subfolders. Check individual copies to set aside.");
    layout->addWidget(status_);
    auto* views = new QHBoxLayout;
    pairs_->setObjectName("dedupPairs");
    views->addWidget(pairs_, 2);
    keep_ = preview(views, "Recommended keep");
    copy_ = preview(views, "Copy");
    layout->addLayout(views, 1);
    layout->addWidget(move_);
    move_->setEnabled(false);
    connect(scan, &QPushButton::clicked, this, [this] { run(false); });
    connect(move_, &QPushButton::clicked, this, [this] { run(true); });
    connect(pairs_, &QListWidget::currentRowChanged, this, [this](int index) {
      auto* item = pairs_->item(index);
      keep_.show(item ? item->data(Qt::UserRole).toJsonObject() : QJsonObject{});
      copy_.show(item ? item->data(Qt::UserRole + 1).toJsonObject() : QJsonObject{});
    });
    connect(pairs_, &QListWidget::itemChanged, this, [this] {
      const auto count = selection().size();
      move_->setEnabled(count > 0);
      move_->setText(QString("Set aside selected copies (%1)…").arg(count));
    });
    connect(&worker_, &QProcess::errorOccurred, this, [this](QProcess::ProcessError error) {
      if (error == QProcess::FailedToStart) finish(worker_.errorString());
    });
    connect(&worker_, &QProcess::finished, this, [this](int code, QProcess::ExitStatus exit) {
      if (code || exit != QProcess::NormalExit) {
        finish("Scan or move failed. Review folders before retrying.\n" +
               QString::fromUtf8(worker_.readAllStandardError()).right(500));
        return;
      }
      const auto report = QJsonDocument::fromJson(worker_.readAllStandardOutput()).object();
      if (!report.value("groups").isArray()) {
        finish("Invalid scan report.");
        return;
      }
      finish(report.value("summary").toString());
      if (report.value("moved").toArray().isEmpty()) populate(report.value("groups").toArray());
    });
  }

  void reject() override {
    if (worker_.state() == QProcess::NotRunning) QDialog::reject();
  }

 private:
  QLineEdit* folderRow(QVBoxLayout* layout, const char* name, const QString& hint) {
    auto* row = new QHBoxLayout;
    auto* field = edit(name, form_);
    field->setPlaceholderText(hint);
    auto* browse = new QPushButton("Browse…", form_);
    row->addWidget(field);
    row->addWidget(browse);
    layout->addLayout(row);
    connect(browse, &QPushButton::clicked, this, [this, field, hint] {
      const auto path = QFileDialog::getExistingDirectory(this, hint, field->text());
      if (!path.isEmpty()) field->setText(path);
    });
    connect(field, &QLineEdit::textChanged, this, [this] {
      clearReview();
      status_->setText("Scan to review copies. Files stay in place until confirmation.");
    });
    return field;
  }

  Preview preview(QHBoxLayout* views, const QString& title) {
    auto* pane = new QVBoxLayout;
    Preview out{plain_label(this), plain_label(this)};
    pane->addWidget(new QLabel(title, this));
    out.image->setAlignment(Qt::AlignCenter);
    out.details->setTextInteractionFlags(Qt::TextSelectableByMouse);
    pane->addWidget(out.image, 1);
    pane->addWidget(out.details);
    views->addLayout(pane, 3);
    return out;
  }

  void clearReview() {
    groups_ = {};
    pairs_->clear();
    keep_.show({});
    copy_.show({});
    move_->setEnabled(false);
    move_->setText("Set aside selected copies…");
  }

  void populate(const QJsonArray& groups) {
    groups_ = groups;
    int number = 0;
    for (const auto& value : groups) {
      ++number;
      const auto group = value.toObject();
      for (const auto& entry : group.value("duplicates").toArray()) {
        const auto copy = entry.toObject();
        const auto path = copy.value("path").toString();
        auto* item = new QListWidgetItem(QString("%1   %2").arg(number).arg(QFileInfo(path).fileName()));
        item->setData(Qt::UserRole, group.value("keep").toObject());
        item->setData(Qt::UserRole + 1, copy);
        item->setToolTip(path.toHtmlEscaped());
        item->setCheckState(Qt::Unchecked);
        pairs_->addItem(item);
      }
    }
    if (pairs_->count()) pairs_->setCurrentRow(0);
  }

  QJsonArray selection() const {
    QJsonArray paths;
    for (int i = 0; i < pairs_->count(); ++i) {
      auto* item = pairs_->item(i);
      if (item->checkState() == Qt::Checked)
        paths.append(item->data(Qt::UserRole + 1).toJsonObject().value("path"));
    }
    return paths;
  }

  void finish(const QString& message) {
    form_->setEnabled(true);
    status_->setText(message);
  }

  void run(bool apply) {
    const auto folder = folder_->text();
    const auto against = against_->text();
    if (!QDir::isAbsolutePath(folder) || (!against.isEmpty() && !QDir::isAbsolutePath(against))) {
      finish("Choose absolute folder paths.");
      return;
    }
    std::error_code ec;
    const auto app = resolve_repo_root(QCoreApplication::applicationDirPath().toStdString(),
                                       fs::current_path(ec));
    const auto host = resolve_host_root(app);
    if (host.empty() || !fs::is_regular_file(host / "pipeline/src/web/crawl_dedup.py", ec)) {
      finish("Could not locate the Rogue Play deduplicator.");
      return;
    }
    auto python = qEnvironmentVariable("ROGUE_PLAY_PIPELINE_PYTHON").trimmed();
    if (python.isEmpty()) {
      const auto local = host / ".venv/bin/python";
      python = fs::is_regular_file(local, ec) ? QString::fromStdString(local.string()) : "python3";
    }
    QStringList args{"-m", "pipeline.src.web.crawl_dedup", folder};
    if (!against.isEmpty()) args << "--against" << against;
    QByteArray payload;
    if (apply) {
      const auto selected = selection();
      if (selected.isEmpty()) return;
      QMessageBox confirm(QMessageBox::Question, "Confirm set aside",
                          QString("Move %1 selected copies to _dupes beside each file? "
                                  "This can include the comparison folder. Catalog links will "
                                  "stay unchanged. See details for the paths.").arg(selected.size()),
                          QMessageBox::Yes | QMessageBox::No, this);
      confirm.setDefaultButton(QMessageBox::No);
      confirm.setDetailedText(QString::fromUtf8(QJsonDocument(selected).toJson()));
      if (confirm.exec() != QMessageBox::Yes) return;
      payload = QJsonDocument(QJsonObject{{"groups", groups_}, {"selected", selected}})
                    .toJson(QJsonDocument::Compact);
      args << "--move-selected" << "-";
    }
    clearReview();
    form_->setEnabled(false);
    status_->setText(apply ? "Checking selections and setting copies aside…" : "Scanning folders…");
    auto env = QProcessEnvironment::systemEnvironment();
    env.remove("CA_DASHBOARD_TOKEN");
    env.remove("PYTHONPATH");
    worker_.setProcessEnvironment(env);
    worker_.setWorkingDirectory(QString::fromStdString(host.string()));
    worker_.start(python, args);
    if (apply) worker_.write(payload);
    worker_.closeWriteChannel();
  }

  QWidget* form_ = new QWidget(this);
  QLineEdit* folder_;
  QLineEdit* against_;
  QLabel* status_ = plain_label(this);
  QListWidget* pairs_ = new QListWidget(this);
  QPushButton* move_ = button("Set aside selected copies…", "dedupMove", this);
  Preview keep_{};
  Preview copy_{};
  QProcess worker_;
  QJsonArray groups_;
};

}  // namespace

void openLibraryDedup(QWidget* parent) {
  DedupDialog dialog(parent);
  dialog.exec();
}

}  // namespace rp::dashboard::private_catalog
