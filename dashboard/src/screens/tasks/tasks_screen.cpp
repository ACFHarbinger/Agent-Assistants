#include "tasks_screen.hpp"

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

// ===========================================================================
// NoteReaderWidget
// ===========================================================================

NoteReaderWidget::NoteReaderWidget(const Task& task,
                                   rp::dashboard::ApiClient* api,
                                   QWidget* parent,
                                   TaskImageLoader* images)
    : QWidget(parent),
      task_(task),
      api_(api),
      images_(images ? images : new TaskImageLoader(this)) {
  if (task_.answers.has_value()) {
    values_ = task_.answers->values;
    if (task_.answers->submitted_at.has_value()) {
      status_text_ = QString("Submitted %1").arg(QString::fromStdString(*task_.answers->submitted_at));
    } else if (task_.answers->saved_at.has_value()) {
      status_text_ = QString("Saved %1").arg(QString::fromStdString(*task_.answers->saved_at));
    }
  }

  autosave_timer_ = new QTimer(this);
  autosave_timer_->setSingleShot(true);
  autosave_timer_->setInterval(700);
  connect(autosave_timer_, &QTimer::timeout, this, [this]() { save_answers(false); });

  auto* outer = new QVBoxLayout(this);
  ui::theme_gaps(this, outer, "space_md", {"space_md"});

  content_layout_ = new QVBoxLayout();
  ui::theme_gaps(this, content_layout_, "space_md");
  outer->addLayout(content_layout_);

  // Footer controls.
  auto* footer = new QHBoxLayout();
  ui::theme_gaps(this, footer, "space_md");
  progress_badge_ = new QLabel(this);
  missing_label_ = new QLabel(this);
  missing_label_->setStyleSheet("color: #f39c12;");
  status_label_ = new QLabel(status_text_, this);
  status_label_->setObjectName("mutedLabel");
  copy_btn_ = new QPushButton("Copy answers", this);
  edit_btn_ = new QPushButton("Edit answers", this);
  submit_btn_ = new QPushButton("Submit answers", this);

  footer->addWidget(progress_badge_);
  footer->addWidget(missing_label_);
  footer->addWidget(status_label_);
  footer->addStretch(1);
  footer->addWidget(copy_btn_);
  footer->addWidget(edit_btn_);
  footer->addWidget(submit_btn_);
  outer->addLayout(footer);

  error_label_ = new QLabel(this);
  error_label_->setStyleSheet("color: #eb3b5a;");
  error_label_->setWordWrap(true);
  error_label_->hide();
  outer->addWidget(error_label_);

  connect(copy_btn_, &QPushButton::clicked, this, [this]() {
    if (!task_.doc.has_value()) return;
    const std::string text = format_answers_summary(*task_.doc, values_);
    if (QClipboard* cb = QGuiApplication::clipboard()) {
      cb->setText(QString::fromStdString(text));
      status_label_->setText("Copied answers");
    }
  });
  connect(edit_btn_, &QPushButton::clicked, this, [this]() {
    editing_ = true;
    rebuild();
  });
  connect(submit_btn_, &QPushButton::clicked, this, &NoteReaderWidget::submit_now);

  rebuild();
}

bool NoteReaderWidget::is_submitted_locked() const {
  return task_.answers.has_value() && task_.answers->submitted_at.has_value() && !editing_;
}

void NoteReaderWidget::set_answer_value(const std::string& qid, std::optional<AnswerValue> value) {
  if (value.has_value()) {
    values_[qid] = std::move(*value);
  } else {
    values_.erase(qid);
  }
  update_footer();
  schedule_autosave();
}

void NoteReaderWidget::submit_now() {
  autosave_timer_->stop();
  save_answers(true);
}

void NoteReaderWidget::schedule_autosave() {
  if (!api_) return;
  autosave_timer_->start();
}

void NoteReaderWidget::save_answers(bool submit) {
  if (!task_.doc.has_value() || !api_) return;
  if (submit) {
    const auto missing = missing_required_ids(*task_.doc, values_);
    if (!missing.empty()) {
      error_label_->setText("Answer the required questions first.");
      error_label_->show();
      return;
    }
  }
  error_label_->hide();
  const std::string body = build_answers_payload(*task_.doc, values_, submit);
  const QString path = QString("/tasks/%1/answers").arg(QString::fromStdString(task_.id));
  rp::dashboard::ApiRequest request;
  request.verb = "PUT";
  request.path = path;
  request.body = QByteArray::fromStdString(body);
  request.content_type = "application/json";
  api_->send(request, this, [this, submit](const rp::dashboard::ApiResponse& reply) {
    const QByteArray& raw = reply.raw_body;
    if (reply.ok) {
      Task updated;
      if (parse_task_json(std::string_view(raw.constData(), raw.size()), updated)) {
        task_ = std::move(updated);
      }
      if (submit) {
        editing_ = false;
        const QString stamp =
            (task_.answers && task_.answers->submitted_at)
                ? QString::fromStdString(*task_.answers->submitted_at)
                : "";
        status_text_ = QString("Submitted %1").arg(stamp).trimmed();
        status_label_->setText(status_text_);
        rebuild();
        emit answers_submitted(QString::fromStdString(task_.id));
      } else {
        const QString stamp =
            (task_.answers && task_.answers->saved_at)
                ? QString::fromStdString(*task_.answers->saved_at)
                : "";
        status_text_ = QString("Saved %1").arg(stamp).trimmed();
        status_label_->setText(status_text_);
      }
      emit status_changed(status_text_);
    } else {
      error_label_->setText(reply.error);
      error_label_->show();
    }
  });
}

void NoteReaderWidget::rebuild() {
  while (QLayoutItem* item = content_layout_->takeAt(0)) {
    if (QWidget* w = item->widget()) w->deleteLater();
    delete item;
  }

  if (!task_.doc.has_value()) {
    update_footer();
    return;
  }

  const NoteDoc& doc = *task_.doc;
  std::map<std::string, const NoteQuestion*> by_id;
  for (const auto& q : doc.questions) {
    by_id[q.id] = &q;
  }
  const bool locked = is_submitted_locked();

  auto add_question_card = [&](const NoteQuestion& q) {
    auto* box = new QGroupBox(QString::fromStdString(q.prompt), this);
    box->setProperty("question_id", QString::fromStdString(q.id));
    box->setEnabled(!locked);
    auto* ql = new QVBoxLayout(box);
    ui::theme_gaps(box, ql, "space_sm");

    const QString meta = QString("%1%2")
                             .arg(QString::fromStdString(question_kind_label(q.type)),
                                  QString(q.required ? " · Required" : " · Optional"));
    auto* meta_lbl = new QLabel(meta, box);
    meta_lbl->setObjectName("mutedLabel");
    ql->addWidget(meta_lbl);

    if (!q.hint.empty()) {
      auto* hint_lbl = new QLabel(QString::fromStdString(q.hint), box);
      hint_lbl->setWordWrap(true);
      hint_lbl->setObjectName("mutedLabel");
      ql->addWidget(hint_lbl);
    }

    auto existing_it = values_.find(q.id);
    const AnswerValue* existing = (existing_it != values_.end()) ? &existing_it->second : nullptr;
    const std::string qid = q.id;

    switch (q.type) {
      case QuestionType::Single: {
        auto* grp = new QButtonGroup(box);
        QPlainTextEdit* other_edit = nullptr;
        if (q.allow_other) {
          other_edit = new QPlainTextEdit(box);
          other_edit->setPlaceholderText("Write your own answer");
          other_edit->setMaximumHeight(64);
        }
        for (const auto& opt : q.options) {
          auto* rb = new QRadioButton(QString::fromStdString(opt), box);
          grp->addButton(rb);
          if (existing && existing->single_choice == opt) rb->setChecked(true);
          ql->addWidget(rb);
          connect(rb, &QRadioButton::toggled, this, [this, qid, opt, other_edit](bool checked) {
            if (!checked) return;
            if (other_edit) other_edit->setVisible(false);
            set_answer_value(qid, AnswerValue::make_single(opt, ""));
          });
        }
        if (q.allow_other) {
          auto* other_rb = new QRadioButton(QString::fromStdString(q.other_label), box);
          grp->addButton(other_rb);
          const bool other_sel = existing && existing->single_choice == kOtherChoice;
          other_rb->setChecked(other_sel);
          ql->addWidget(other_rb);

          if (other_sel) other_edit->setPlainText(QString::fromStdString(existing->other_text));
          other_edit->setVisible(other_sel);
          ql->addWidget(other_edit);

          connect(other_rb, &QRadioButton::toggled, this, [this, qid, other_edit](bool checked) {
            other_edit->setVisible(checked);
            if (checked) {
              set_answer_value(qid,
                               AnswerValue::make_single(kOtherChoice,
                                                        other_edit->toPlainText().toStdString()));
            }
          });
          connect(other_edit, &QPlainTextEdit::textChanged, this, [this, qid, other_rb, other_edit]() {
            if (other_rb->isChecked()) {
              set_answer_value(qid,
                               AnswerValue::make_single(kOtherChoice,
                                                        other_edit->toPlainText().toStdString()));
            }
          });
        }
        break;
      }

      case QuestionType::Multi: {
        auto* checks = new std::vector<std::pair<std::string, QCheckBox*>>();
        QPlainTextEdit* other_edit = nullptr;
        for (const auto& opt : q.options) {
          auto* cb = new QCheckBox(QString::fromStdString(opt), box);
          if (existing &&
              std::find(existing->choices.begin(), existing->choices.end(), opt) !=
                  existing->choices.end()) {
            cb->setChecked(true);
          }
          ql->addWidget(cb);
          checks->emplace_back(opt, cb);
        }
        if (q.allow_other) {
          other_edit = new QPlainTextEdit(box);
          other_edit->setPlaceholderText(
              QString::fromStdString(q.other_label + " (optional)"));
          other_edit->setMaximumHeight(64);
          if (existing) other_edit->setPlainText(QString::fromStdString(existing->other_text));
          ql->addWidget(other_edit);
        }

        auto sync_multi = [this, qid, checks, other_edit]() {
          std::vector<std::string> selected;
          for (const auto& kv : *checks) {
            if (kv.second->isChecked()) selected.push_back(kv.first);
          }
          const std::string other = other_edit ? other_edit->toPlainText().toStdString() : "";
          if (selected.empty() && other.empty()) {
            set_answer_value(qid, std::nullopt);
          } else {
            set_answer_value(qid, AnswerValue::make_multi(std::move(selected), other));
          }
        };

        for (const auto& kv : *checks) {
          connect(kv.second, &QCheckBox::toggled, this, [sync_multi](bool) { sync_multi(); });
        }
        if (other_edit) {
          connect(other_edit, &QPlainTextEdit::textChanged, this, sync_multi);
        }
        connect(box, &QObject::destroyed, this, [checks]() { delete checks; });
        break;
      }

      case QuestionType::Text: {
        auto* edit = new QPlainTextEdit(box);
        edit->setPlaceholderText("Write your answer");
        edit->setMaximumHeight(110);
        if (existing) edit->setPlainText(QString::fromStdString(existing->text));
        ql->addWidget(edit);
        connect(edit, &QPlainTextEdit::textChanged, this, [this, qid, edit]() {
          const std::string txt = edit->toPlainText().toStdString();
          if (txt.empty()) set_answer_value(qid, std::nullopt);
          else set_answer_value(qid, AnswerValue::make_text(txt, false));
        });
        break;
      }

      case QuestionType::Short: {
        auto* edit = new QLineEdit(box);
        edit->setPlaceholderText("One-line answer");
        if (existing) edit->setText(QString::fromStdString(existing->text));
        ql->addWidget(edit);
        connect(edit, &QLineEdit::textChanged, this, [this, qid](const QString& text) {
          const std::string txt = text.toStdString();
          if (txt.empty()) set_answer_value(qid, std::nullopt);
          else set_answer_value(qid, AnswerValue::make_text(txt, true));
        });
        break;
      }

      case QuestionType::Scale: {
        auto* row = new QHBoxLayout();
        if (!q.low_label.empty()) {
          auto* lo = new QLabel(QString::fromStdString(q.low_label), box);
          lo->setObjectName("mutedLabel");
          row->addWidget(lo);
        }
        auto* grp = new QButtonGroup(box);
        for (int n = q.min_value; n <= q.max_value; ++n) {
          auto* rb = new QRadioButton(QString::number(n), box);
          grp->addButton(rb, n);
          if (existing && existing->scale_value == n) rb->setChecked(true);
          row->addWidget(rb);
          connect(rb, &QRadioButton::toggled, this, [this, qid, n](bool checked) {
            if (checked) set_answer_value(qid, AnswerValue::make_scale(n));
          });
        }
        if (!q.high_label.empty()) {
          auto* hi = new QLabel(QString::fromStdString(q.high_label), box);
          hi->setObjectName("mutedLabel");
          row->addWidget(hi);
        }
        row->addStretch(1);
        ql->addLayout(row);
        break;
      }

      case QuestionType::YesNo: {
        auto* row = new QHBoxLayout();
        auto* grp = new QButtonGroup(box);
        auto* yes_rb = new QRadioButton("Yes", box);
        auto* no_rb = new QRadioButton("No", box);
        grp->addButton(yes_rb);
        grp->addButton(no_rb);
        if (existing && existing->text == "yes") yes_rb->setChecked(true);
        if (existing && existing->text == "no") no_rb->setChecked(true);
        row->addWidget(yes_rb);
        row->addWidget(no_rb);
        row->addStretch(1);
        ql->addLayout(row);
        connect(yes_rb, &QRadioButton::toggled, this, [this, qid](bool checked) {
          if (checked) set_answer_value(qid, AnswerValue::make_yesno("yes"));
        });
        connect(no_rb, &QRadioButton::toggled, this, [this, qid](bool checked) {
          if (checked) set_answer_value(qid, AnswerValue::make_yesno("no"));
        });
        break;
      }
    }

    if (!locked) {
      auto* clear_btn = new QPushButton("Clear", box);
      clear_btn->setMaximumWidth(80);
      connect(clear_btn, &QPushButton::clicked, this, [this, qid]() {
        set_answer_value(qid, std::nullopt);
        rebuild();
      });
      ql->addWidget(clear_btn, 0, Qt::AlignLeft);
    }

    content_layout_->addWidget(box);
  };

  const auto segments = split_note_markdown(doc.markdown);
  std::set<std::string> rendered_ids;

  for (const auto& seg : segments) {
    if (seg.kind == NoteSegment::Kind::Markdown) {
      for (const auto& part : split_note_images(QString::fromStdString(seg.markdown))) {
        if (part.image) {
          content_layout_->addWidget(new TaskImage(part.text, part.label, kNoteImageBound, images_, this));
          if (!part.label.isEmpty()) {
            auto* cap = new QLabel(part.label, this);
            cap->setObjectName("mutedLabel");
            content_layout_->addWidget(cap);
          }
          continue;
        }
        auto* md = new QTextBrowser(this);
        md->setOpenExternalLinks(false);
        md->setReadOnly(true);
        md->setFrameShape(QFrame::NoFrame);
        md->setStyleSheet("background: transparent; border: none;");
        md->document()->setDocumentMargin(4);
        md->setMarkdown(part.text);
        md->document()->setTextWidth(640);
        const int ideal_h = static_cast<int>(md->document()->size().height()) + 16;
        md->setFixedHeight(std::clamp(ideal_h, 44, 240));
        md->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
        content_layout_->addWidget(md);
      }
    } else {
      for (const auto& qid : seg.question_ids) {
        if (auto it = by_id.find(qid); it != by_id.end()) {
          add_question_card(*it->second);
          rendered_ids.insert(qid);
        }
      }
    }
  }

  // Fallback: render any questions present in doc.questions not already inline.
  for (const auto& q : doc.questions) {
    if (rendered_ids.find(q.id) == rendered_ids.end()) {
      add_question_card(q);
    }
  }

  update_footer();
}

}  // namespace rp::dashboard::tasks
