#include "screen.hpp"

#include "ui/frame/contact_sheet_keys.hpp"

#include <QComboBox>
#include <QEvent>
#include <QKeyEvent>
#include <QCoreApplication>
#include <QDir>
#include <QFileDialog>
#include <QFileInfo>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QJsonArray>
#include <QJsonDocument>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QMessageBox>
#include <QPushButton>
#include <QSignalBlocker>
#include <QSplitter>
#include <QStringList>
#include <QThread>
#include <QProgressBar>
#include <QVBoxLayout>

#include <algorithm>
#include <filesystem>
#include <memory>
#include <set>

#include "comparison.hpp"
#include "core/server_config.hpp"
#include "screen_handoff.hpp"
#include "ui/theme/theme_metrics.hpp"

namespace rp::dashboard::deduplicator {
namespace {
namespace fs = std::filesystem;

QPushButton* button(const QString& caption, const char* name, QWidget* parent) {
  auto* out = new QPushButton(caption, parent);
  out->setObjectName(name);
  out->setAutoDefault(false);
  return out;
}

QLabel* textLabel(const QString& text, QWidget* parent) {
  auto* label = new QLabel(text, parent);
  label->setTextFormat(Qt::PlainText);
  label->setWordWrap(true);
  return label;
}
}  // namespace

DeduplicatorWidget::DeduplicatorWidget(QWidget* parent, bool modal)
    : QWidget(parent), modal_(modal) {
  setObjectName("deduplicator");
  setFocusPolicy(Qt::StrongFocus);
  auto* layout = new QVBoxLayout(this);
  auto* folders = new QGroupBox(tr("Folders"), this);
  auto* row = new QHBoxLayout(folders);
  auto* inputs = new QVBoxLayout(form_);
  inputs->setContentsMargins(0, 0, 0, 0);
  folder_ = folderRow(inputs, "dedupFolder", tr("Source folder"), false);
  against_ = folderRow(inputs, "dedupAgainst", tr("Comparison folder (optional)"), true);
  extra_ = new QListWidget(form_);
  extra_->setObjectName("dedupLibraries");
  extra_->setAccessibleName(tr("Additional comparison folders"));
  extra_->setMaximumHeight(76);
  auto* extras = new QWidget(form_);
  auto* list = new QHBoxLayout(extras);
  list->setContentsMargins(0, 0, 0, 0);
  list->addWidget(extra_);
  auto* remove = button(tr("Remove folder"), "dedupRemove", extras);
  list->addWidget(remove);
  inputs->addWidget(extras);
  extras->hide();
  connect(remove, &QPushButton::clicked, this, [this, extras] {
    if (extra_->currentRow() < 0) return;
    delete extra_->takeItem(extra_->currentRow());
    extras->setVisible(extra_->count() > 0);
    clearReview();
  });
  row->addWidget(form_, 1);
  scan_ = button(tr("Scan folders"), "dedupScan", folders);
  scan_->setProperty("role", "primary");
  row->addWidget(scan_);
  layout->addWidget(folders);
  status_ = textLabel(tr("Scan includes subfolders. JPEG, PNG and WebP stills only."), this);
  status_->setObjectName("dedupStatus");
  status_->setTextInteractionFlags(Qt::TextSelectableByMouse);
  layout->addWidget(status_);
  auto* activity = new QHBoxLayout;
  progress_ = new QProgressBar(this);
  progress_->setObjectName("dedupProgress");
  progress_->hide();
  activity->addWidget(progress_, 1);
  cancel_ = button(tr("Cancel"), "dedupCancel", this);
  cancel_->hide();
  activity->addWidget(cancel_);
  layout->addLayout(activity);

  auto* split = new QSplitter(Qt::Horizontal, this);
  split->setChildrenCollapsible(false);
  auto* groups = new QGroupBox(tr("Duplicate groups"), split);
  auto* actions = new QVBoxLayout(groups);
  groups_ = new QComboBox(groups);
  groups_->setObjectName("dedupGroups");
  groups_->setAccessibleName(tr("Filter by recommended keeper"));
  groups_->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
  groups_->setPlaceholderText(tr("All groups"));
  groups_->setEnabled(false);
  actions->addWidget(groups_);
  pairs_ = new QListWidget(groups);
  pairs_->setAccessibleName(tr("Proposed copies grouped by keeper"));
  pairs_->setObjectName("dedupPairs");
  ui::theme_list_gap(pairs_, "space_xxs");
  pairs_->installEventFilter(this);
  pairs_->setFocusPolicy(Qt::StrongFocus);
  connect(groups_, &QComboBox::currentIndexChanged, this, [this](int row) {
    if (row < 0) return;
    const auto group = groups_->itemData(row).toULongLong();
    int first = -1;
    for (int i = 0; i < pairs_->count(); ++i) {
      const auto index = pairs_->item(i)->data(Qt::UserRole).toString().toULongLong();
      const bool visible =
          index < review_.pairs().size() &&
          (row == 0 || review_.pairs()[index].group == group);
      pairs_->item(i)->setHidden(!visible);
      if (visible && first < 0) first = i;
    }
    pairs_->setCurrentRow(first);
  });
  actions->addWidget(pairs_, 1);
  all_ = button(tr("Select all proposed copies"), "dedupSelectAll", groups);
  clear_ = button(tr("Clear selection"), "dedupClear", groups);
  all_->setToolTip(tr("Select exact SHA-256 copies in every group. Locked masters stay off this list."));
  actions->addWidget(all_);
  actions->addWidget(clear_);
  auto* hintBox = new QGroupBox(tr("Possible copies"), groups);
  auto* hintLayout = new QVBoxLayout(hintBox);
  hints_note_ = textLabel(tr("Near matches stay hints. They are never merged or moved."), hintBox);
  hints_note_->setObjectName("dedupHintsNote");
  hintLayout->addWidget(hints_note_);
  hints_ = new QListWidget(hintBox);
  hints_->setObjectName("dedupHints");
  hints_->setAccessibleName(tr("Near-match hints with distances"));
  hints_->setMaximumHeight(140);
  ui::theme_list_gap(hints_, "space_xxs");
  hintLayout->addWidget(hints_);
  actions->addWidget(hintBox);
  comparison_ = new Comparison(split);
  split->setStretchFactor(1, 1);
  split->setSizes({285, 805});
  layout->addWidget(split, 1);

  auto* footer = new QHBoxLayout;
  footer->addWidget(textLabel(tr("Only an identical SHA-256 is a duplicate. Near matches are hints "
                                  "with distances and are never merged. To restore a copy, move it from "
                                  "_dupes to its parent folder when the original path is free."), this), 1);
  send_stitch_ = button(tr("Send keepers to Stitcher"), "dedupSendStitch", this);
  send_dataset_ = button(tr("Send keepers to Dataset"), "dedupSendDataset", this);
  if (modal_) {
    send_stitch_->hide();
    send_dataset_->hide();
  }
  footer->addWidget(send_stitch_);
  footer->addWidget(send_dataset_);
  move_ = button({}, "dedupMove", this);
  footer->addWidget(move_);
  layout->addLayout(footer);
  updateButtons();

  const auto cancel = [this] {
    if (!busy() || cancelled_) return;
    cancelled_ = true;
    scan_->setEnabled(false);
    cancel_->setEnabled(false);
    status_->setText(tr("Cancelling…"));
    if (worker_.state() == QProcess::Running) worker_.terminate();
  };
  connect(scan_, &QPushButton::clicked, this, [this, cancel] {
    if (busy()) cancel();
    else run(false);
  });
  connect(cancel_, &QPushButton::clicked, this, cancel);
  connect(move_, &QPushButton::clicked, this, [this] { run(true); });
  connect(send_stitch_, &QPushButton::clicked, this, [this] { send_keepers_to("stitch"); });
  connect(send_dataset_, &QPushButton::clicked, this, [this] { send_keepers_to("dataset"); });
  connect(all_, &QPushButton::clicked, this, [this] { chooseAll(true); });
  connect(clear_, &QPushButton::clicked, this, [this] { chooseAll(false); });
  connect(pairs_, &QListWidget::currentRowChanged, this, [this](int row) {
    std::size_t index = review_.pairs().size();
    if (row >= 0 && pairs_->item(row))
      index = pairs_->item(row)->data(Qt::UserRole).toString().toULongLong();
    if (index < review_.pairs().size()) {
      const QSignalBlocker block(hints_);
      hints_->clearSelection();
      hints_->setCurrentRow(-1);
      comparison_->display(&review_.pairs()[index]);
      triage_.focus_id(std::to_string(index));
    } else if (hints_->currentRow() < 0) {
      comparison_->display(nullptr);
    }
  });
  connect(hints_, &QListWidget::currentRowChanged, this, [this](int row) {
    std::size_t index = review_.hints().size();
    if (row >= 0 && hints_->item(row))
      index = hints_->item(row)->data(Qt::UserRole).toString().toULongLong();
    if (index < review_.hints().size()) {
      const QSignalBlocker block(pairs_);
      pairs_->clearSelection();
      pairs_->setCurrentRow(-1);
      comparison_->display_hint(&review_.hints()[index]);
    } else if (pairs_->currentRow() < 0) {
      comparison_->display(nullptr);
    }
  });
  connect(pairs_, &QListWidget::itemChanged, this, [this](QListWidgetItem* item) {
    const auto index = item->data(Qt::UserRole).toString().toULongLong();
    review_.choose(index, item->checkState() == Qt::Checked);
    updateButtons();
  });
  connect(&worker_, &QProcess::started, this, [this] {
    if (cancelled_) worker_.terminate();
  });
  connect(&worker_, &QProcess::errorOccurred, this, [this](QProcess::ProcessError error) {
    if (error == QProcess::FailedToStart) finish(worker_.errorString());
  });
  connect(&worker_, &QProcess::readyReadStandardError, this, &DeduplicatorWidget::readProgress);
  connect(&worker_, &QProcess::finished, this, [this](int code, QProcess::ExitStatus exit) {
    readProgress();
    const auto output = worker_.readAllStandardOutput();
    if (cancelled_ && !moving_) return finish(tr("Scan cancelled. Files stayed in place."));
    if (cancelled_ && moving_ && exit == QProcess::CrashExit && pending_.isEmpty() &&
        progress_->maximum() == 0)
      return finish(tr("Cancelled — 0 moved, %1 remaining").arg(selected_));
    if (code == 2 && cancelled_) return finish(QString::fromUtf8(errors_).trimmed());
    if (code || exit != QProcess::NormalExit)
      return finish(QString::fromStdString(process_error((errors_ + pending_).right(1800).toStdString(), moving_)));
    auto result = std::make_shared<std::optional<Review>>();
    auto* parse = QThread::create([output, result] { *result = Review::parse(output.toStdString()); });
    connect(parse, &QThread::finished, parse, &QObject::deleteLater);
    connect(parse, &QThread::finished, this, [this, result] {
      if (cancelled_ && !moving_) return finish(tr("Scan cancelled. Files stayed in place."));
      if (!*result || (*result)->moved() != std::size_t(selected_))
        return finish(tr("Invalid deduplication report. Review the folders and scan again."));
      finish(QString::fromStdString((*result)->summary()));
      if (moving_) return;
      review_ = std::move(**result);
      populate();
    });
    parse->start();
  });
}

void DeduplicatorWidget::readProgress() {
  pending_ += worker_.readAllStandardError();
  while (pending_.contains('\n')) {
    const auto size = pending_.indexOf('\n') + 1;
    auto line = pending_.first(size);
    pending_.remove(0, size);
    if (!line.startsWith("@dedup ")) {
      errors_ = (errors_ + line).right(1800);
      continue;
    }
    const auto fields = QString::fromUtf8(line).trimmed().split(' ');
    if (fields.size() < 4) continue;
    auto phase = fields.mid(3).join(' ');
    if (moving_ && phase == "Hashing") phase = tr("Rechecking");
    const int done = fields[1].toInt(), total = fields[2].toInt();
    progress_->setRange(0, total);
    progress_->setFormat(phase + "  %v / %m");
    progress_->setValue(done);
    if (!cancelled_) status_->setText(tr("%1 · %2 / %3").arg(phase).arg(done).arg(total));
  }
}

QLineEdit* DeduplicatorWidget::folderRow(QVBoxLayout* layout, const char* name,
                                         const QString& hint, bool extra) {
  auto* row = new QHBoxLayout;
  auto* field = new QLineEdit(form_);
  field->setObjectName(name);
  field->setPlaceholderText(hint);
  field->setAccessibleName(hint);
  field->setClearButtonEnabled(true);
  auto* label = new QLabel(extra ? tr("Compare") : tr("Source"), form_);
  label->setMinimumWidth(label->fontMetrics().horizontalAdvance(tr("Compare")) + 8);
  label->setBuddy(field);
  row->addWidget(label);
  row->addWidget(field, 1);
  auto* browse = button(tr("Browse…"), extra ? "dedupBrowseAgainst" : "dedupBrowse", form_);
  row->addWidget(browse);
  connect(browse, &QPushButton::clicked, this, [this, field, hint] {
    const auto path = QFileDialog::getExistingDirectory(this, hint, field->text());
    if (!path.isEmpty()) field->setText(path);
  });
  if (extra) {
    auto* add = button(tr("Add folder…"), "dedupAdd", form_);
    row->addWidget(add);
    connect(add, &QPushButton::clicked, this, [this] {
      const auto path = QFileDialog::getExistingDirectory(this, tr("Add comparison folder"));
      if (path.isEmpty() || !extra_->findItems(path, Qt::MatchExactly).empty()) return;
      extra_->addItem(path);
      extra_->setCurrentRow(extra_->count() - 1);
      extra_->parentWidget()->show();
      clearReview();
    });
  }
  layout->addLayout(row);
  connect(field, &QLineEdit::textChanged, this, [this] { clearReview(); });
  connect(field, &QLineEdit::returnPressed, this, [this] { if (!busy()) run(false); });
  return field;
}

void DeduplicatorWidget::clearReview() {
  groups_->clear();
  groups_->setEnabled(false);
  pairs_->clear();
  hints_->clear();
  hints_note_->setText(tr("Near matches stay hints. They are never merged or moved."));
  review_ = {};
  triage_.set_rows({});
  triage_.clear_history();
  comparison_->display(nullptr);
  updateButtons();
  status_->setText(tr("Scan to review copies. Files stay in place until confirmation."));
}

bool DeduplicatorWidget::eventFilter(QObject* watched, QEvent* event) {
  if (watched == pairs_ && event->type() == QEvent::KeyPress) {
    keyPressEvent(static_cast<QKeyEvent*>(event));
    if (event->isAccepted()) return true;
  }
  return QWidget::eventFilter(watched, event);
}

void DeduplicatorWidget::keyPressEvent(QKeyEvent* event) {
  std::vector<std::string> selected;
  if (pairs_ && pairs_->currentItem())
    selected.push_back(pairs_->currentItem()->data(Qt::UserRole).toString().toStdString());
  if (rp::dashboard::apply_contact_sheet_key(triage_, event, selected)) {
    populate();
    event->accept();
    return;
  }
  QWidget::keyPressEvent(event);
}

void DeduplicatorWidget::populate() {
  const QSignalBlocker block(groups_);
  groups_->clear();
  pairs_->clear();
  hints_->clear();
  std::vector<rp::dashboard::TriageRow> rows;
  for (std::size_t i = 0; i < review_.pairs().size(); ++i) {
    const auto& pair = review_.pairs()[i];
    rows.push_back({std::to_string(i), "group-" + std::to_string(pair.group),
                    triage_.mark_of(std::to_string(i))});
  }
  triage_.set_rows(std::move(rows));
  groups_->addItem(tr("All groups"), 0);
  std::set<std::size_t> listed;
  for (const auto& pair : review_.pairs()) {
    if (!listed.insert(pair.group).second) continue;
    const auto keeper = QFileInfo(QString::fromStdString(pair.keep.path)).fileName();
    groups_->addItem(tr("Group %1 · %2").arg(pair.group).arg(keeper),
                     static_cast<qulonglong>(pair.group));
  }
  for (const auto& row : triage_.visible_rows()) {
    const auto index = static_cast<std::size_t>(std::stoul(row.id));
    if (index >= review_.pairs().size()) continue;
    const auto& pair = review_.pairs()[index];
    const auto path = QString::fromStdString(pair.copy.path);
    auto label = tr("Group %1 · Exact").arg(pair.group);
    if (row.mark != rp::dashboard::TriageMark::Unmarked)
      label += QString(" · %1").arg(rp::dashboard::triage_mark_label(row.mark));
    auto* item = new QListWidgetItem(label + "\n" + QFileInfo(path).fileName());
    item->setData(Qt::UserRole, QString::fromStdString(row.id));
    item->setToolTip((QString::fromStdString(pair.copy.reason) + "\n" + path).toHtmlEscaped());
    item->setCheckState(review_.selected(index) ? Qt::Checked : Qt::Unchecked);
    pairs_->addItem(item);
  }
  for (std::size_t i = 0; i < review_.hints().size(); ++i) {
    const auto& hint = review_.hints()[i];
    QString distance = tr("distances not in this report");
    QStringList parts;
    if (hint.dhash_bits) parts << tr("dHash %1").arg(*hint.dhash_bits);
    if (hint.phash_bits) parts << tr("pHash %1").arg(*hint.phash_bits);
    if (hint.color_distance) parts << tr("colour %1").arg(*hint.color_distance);
    if (!parts.isEmpty()) distance = parts.join(QStringLiteral(" · "));
    auto* item = new QListWidgetItem(tr("Hint · %1\n%2 ~ %3")
                                         .arg(distance, QFileInfo(QString::fromStdString(hint.a)).fileName(),
                                              QFileInfo(QString::fromStdString(hint.b)).fileName()));
    item->setData(Qt::UserRole, QString::number(static_cast<qulonglong>(i)));
    item->setFlags(item->flags() & ~Qt::ItemIsUserCheckable);
    item->setToolTip((QString::fromStdString(hint.note) + "\n" + QString::fromStdString(hint.a) +
                      "\n" + QString::fromStdString(hint.b))
                         .toHtmlEscaped());
    hints_->addItem(item);
  }
  if (review_.hints().empty())
    hints_note_->setText(tr("Near matches stay hints. They are never merged or moved."));
  else if (review_.distances_missing())
    hints_note_->setText(tr("Near matches are hints and are never merged. This scan did not send distances."));
  else
    hints_note_->setText(tr("Near matches are hints with distances. They are never merged or moved."));
  groups_->setCurrentIndex(0);
  groups_->setEnabled(groups_->count() > 2);
  int restore = 0;
  const std::string focused = triage_.focused_id();
  for (int i = 0; i < pairs_->count(); ++i) {
    if (pairs_->item(i)->data(Qt::UserRole).toString().toStdString() == focused) {
      restore = i;
      break;
    }
  }
  if (pairs_->count()) pairs_->setCurrentRow(restore);
  updateButtons();
}

void DeduplicatorWidget::chooseAll(bool enabled) {
  const QSignalBlocker block(pairs_);
  for (int i = 0; i < pairs_->count(); ++i) {
    const auto index = pairs_->item(i)->data(Qt::UserRole).toString().toULongLong();
    if (review_.choose(index, enabled))
      pairs_->item(i)->setCheckState(enabled ? Qt::Checked : Qt::Unchecked);
  }
  updateButtons();
}

void DeduplicatorWidget::updateButtons() {
  const auto count = review_.count();
  const bool has_keepers = !review_.pairs().empty();
  all_->setEnabled(!review_.pairs().empty());
  clear_->setEnabled(count > 0);
  move_->setEnabled(count > 0);
  move_->setText(tr("Set aside selected copies (%1)…").arg(count));
  if (send_stitch_) send_stitch_->setEnabled(has_keepers && !busy());
  if (send_dataset_) send_dataset_->setEnabled(has_keepers && !busy());
}

void DeduplicatorWidget::set_source_folder(const QString& path) {
  if (folder_) folder_->setText(path.trimmed());
}

void DeduplicatorWidget::set_compare_folder(const QString& path) {
  if (against_) against_->setText(path.trimmed());
}

QString DeduplicatorWidget::source_folder() const {
  return folder_ ? folder_->text().trimmed() : QString();
}

QString DeduplicatorWidget::compare_folder() const {
  return against_ ? against_->text().trimmed() : QString();
}

void DeduplicatorWidget::set_review(Review review) {
  clearReview();
  review_ = std::move(review);
  populate();
}

std::string DeduplicatorWidget::build_keepers_manifest_json(std::string* error) const {
  return build_keepers_manifest_json_from_review(review_, error);
}

bool DeduplicatorWidget::send_keepers_to(const std::string& target_screen) {
  std::string err;
  const std::string manifest = build_keepers_manifest_json(&err);
  if (manifest.empty()) {
    const QString msg = QString::fromStdString(err.empty() ? "No keepers to send." : err);
    status_->setText(msg);
    if (status_cb_) status_cb_(msg.toStdString());
    return false;
  }
  if (handoff_cb_) handoff_cb_(target_screen, manifest);
  return true;
}

void DeduplicatorScreen::attach(const ScreenContext& ctx) {
  ctx_ = ctx;
  widget_->set_status_handler([this](const std::string& msg) {
    if (ctx_.set_status) ctx_.set_status(msg);
  });
  widget_->set_keepers_handoff_handler(
      [this](const std::string& target_screen, const std::string& manifest_json) {
        if (!ctx_.navigate) return;
        NavigationRequest req{target_screen, {{"manifest_json", manifest_json},
                                              {"source", "deduplicator"}}};
        if (target_screen == "stitch") req.params["mode"] = "panorama";
        ctx_.navigate(req);
      });
}

std::vector<ShortcutHint> DeduplicatorScreen::shortcuts() const {
  return rp::dashboard::contact_sheet_shortcuts("Deduplicator");
}

void DeduplicatorScreen::on_activated(const NavigationRequest& request) {
  for (const char* key : {"folder", "path", "dir"}) {
    auto it = request.params.find(key);
    if (it != request.params.end() && !it->second.empty()) {
      widget_->set_source_folder(QString::fromStdString(it->second));
      break;
    }
  }
  auto cmp = request.params.find("against");
  if (cmp != request.params.end() && !cmp->second.empty()) {
    widget_->set_compare_folder(QString::fromStdString(cmp->second));
  }
}

void DeduplicatorWidget::finish(const QString& message) {
  running_ = false;
  progress_->hide();
  cancel_->hide();
  form_->setEnabled(true);
  scan_->setEnabled(true);
  scan_->setText(tr("Scan folders"));
  status_->setText(message);
}

bool DeduplicatorWidget::confirm() {
  QJsonArray paths;
  for (const auto& path : review_.paths()) paths.append(QString::fromStdString(path));
  if (paths.isEmpty()) return false;
  QMessageBox confirm(QMessageBox::Question, tr("Confirm set aside"),
                      paths.size() == 1
                          ? tr("Move this copy to _dupes beside the file?")
                          : tr("Move %1 selected copies to _dupes beside each file?").arg(paths.size()),
                      QMessageBox::Yes | QMessageBox::No, this);
  confirm.setInformativeText(tr("Review paths in Details. The selection can include comparison "
                                "folders. Catalog links stay unchanged."));
  confirm.setDefaultButton(QMessageBox::No);
  confirm.setEscapeButton(QMessageBox::No);
  confirm.setDetailedText(QString::fromUtf8(QJsonDocument(paths).toJson()));
  // Avoid laying out thousands of paths until the user expands details.
  if (paths.size() <= 100) {
    for (auto* action : confirm.buttons())
      if (confirm.buttonRole(action) == QMessageBox::ActionRole) action->click();
  }
  return confirm.exec() == QMessageBox::Yes;
}

void DeduplicatorWidget::run(bool apply) {
  if (busy()) return;
  const auto folder = folder_->text();
  QStringList others;
  if (!against_->text().isEmpty()) others << against_->text();
  for (int i = 0; i < extra_->count(); ++i) others << extra_->item(i)->text();
  for (const auto& path : QStringList{folder} + others) {
    if (!QDir::isAbsolutePath(path))
      return finish(tr("Choose absolute folder paths."));
  }
  std::error_code ec;
  const auto app = resolve_repo_root(QCoreApplication::applicationDirPath().toStdString(),
                                     fs::current_path(ec));
  const auto host = resolve_host_root(app);
  if (host.empty() || !fs::is_regular_file(host / "pipeline/src/web/crawl_dedup.py", ec))
    return finish(tr("Could not locate the Rogue Play deduplicator."));
  auto python = qEnvironmentVariable("ROGUE_PLAY_PIPELINE_PYTHON").trimmed();
  if (python.isEmpty()) {
    const auto local = host / ".venv/bin/python";
    python = fs::is_regular_file(local, ec) ? QString::fromStdString(local.string()) : "python3";
  }
  QStringList args{"-m", "pipeline.src.web.crawl_dedup", folder};
  for (const auto& path : others) args << "--against" << path;
  args << "--progress";
  if (apply && !confirm()) return;
  selected_ = apply ? int(review_.count()) : 0;
  auto selection = std::move(review_);
  clearReview();
  running_ = true;
  moving_ = apply;
  cancelled_ = false;
  pending_.clear();
  errors_.clear();
  form_->setEnabled(false);
  scan_->setEnabled(!modal_);
  if (!modal_) scan_->setText(apply ? tr("Cancel move") : tr("Cancel scan"));
  cancel_->setVisible(modal_);
  cancel_->setEnabled(true);
  progress_->setRange(0, 0);
  progress_->show();
  status_->setText(apply ? tr("Preparing selected copies…") : tr("Scanning folders…"));
  auto env = QProcessEnvironment::systemEnvironment();
  env.remove("CA_DASHBOARD_TOKEN");
  env.remove("PYTHONPATH");
  env.insert("PYTHONDONTWRITEBYTECODE", "1");
  worker_.setProcessEnvironment(env);
  worker_.setWorkingDirectory(QString::fromStdString(host.string()));
  if (!apply) {
    worker_.start(python, args);
    worker_.closeWriteChannel();
    return;
  }
  args << "--move-selected" << "-";
  auto payload = std::make_shared<QByteArray>();
  auto* prepare = QThread::create([selection = std::move(selection), payload] {
    *payload = QByteArray::fromStdString(selection.payload());
  });
  connect(prepare, &QThread::finished, prepare, &QObject::deleteLater);
  connect(prepare, &QThread::finished, this, [this, python, args, payload] {
    if (cancelled_) return finish(tr("Cancelled — 0 moved, %1 remaining").arg(selected_));
    worker_.start(python, args);
    worker_.write(*payload);
    worker_.closeWriteChannel();
  });
  prepare->start();
}
}  // namespace rp::dashboard::deduplicator
