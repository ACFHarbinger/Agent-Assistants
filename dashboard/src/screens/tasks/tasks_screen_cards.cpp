#include "tasks_screen.hpp"

#include <QApplication>
#include <QScrollBar>
#include <QButtonGroup>
#include <QCheckBox>
#include <QDialog>
#include <QKeyEvent>
#include <QLabel>
#include <QMouseEvent>
#include <QPixmap>
#include <QRegularExpression>
#include <QScreen>
#include <QVBoxLayout>
#include <QClipboard>
#include <QFrame>
#include <QGridLayout>
#include <QGroupBox>
#include <QGuiApplication>
#include <QHBoxLayout>
#include <QKeySequence>
#include <QLineEdit>
#include <QPlainTextEdit>
#include <QRadioButton>
#include <QSet>
#include <QShortcut>
#include <QTextBrowser>
#include <QTimer>
#include <QUrl>

#include <algorithm>
#include <set>

#include "core/json/json_lite.hpp"
#include "ui/theme/theme_metrics.hpp"

#include "tasks_screen_detail.hpp"

namespace rp::dashboard::tasks {

QWidget* TasksWidget::build_attachments(const Task& task, QWidget* card) {
  auto* box = new QWidget(card);
  auto* layout = new QVBoxLayout(box);
  layout->setContentsMargins(0, 0, 0, 0);
  auto* grid = new QGridLayout();
  layout->addLayout(grid);
  constexpr int kColumns = 4;
  grid->setColumnStretch(kColumns, 1);
  QList<QPair<QString, QString>> pictures;
  QStringList others;
  for (const auto& attachment : task.attachments) {
    const QString name = QString::fromStdString(attachment.name);
    const QString file = QString::fromStdString(attachment.file);
    if (!file.isEmpty() && is_image_file(name)) pictures.append({file, name});
    else others << name;
  }

  // Keep the first render cheap even when a review has dozens of plates.
  // Later images are just as inspectable as the first eight.
  if (!pictures.isEmpty()) {
    auto* more = new QPushButton(box);
    more->setObjectName("taskMoreImages");
    layout->addWidget(more, 0, Qt::AlignLeft);
    auto append = [this, box, grid, more, pictures, id = task.id, next = 0]() mutable {
      const int total = static_cast<int>(pictures.size());
      const int end = std::min(std::max(next + kThumbsPerCard, expanded_images_[id]), total);
      for (; next < end; ++next) {
        const auto& [file, name] = pictures.at(next);
        auto* cell = new QVBoxLayout();
        auto* thumb = new TaskImage(file, name, kThumbBound, images_, box);
        thumb->setFixedSize(kThumbBound);
        thumb->setAlignment(Qt::AlignCenter);
        cell->addWidget(thumb);
        auto* caption = new QLabel(box);
        caption->setObjectName("mutedLabel");
        caption->setTextFormat(Qt::PlainText);
        caption->setText(caption->fontMetrics().elidedText(name, Qt::ElideMiddle, kThumbBound.width()));
        caption->setToolTip(name);
        cell->addWidget(caption);
        grid->addLayout(cell, next / kColumns, next % kColumns, Qt::AlignLeft | Qt::AlignTop);
      }
      expanded_images_[id] = next;
      more->setVisible(next < total);
      more->setText(tr("Show more images (%1 remaining)").arg(total - next));
    };
    append();
    connect(more, &QPushButton::clicked, box, [this, append]() mutable {
      auto* bar = scroll_ ? scroll_->verticalScrollBar() : nullptr;
      const int place = bar ? bar->value() : 0;
      append();
      request_images(true);
      if (bar) bar->setValue(place);
    });
  }

  if (!others.isEmpty()) {
    auto* list = new QLabel(box);
    list->setObjectName("mutedLabel");
    list->setTextFormat(Qt::PlainText);
    list->setWordWrap(true);
    list->setText(QStringLiteral("Attached: %1").arg(others.join(QStringLiteral(" · "))));
    layout->addWidget(list);
  }
  return box;
}

void TasksWidget::rebuild_cards(bool keep_place) {
  // Sample when the response arrives. The user may have kept scrolling
  // since pressing Start, and the task may be moving to a different group.
  auto* bar = scroll_->verticalScrollBar();
  const int position = keep_place ? bar->value() : 0;
  scroll_anchor_.clear();
  // Keep the original reading order across section boundaries. Several cards
  // can leave the queue together, and a moved card can reappear further down.
  std::map<std::pair<std::string, TaskStatus>, std::size_t> candidates;
  if (position > 0) {
    for (const Card& card : cards_) {
      if (candidates.empty()) {
        const int y = card.widget->mapTo(cards_host_, QPoint()).y();
        if (y + card.widget->height() <= position) continue;
        anchor_offset_ = position - y;
      }
      candidates.emplace(std::make_pair(card.id, card.status), candidates.size());
    }
  }
  // Otherwise deleting the focused button transfers focus to an unrelated
  // card, which QScrollArea automatically brings into view.
  if (cards_host_->isAncestorOf(QApplication::focusWidget())) scroll_->setFocus();
  cards_.clear();
  // What was asked for belongs to the cards about to be deleted.
  images_->drop_waiting();
  note_readers_.clear();
  while (QLayoutItem* item = cards_layout_->takeAt(0)) {
    if (QWidget* w = item->widget()) {
      w->hide();
      w->deleteLater();
    }
    delete item;
  }

  summary_badge_->setText(QString("%1 pending · %2 open · %3 unread")
                              .arg(list_.pending)
                              .arg(list_.open)
                              .arg(list_.unread));
  mark_all_read_btn_->setVisible(list_.unread > 0);

  const QString status_flt = status_filter_combo_ ? status_filter_combo_->currentData().toString()
                                                  : QStringLiteral("all");
  const bool unread_only = unread_only_check_ && unread_only_check_->isChecked();
  const QString query = search_edit_ ? search_edit_->text().trimmed().toLower() : QString();
  const QString sort_order = sort_combo_ ? sort_combo_->currentData().toString()
                                         : QStringLiteral("newest");

  std::vector<Task> filtered_tasks;
  filtered_tasks.reserve(list_.tasks.size());
  for (const auto& t : list_.tasks) {
    if (unread_only && !t.is_unread()) continue;
    if (!query.isEmpty()) {
      const QString hay = QString::fromStdString(
                              t.title + " " + t.description + " " + t.where + " " + t.created_by)
                              .toLower();
      if (!hay.contains(query)) continue;
    }
    filtered_tasks.push_back(t);
  }
  if (sort_order == "oldest") {
    std::stable_sort(filtered_tasks.begin(), filtered_tasks.end(),
                     [](const Task& a, const Task& b) { return a.created_at < b.created_at; });
  } else if (sort_order == "title_asc") {
    std::stable_sort(filtered_tasks.begin(), filtered_tasks.end(), [](const Task& a, const Task& b) {
      return QString::fromStdString(a.title).toLower() < QString::fromStdString(b.title).toLower();
    });
  } else {
    std::stable_sort(filtered_tasks.begin(), filtered_tasks.end(),
                     [](const Task& a, const Task& b) { return a.created_at > b.created_at; });
  }

  const auto groups = group_tasks_by_status(filtered_tasks);
  size_t visible_count = 0;
  for (TaskStatus status : all_task_statuses()) {
    if (status_flt != "all" && QString::fromStdString(to_string(status)) != status_flt) {
      continue;
    }
    const auto& bucket = groups.at(status);
    visible_count += bucket.size();
    auto* section = new QGroupBox(
        QString("%1 (%2)").arg(QString::fromStdString(status_label(status)), QString::number(bucket.size())),
        cards_host_);
    auto* sl = new QVBoxLayout(section);
    ui::theme_gaps(section, sl, "space_md");

    if (bucket.empty()) {
      auto* none = new QLabel("None.", section);
      none->setObjectName("mutedLabel");
      sl->addWidget(none);
    }

    for (const auto& task : bucket) {
      auto* card = new QFrame(section);
      cards_.push_back({task.id, task.status, card});
      card->setFrameShape(QFrame::StyledPanel);
      auto* cl = new QVBoxLayout(card);
      ui::theme_gaps(card, cl, "space_sm");

      // Header row.
      auto* head = new QHBoxLayout();
      auto* title_lbl = new QLabel(QString("<b>%1</b>").arg(QString::fromStdString(task.title).toHtmlEscaped()), card);
      title_lbl->setWordWrap(true);
      head->addWidget(title_lbl, 1);
      if (task.is_unread()) {
        auto* unread_lbl = new QLabel("Unread", card);
        unread_lbl->setStyleSheet("color: #f39c12; font-weight: bold;");
        head->addWidget(unread_lbl);
      }
      cl->addLayout(head);

      QString meta = QString("by %1 · %2")
                         .arg(QString::fromStdString(task.created_by),
                              QString::fromStdString(task.created_at));
      if (!task.where.empty()) meta += QString(" · %1").arg(QString::fromStdString(task.where));
      auto* meta_lbl = new QLabel(meta, card);
      meta_lbl->setObjectName("mutedLabel");
      cl->addWidget(meta_lbl);

      if (!task.description.empty()) {
        auto* desc_lbl = new QLabel(QString::fromStdString(task.description), card);
        desc_lbl->setWordWrap(true);
        cl->addWidget(desc_lbl);
      }

      if (!task.attachments.empty()) cl->addWidget(build_attachments(task, card));

      // Inline markdown + ```ask note board.
      if (task.doc.has_value()) {
        const bool shown = is_note_open(task);
        auto* note_bar = new QHBoxLayout();
        const bool answered = task.answers.has_value() && task.answers->submitted_at.has_value();
        const QString toggle_text =
            shown ? "Hide note" : (answered ? "Read note / edit answers" : "Read note and answer");
        auto* toggle_btn = new QPushButton(toggle_text, card);
        toggle_btn->setObjectName(QStringLiteral("taskNoteToggle"));
        const size_t qcount = task.doc->questions.size();
        const QString qbadge = QString("%1 question%2%3")
                                   .arg(qcount)
                                   .arg(QString(qcount == 1 ? "" : "s"),
                                        QString(answered ? " · answered" : ""));
        note_bar->addWidget(toggle_btn);
        note_bar->addWidget(new QLabel(qbadge, card));
        note_bar->addStretch(1);
        cl->addLayout(note_bar);

        const std::string note_id = task.id;
        connect(toggle_btn, &QPushButton::clicked, this, [this, note_id]() { toggle_note(note_id); });

        if (shown) {
          auto* reader = new NoteReaderWidget(task, api_.client(), card, images_);
          reader->setObjectName(QStringLiteral("taskNoteReader"));
          note_readers_[task.id] = reader;
          connect(reader, &NoteReaderWidget::answers_submitted, this, [this](const QString&) {
            if (status_cb_) status_cb_("Task answers submitted.");
            reload();
          });
          cl->addWidget(reader);
        }
      }

      // Last note + items summary.
      const std::string ln = task.last_note();
      if (!ln.empty()) {
        auto* ln_lbl = new QLabel(
            QString("<b>Note</b> — %1").arg(QString::fromStdString(ln).toHtmlEscaped()), card);
        ln_lbl->setWordWrap(true);
        cl->addWidget(ln_lbl);
      }

      if (!task.items.empty()) {
        QStringList parts;
        for (const auto& it : task.items) parts << QString::fromStdString(it.display_label());
        auto* items_lbl = new QLabel(parts.join(" · "), card);
        items_lbl->setWordWrap(true);
        items_lbl->setObjectName("mutedLabel");
        cl->addWidget(items_lbl);
      }

      // Per-task note draft input.
      auto* note_edit = new QLineEdit(card);
      note_edit->setObjectName(QStringLiteral("taskNoteDraft"));
      note_edit->setPlaceholderText("Optional note for a status change");
      if (auto it = note_drafts_.find(task.id); it != note_drafts_.end()) {
        note_edit->setText(QString::fromStdString(it->second));
      }
      const std::string tid = task.id;
      connect(note_edit, &QLineEdit::textChanged, this, [this, tid](const QString& text) {
        note_drafts_[tid] = text.toStdString();
      });
      cl->addWidget(note_edit);

      // Action buttons.
      auto* actions = new QHBoxLayout();
      const Task task_copy = task;
      if (!task.link.empty() && !task.doc.has_value()) {
        auto* go_btn = new QPushButton("Go", card);
        connect(go_btn, &QPushButton::clicked, this, [this, task_copy]() { handle_go(task_copy); });
        actions->addWidget(go_btn);
      }
      if (can_transition(task.status, TaskStatus::InProgress)) {
        auto* start_btn = new QPushButton("Start", card);
        connect(start_btn, &QPushButton::clicked, this, [this, task_copy, note_edit]() {
          patch_task(task_copy, TaskStatus::InProgress, note_edit->text().toStdString(), std::nullopt);
        });
        actions->addWidget(start_btn);
      }
      if (can_transition(task.status, TaskStatus::Done)) {
        auto* done_btn = new QPushButton("Done", card);
        connect(done_btn, &QPushButton::clicked, this, [this, task_copy, note_edit]() {
          patch_task(task_copy, TaskStatus::Done, note_edit->text().toStdString(), std::nullopt);
        });
        actions->addWidget(done_btn);
      }
      if (can_transition(task.status, TaskStatus::Rejected)) {
        auto* rej_btn = new QPushButton("Reject", card);
        connect(rej_btn, &QPushButton::clicked, this, [this, task_copy, note_edit]() {
          patch_task(task_copy, TaskStatus::Rejected, note_edit->text().toStdString(), std::nullopt);
        });
        actions->addWidget(rej_btn);
      }
      if (can_transition(task.status, TaskStatus::Pending)) {
        auto* reopen_btn = new QPushButton("Reopen", card);
        connect(reopen_btn, &QPushButton::clicked, this, [this, task_copy, note_edit]() {
          patch_task(task_copy, TaskStatus::Pending, note_edit->text().toStdString(), std::nullopt);
        });
        actions->addWidget(reopen_btn);
      }
      if (task.is_unread()) {
        auto* read_btn = new QPushButton("Mark read", card);
        connect(read_btn, &QPushButton::clicked, this, [this, task_copy]() {
          patch_task(task_copy, std::nullopt, "", true);
        });
        actions->addWidget(read_btn);
      }
      actions->addStretch(1);
      cl->addLayout(actions);

      if (!task.history.empty()) {
        QStringList hist_lines;
        for (const auto& ev : task.history) {
          QString line = QString("%1 · %2")
                             .arg(QString::fromStdString(status_label(parse_task_status(ev.status))),
                                  QString::fromStdString(ev.at));
          if (!ev.note.empty()) line += QString(" — %1").arg(QString::fromStdString(ev.note));
          hist_lines << line;
        }
        auto* hist_lbl = new QLabel(hist_lines.join("\n"), card);
        hist_lbl->setObjectName("mutedLabel");
        hist_lbl->setWordWrap(true);
        cl->addWidget(hist_lbl);
      }

      sl->addWidget(card);
    }

    cards_layout_->addWidget(section);
    section->show();
  }
  cards_layout_->addStretch(1);

  if (filter_count_label_) {
    filter_count_label_->setText(
        QString("Showing %1 of %2 tasks").arg(visible_count).arg(list_.tasks.size()));
  }
  if (reset_filters_btn_) {
    const bool filters_active = (status_flt != "all") || unread_only || !query.isEmpty();
    const bool hides_tasks = visible_count < list_.tasks.size();
    reset_filters_btn_->setVisible(filters_active || hides_tasks);
  }

  // Lay out all groups together, without a frame with an empty scroll range.
  // If the top card has moved or dropped out, keep the same spot in the queue.
  cards_layout_->activate();
  bar->setValue(position);
  if (!candidates.empty()) {
    auto rank = candidates.size();
    for (const Card& card : cards_) {
      const auto it = candidates.find({card.id, card.status});
      if (it == candidates.end() || it->second >= rank) continue;
      rank = it->second;
      scroll_anchor_ = card.widget;
      if (rank == 0) break;
    }
    // A tall review can span several screens. When it leaves, the old
    // pixel offset alone could skip an entire page of unreviewed tasks.
    if (rank > 0) anchor_offset_ = std::min(anchor_offset_, 0);
    expected_scroll_ = bar->value();
    QTimer::singleShot(0, this, &TasksWidget::restore_place);
  }
  request_images(true);
  QTimer::singleShot(0, this, [this]() { request_images(true); });
}

void TasksWidget::reset_filters() {
  restoring_layout_ = true;
  if (status_filter_combo_) status_filter_combo_->setCurrentIndex(0);
  if (unread_only_check_) unread_only_check_->setChecked(false);
  if (search_edit_) search_edit_->clear();
  restoring_layout_ = false;
  rp::dashboard::common::LayoutStore::save_filter_string("tasks", "status", "all");
  rp::dashboard::common::LayoutStore::save_filter_bool("tasks", "unread_only", false);
  rp::dashboard::common::LayoutStore::save_filter_string("tasks", "search", "");
  rebuild_cards(false);
}

void TasksWidget::reset_layout_state() {
  restoring_layout_ = true;
  if (status_filter_combo_) status_filter_combo_->setCurrentIndex(0);
  if (unread_only_check_) unread_only_check_->setChecked(false);
  if (search_edit_) search_edit_->clear();
  if (sort_combo_) sort_combo_->setCurrentIndex(0);
  restoring_layout_ = false;
  rebuild_cards(false);
}

QString TasksWidget::current_status_filter() const {
  return status_filter_combo_ ? status_filter_combo_->currentData().toString() : QStringLiteral("all");
}
bool TasksWidget::current_unread_only() const {
  return unread_only_check_ && unread_only_check_->isChecked();
}
QString TasksWidget::current_search_filter() const {
  return search_edit_ ? search_edit_->text() : QString();
}
QString TasksWidget::current_sort_order() const {
  return sort_combo_ ? sort_combo_->currentData().toString() : QStringLiteral("newest");
}
QString TasksWidget::filtered_count_text() const {
  return filter_count_label_ ? filter_count_label_->text() : QString();
}
bool TasksWidget::is_reset_filters_visible() const {
  return reset_filters_btn_ && !reset_filters_btn_->isHidden();
}
void TasksWidget::set_filters_and_sort(const QString& status, bool unread_only,
                                       const QString& search, const QString& sort_order) {
  if (int idx = status_filter_combo_->findData(status); idx >= 0) {
    status_filter_combo_->setCurrentIndex(idx);
  }
  unread_only_check_->setChecked(unread_only);
  search_edit_->setText(search);
  if (int idx = sort_combo_->findData(sort_order); idx >= 0) sort_combo_->setCurrentIndex(idx);
}

TasksScreen::TasksScreen(QWidget* parent) : widget_(new TasksWidget(parent)) {}

rp::dashboard::ScreenDescriptor TasksScreen::descriptor() const {
  return {"tasks", "Tasks", "Art Review",
          "Overseer task queue: pending, in progress, done, rejected, and ask-block answers"};
}

void TasksScreen::attach(const rp::dashboard::ScreenContext& ctx) {
  ctx_ = ctx;
  widget_->set_api_client(ctx.api);
  if (ctx.navigate) {
    widget_->set_navigate_callback([nav = ctx.navigate](const std::string& uri) {
      nav(parse_local_nav_uri(uri));
    });
  }
  if (ctx.set_status) {
    widget_->set_status_callback(ctx.set_status);
  }
}

void TasksScreen::on_activated(const rp::dashboard::NavigationRequest& request) {
  if (auto it = request.params.find("open"); it != request.params.end() && !it->second.empty()) {
    widget_->set_open_task_id(it->second);
  }
  widget_->reload();
}

std::vector<rp::dashboard::ScreenCommand> TasksScreen::commands() {
  if (!widget_) return {};
  return {
      {"tasks.reload", "Reload Tasks", "Tasks", "F5", "refresh queue pending unread",
       [this]() { if (widget_) widget_->reload(); }},
      {"tasks.mark_all_read", "Mark All Tasks Read", "Tasks", "", "read seen clear unread",
       [this]() { if (widget_) widget_->mark_all_read_now(); }},
  };
}

void TasksScreen::on_layout_reset() {
  if (widget_) widget_->reset_layout_state();
}

}  // namespace rp::dashboard::tasks
