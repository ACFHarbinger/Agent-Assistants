#include "overview_screen.hpp"

#include <QFrame>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QKeySequence>
#include <QLayout>
#include <QScrollArea>
#include <QShortcut>
#include <QStyle>
#include <QTime>

#include <algorithm>
#include <vector>

#include "core/json/json_lite.hpp"
#include "ui/theme/theme_metrics.hpp"

namespace rp::dashboard::overview {

namespace {

void apply_actionable_card_style(QPushButton* card,
                                 bool active,
                                 const QString& border_hex,
                                 const QString& tint_rgba) {
  if (!card) return;
  card->setProperty("actionableActive", active);
  if (active) {
    card->setStyleSheet(
        QString("QPushButton#statCard { background: %1; border: 1px solid %2; "
                "border-left: 4px solid %2; border-radius: 6px; padding: 0px; text-align: left; "
                "font-weight: normal; }"
                "QPushButton#statCard:hover { border: 1px solid %2; border-left: 4px solid %2; }")
            .arg(tint_rgba, border_hex));
  } else {
    card->setStyleSheet(QString());
  }
  if (QStyle* s = card->style()) {
    s->unpolish(card);
    s->polish(card);
  }
  card->update();
}

QString tone_color(BadgeTone tone) {
  switch (tone) {
    case BadgeTone::Ok: return "#26de81";
    case BadgeTone::Warn: return "#feca57";
    case BadgeTone::Error: return "#eb3b5a";
    case BadgeTone::Accent: return "#4b7bec";
  }
  return "#4b7bec";
}

}  // namespace

void OverviewWidget::render_data() {
  stat_pending_->setText(QString::number(data_.jobs.pending));
  stat_ready_->setText(QString::number(data_.jobs.ready_for_batch));
  stat_kept_->setText(QString::number(data_.jobs.kept));
  stat_rejected_->setText(QString::number(data_.jobs.rejected));
  stat_sets_->setText(QString::number(data_.sets));
  stat_drafts_->setText(QString::number(data_.drafts));
  stat_prompts_->setText(QString::number(data_.prompts));
  stat_workflows_->setText(QString::number(static_cast<int>(data_.workflows.size())));

  apply_actionable_card_style(pending_card_, data_.jobs.pending > 0, QStringLiteral("#d99316"),
                              QStringLiteral("rgba(217, 147, 22, 0.12)"));
  apply_actionable_card_style(ready_card_, data_.jobs.ready_for_batch > 0, QStringLiteral("#22a06b"),
                              QStringLiteral("rgba(34, 160, 107, 0.12)"));

  while (QLayoutItem* item = pipeline_layout_->takeAt(0)) {
    if (QWidget* w = item->widget()) w->deleteLater();
    delete item;
  }

  for (size_t i = 0; i < data_.pipeline.size(); ++i) {
    const auto& step = data_.pipeline[i];
    auto* row_frame = new QFrame(this);
    row_frame->setObjectName("pipelineRow");
    row_frame->setFrameShape(QFrame::StyledPanel);
    row_frame->setStyleSheet(QString());
    auto* rl = new QVBoxLayout(row_frame);
    ui::theme_gaps(row_frame, rl, "3", {"space_lg", "7"});

    auto* top = new QHBoxLayout();
    const QString num = QString("%1").arg(i + 1, 2, 10, QChar('0'));
    auto* num_lbl = new QLabel(num, row_frame);
    num_lbl->setObjectName("mutedLabel");
    auto* title_lbl = new QLabel(
        QString("<b>%1</b>").arg(QString::fromStdString(step.label).toHtmlEscaped()), row_frame);
    title_lbl->setStyleSheet("background: transparent; border: none;");
    top->addWidget(num_lbl);
    top->addWidget(title_lbl);
    top->addStretch(1);
    auto* badge = new QLabel(QString::fromStdString(step.state), row_frame);
    badge->setStyleSheet(QString("background: transparent; border: none; color: %1; font-weight: bold;")
                             .arg(tone_color(classify_step_badge(step.state))));
    top->addWidget(badge);
    rl->addLayout(top);

    auto* detail = new QLabel(QString::fromStdString(step.detail), row_frame);
    detail->setObjectName("mutedLabel");
    detail->setWordWrap(true);
    rl->addWidget(detail);
    pipeline_layout_->addWidget(row_frame);
  }
  pipeline_layout_->addStretch(1);

  const int total = data_.jobs.total();
  queue_summary_label_->setText(
      QString("%1 total jobs: %2 pending, %3 ready for a batch, %4 kept, %5 rejected.")
          .arg(total)
          .arg(data_.jobs.pending)
          .arg(data_.jobs.ready_for_batch)
          .arg(data_.jobs.kept)
          .arg(data_.jobs.rejected));
  assets_summary_label_->setText(
      QString("%1 curation sets, %2 drafts, %3 prompt files, %4 workflows.")
          .arg(data_.sets)
          .arg(data_.drafts)
          .arg(data_.prompts)
          .arg(static_cast<int>(data_.workflows.size())));
  if (models_label_) {
    if (data_.models_root.empty()) {
      models_label_->setText("Models root is not set.");
    } else {
      models_label_->setText(
          QString("Models root: %1").arg(QString::fromStdString(data_.models_root)));
    }
  }

  bar_pending_->setValue(compute_job_pct(data_.jobs.pending, total));
  bar_ready_->setValue(compute_job_pct(data_.jobs.ready_for_batch, total));
  bar_kept_->setValue(compute_job_pct(data_.jobs.kept, total));
  bar_rejected_->setValue(compute_job_pct(data_.jobs.rejected, total));
}

}  // namespace rp::dashboard::overview
