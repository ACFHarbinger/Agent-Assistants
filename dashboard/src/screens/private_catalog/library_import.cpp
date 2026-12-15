#include "library_import.hpp"
#include "private_catalog_controls.hpp"

#include <QDialog>
#include <QDir>
#include <QFileDialog>
#include <QFormLayout>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QMap>
#include <QRegularExpression>
#include <QSet>
#include <QSpinBox>
#include <QVBoxLayout>

namespace rp::dashboard::private_catalog {
namespace {

struct Series {
  QString title;
  QMap<int, QString> files;
  bool ambiguous = false;
};

QMap<QString, Series> scanDirectory(const QDir& dir) {
  // Match the final episode delimiter so titles may contain hyphens and numbers.
  static const QRegularExpression pattern(
      R"(^(.+)\s+-\s+(\d+)(?:v\d+)?(?:\s.*|\[.*\]|\(.*\))?\.(?:mkv|mp4|m4v|avi|webm|mov|wmv|flv|mpg|mpeg|ts|m2ts|ogv)$)",
      QRegularExpression::CaseInsensitiveOption);
  QMap<QString, Series> groups;
  const auto entries = dir.entryInfoList(QDir::Files | QDir::Readable | QDir::NoSymLinks, QDir::Name);
  for (const auto& file : entries) {
    const auto match = pattern.match(file.fileName());
    if (!match.hasMatch()) continue;
    const auto title = match.captured(1).trimmed();
    bool valid = false;
    const int number = match.captured(2).toInt(&valid);
    if (!valid || title.isEmpty()) continue;
    auto& series = groups[title.toCaseFolded()];
    if (series.title.isEmpty()) series.title = title;
    if (series.files.contains(number)) series.ambiguous = true;
    series.files.insert(number, file.absoluteFilePath());
  }
  return groups;
}

}  // namespace

void openLibraryImport(QWidget* parent, const QJsonArray& listings,
                       std::function<void(QJsonArray)> submit) {
  auto* dialog = new QDialog(parent);
  dialog->setObjectName("libraryImportDialog");
  dialog->setAttribute(Qt::WA_DeleteOnClose);
  dialog->setWindowTitle(QObject::tr("Import sources from a directory"));
  dialog->resize(940, 620);
  auto* root = new QVBoxLayout(dialog);
  auto* folder = new QGroupBox(QObject::tr("Source directory"));
  auto* picker = new QHBoxLayout(folder);
  auto* mode = new QComboBox(folder);
  mode->setObjectName("importMode");
  mode->setAccessibleName(QObject::tr("Import from"));
  mode->addItems({QObject::tr("Video filenames"), QObject::tr("Subfolder names")});
  picker->addWidget(mode);
  auto* path = edit("importPath", folder);
  path->setPlaceholderText(QObject::tr("Select the folder containing your videos"));
  auto* browse = button(QObject::tr("Browse…"), "importBrowse", folder);
  auto* scan = button(QObject::tr("Scan"), "importScan", folder);
  scan->setDefault(true);
  picker->addWidget(path, 1);
  picker->addWidget(browse);
  picker->addWidget(scan);
  root->addWidget(folder);

  auto* body = new QHBoxLayout;
  root->addLayout(body, 1);
  auto* results = new QVBoxLayout;
  body->addLayout(results, 3);
  auto* notice = plain_label(dialog);
  notice->setText(QObject::tr("Scan a directory to detect series."));
  results->addWidget(notice);
  auto* series = table({QObject::tr("Series name"), QObject::tr("Episodes"), QObject::tr("Status")},
                       "importSeries", dialog);
  series->setAlternatingRowColors(false);  // Use the active theme on every row.
  series->horizontalHeader()->setStretchLastSection(false);
  series->horizontalHeader()->setSectionResizeMode(0, QHeaderView::Stretch);
  results->addWidget(series, 1);
  auto* selection = new QHBoxLayout;
  results->addLayout(selection);
  auto* all = button(QObject::tr("Select All New"), "importAll", dialog);
  auto* none = button(QObject::tr("Deselect All"), "importNone", dialog);
  selection->addWidget(all);
  selection->addWidget(none);
  selection->addStretch();

  auto* details = new QVBoxLayout;
  body->addLayout(details, 2);
  auto* meta = new QGroupBox(QObject::tr("Metadata for new entries"));
  details->addWidget(meta);
  auto* form = new QFormLayout(meta);
  form->setFieldGrowthPolicy(QFormLayout::AllNonFixedFieldsGrow);
  auto* type = new QComboBox;
  type->setObjectName("importType");
  type->addItems(sourceTypes());
  auto* status = new QComboBox;
  status->setObjectName("importStatus");
  status->setEditable(true);
  status->addItems({"Plan to Watch", "Watching / Reading", "Completed", "On Hold", "Dropped"});
  auto* year = new QSpinBox;
  year->setObjectName("importYear");
  year->setRange(0, 9999);
  year->setSpecialValueText(QObject::tr("Unknown"));
  auto* genres = edit("importGenres", meta);
  auto* tags = edit("importTags", meta);
  auto* creator = edit("importCreator", meta);
  genres->setPlaceholderText(QObject::tr("Action, Comedy"));
  tags->setPlaceholderText(QObject::tr("Comma-separated tags"));
  creator->setPlaceholderText(QObject::tr("Studio or author"));
  form->addRow(QObject::tr("Type"), type);
  form->addRow(QObject::tr("Status"), status);
  form->addRow(QObject::tr("Year"), year);
  form->addRow(QObject::tr("Genres"), genres);
  form->addRow(QObject::tr("Tags"), tags);
  form->addRow(QObject::tr("Creator"), creator);
  auto* hint = plain_label(dialog);
  const auto videoHint = QObject::tr("Use filenames like Series - 01 [HD].mkv. Only files directly in this "
                            "folder are scanned. Each selected series keeps its numbered episode paths. "
                            "Existing titles and series with duplicate episode numbers are skipped.");
  hint->setText(videoHint);
  details->addWidget(hint);
  details->addStretch();

  auto* actions = new QHBoxLayout;
  root->addLayout(actions);
  actions->addStretch();
  auto* cancel = button(QObject::tr("Cancel"), "importCancel", dialog);
  auto* apply = button(QObject::tr("Import Selected"), "importSubmit", dialog);
  apply->setProperty("role", "primary");
  apply->setEnabled(false);
  actions->addWidget(cancel);
  actions->addWidget(apply);

  QSet<QString> existing;
  for (const auto& value : listings) {
    const auto row = value.toObject();
    if (row["kind"] == "source") existing.insert(row["name"].toString().trimmed().toCaseFolded());
  }
  auto update = [=] {
    int selected = 0;
    for (int i = 0; i < series->rowCount(); ++i)
      if (series->item(i, 0)->checkState() == Qt::Checked) ++selected;
    apply->setEnabled(selected > 0);
    notice->setText(QObject::tr("%1 titles found · %2 selected").arg(series->rowCount()).arg(selected));
  };
  QObject::connect(series, &QTableWidget::itemChanged, dialog, update);
  auto select = [=](Qt::CheckState state) {
    const QSignalBlocker block(series);
    for (int i = 0; i < series->rowCount(); ++i) {
      auto* item = series->item(i, 0);
      if (item->flags().testFlag(Qt::ItemIsUserCheckable)) item->setCheckState(state);
    }
    update();
  };
  QObject::connect(all, &QPushButton::clicked, dialog, [select] { select(Qt::Checked); });
  QObject::connect(none, &QPushButton::clicked, dialog, [select] { select(Qt::Unchecked); });
  auto invalidate = [=] {
    series->setRowCount(0);
    apply->setEnabled(false);
    notice->setText(QObject::tr("Scan this directory to preview titles."));
  };
  QObject::connect(path, &QLineEdit::textChanged, dialog, invalidate);
  QObject::connect(mode, &QComboBox::currentIndexChanged, dialog, [=](int index) {
    invalidate();
    series->setColumnHidden(1, index == 1);
    path->setPlaceholderText(index ? QObject::tr("Select the parent folder")
                                   : QObject::tr("Select the folder containing your videos"));
    hint->setText(index ? QObject::tr("Each direct subfolder becomes one title. Underscores become "
                                     "spaces. Nested folders and files are ignored. Duplicate titles "
                                     "are listed once and existing entries are skipped.") : videoHint);
  });
  QObject::connect(browse, &QPushButton::clicked, dialog, [=] {
    auto* chooser = new QFileDialog(dialog, QObject::tr("Source directory"), path->text());
    chooser->setAttribute(Qt::WA_DeleteOnClose);
    chooser->setFileMode(QFileDialog::Directory);
    chooser->setOption(QFileDialog::ShowDirsOnly);
    QObject::connect(chooser, &QFileDialog::fileSelected, path, &QLineEdit::setText);
    chooser->open();
  });
  QObject::connect(scan, &QPushButton::clicked, dialog, [=] {
    const QSignalBlocker block(series);
    series->setRowCount(0);
    apply->setEnabled(false);
    const QDir dir(path->text());
    if (path->text().trimmed().isEmpty() || !dir.exists() || !dir.isReadable()) {
      notice->setText(QObject::tr("Choose a readable directory."));
      return;
    }
    QMap<QString, Series> groups;
    if (mode->currentIndex() == 1) {
      const auto folders = dir.entryList(QDir::Dirs | QDir::NoDotAndDotDot | QDir::NoSymLinks, QDir::Name);
      for (auto folderName : folders) {
        const auto title = folderName.replace('_', ' ').trimmed();
        if (!title.isEmpty() && !groups.contains(title.toCaseFolded()))
          groups.insert(title.toCaseFolded(), Series{title, {}, false});
      }
    } else {
      groups = scanDirectory(dir);
    }
    for (auto it = groups.cbegin(); it != groups.cend(); ++it) {
      const auto& group = it.value();
      const bool known = existing.contains(it.key());
      const bool allowed = !known && !group.ambiguous;
      const auto state = known ? QObject::tr("Already listed")
                               : group.ambiguous ? QObject::tr("Duplicate episode") : QObject::tr("New");
      add_row(series, {group.title, QString::number(group.files.size()), state});
      auto* title = series->item(series->rowCount() - 1, 0);
      if (!allowed) {
        title->setFlags(Qt::NoItemFlags);
        continue;
      }
      QJsonArray episodes;
      for (auto file = group.files.cbegin(); file != group.files.cend(); ++file)
        episodes.append(QJsonObject{{"number", file.key()}, {"path", file.value()}});
      title->setData(Qt::UserRole, episodes);
      title->setCheckState(Qt::Checked);
    }
    update();
    if (groups.isEmpty()) notice->setText(mode->currentIndex() ? QObject::tr("No subfolder names found.") : QObject::tr("No matching video filenames found."));
  });
  QObject::connect(cancel, &QPushButton::clicked, dialog, &QDialog::reject);
  QObject::connect(apply, &QPushButton::clicked, dialog, [=] {
    QJsonObject metadata;
    const auto genreList = tag_list(genres);
    const auto tagList = tag_list(tags);
    if (!genreList.isEmpty()) metadata.insert("Genre", genreList);
    if (!tagList.isEmpty()) metadata.insert("Tags", tagList);
    if (year->value()) metadata.insert("Year", QJsonArray{QString::number(year->value())});
    if (!creator->text().trimmed().isEmpty())
      metadata.insert("Creator", QJsonArray{creator->text().trimmed()});
    QJsonArray rows;
    for (int i = 0; i < series->rowCount(); ++i) {
      const auto* item = series->item(i, 0);
      if (item->checkState() != Qt::Checked) continue;
      rows.append(QJsonObject{{"name", item->text()}, {"type", type->currentText().toLower()},
                              {"status", status->currentText().trimmed()}, {"tags", metadata},
                              {"episodes", item->data(Qt::UserRole).toJsonArray()}});
    }
    if (rows.isEmpty()) return;
    dialog->accept();
    submit(rows);
  });
  dialog->open();
}

}  // namespace rp::dashboard::private_catalog
