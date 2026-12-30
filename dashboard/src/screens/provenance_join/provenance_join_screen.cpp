#include "provenance_join_screen.hpp"

#include <QAbstractItemView>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QTableWidgetItem>
#include <QVBoxLayout>

#include "core/json/json_util.hpp"

namespace rp::dashboard::provenance_join {

ProvenanceJoinWidget::ProvenanceJoinWidget(QWidget* parent) : QWidget(parent) {
  setObjectName("provenanceJoinWidget");
  build_ui();
}

void ProvenanceJoinWidget::set_api_client(ApiClient* api) { api_.use(api); }

void ProvenanceJoinWidget::build_ui() {
  auto* root = new QVBoxLayout(this);
  notice_ = new QLabel(
      tr("Each link is recorded, matched or guessed. A guessed link is never shown as fact. "
         "Rerun preview queues nothing."),
      this);
  notice_->setObjectName("provenanceJoinNotice");
  notice_->setWordWrap(true);
  root->addWidget(notice_);

  auto* bar = new QHBoxLayout;
  path_edit_ = new QLineEdit(this);
  path_edit_->setObjectName("provenanceJoinPath");
  path_edit_->setPlaceholderText(tr("Image path"));
  bar->addWidget(path_edit_, 1);
  join_btn_ = new QPushButton(tr("Join"), this);
  join_btn_->setObjectName("provenanceJoinLoad");
  bar->addWidget(join_btn_);
  rerun_btn_ = new QPushButton(tr("Preview rerun"), this);
  rerun_btn_->setObjectName("provenanceJoinRerun");
  bar->addWidget(rerun_btn_);
  root->addLayout(bar);

  facts_ = new QLabel(tr("Facts: none"), this);
  facts_->setObjectName("provenanceJoinFacts");
  facts_->setWordWrap(true);
  facts_->setTextInteractionFlags(Qt::TextSelectableByMouse);
  root->addWidget(facts_);

  guessed_ = new QLabel(tr("Guessed: none"), this);
  guessed_->setObjectName("provenanceJoinGuessed");
  guessed_->setWordWrap(true);
  root->addWidget(guessed_);

  table_ = new QTableWidget(0, 4, this);
  table_->setObjectName("provenanceJoinTable");
  table_->setHorizontalHeaderLabels({tr("Field"), tr("Value"), tr("Strength"), tr("Source")});
  table_->horizontalHeader()->setStretchLastSection(true);
  table_->setEditTriggers(QAbstractItemView::NoEditTriggers);
  root->addWidget(table_, 1);

  rerun_view_ = new QPlainTextEdit(this);
  rerun_view_->setObjectName("provenanceJoinRerunView");
  rerun_view_->setReadOnly(true);
  rerun_view_->setPlaceholderText(tr("Rerun preview (queued: false)"));
  root->addWidget(rerun_view_);

  connect(join_btn_, &QPushButton::clicked, this, [this] { request_join(); });
  connect(rerun_btn_, &QPushButton::clicked, this, [this] { request_rerun(); });
}

void ProvenanceJoinWidget::fill_table() {
  table_->setRowCount(static_cast<int>(view_.links.size()));
  for (int i = 0; i < static_cast<int>(view_.links.size()); ++i) {
    const JoinLink& link = view_.links[static_cast<size_t>(i)];
    table_->setItem(i, 0, new QTableWidgetItem(QString::fromStdString(link.field)));
    table_->setItem(i, 1, new QTableWidgetItem(QString::fromStdString(link.value)));
    table_->setItem(i, 2, new QTableWidgetItem(QString::fromStdString(link.strength)));
    table_->setItem(i, 3, new QTableWidgetItem(QString::fromStdString(link.source)));
  }
}

void ProvenanceJoinWidget::apply_join(const JoinView& view) {
  view_ = view;
  fill_table();
  facts_->setText(view.facts_text.empty() ? tr("Facts: none")
                                          : QString::fromStdString(view.facts_text));
  guessed_->setText(view.guessed_text.empty()
                        ? tr("Guessed: none")
                        : QString::fromStdString(view.guessed_text));
}

void ProvenanceJoinWidget::apply_rerun(const RerunPreview& preview) {
  preview_ = preview;
  preview_.queued = false;
  QString text = tr("queued: false\ncomplete: %1\nmatches original: %2\n%3")
                     .arg(preview.complete ? "true" : "false")
                     .arg(preview.matches_original ? "true" : "false")
                     .arg(QString::fromStdString(preview.submission_text));
  rerun_view_->setPlainText(text);
}

void ProvenanceJoinWidget::request_join() {
  const QString image = path_edit_->text().trimmed();
  if (image.isEmpty()) return;
  const std::string path =
      "/provenance-join?image=" + json_util::url_encode(image.toStdString());
  api_.get(QString::fromStdString(path), [this](const ApiResponse& reply) {
    JoinView parsed;
    if (reply.status >= 200 && reply.status < 300 &&
        parse_join_json(QString::fromUtf8(reply.raw_body).toStdString(), parsed)) {
      apply_join(parsed);
    } else {
      notice_->setText(tr("Join failed."));
    }
  });
}

void ProvenanceJoinWidget::request_rerun() {
  const QString image = path_edit_->text().trimmed();
  if (image.isEmpty()) return;
  const std::string path =
      "/provenance-join/rerun?image=" + json_util::url_encode(image.toStdString());
  api_.get(QString::fromStdString(path), [this](const ApiResponse& reply) {
    RerunPreview parsed;
    if (reply.status >= 200 && reply.status < 300 &&
        parse_rerun_json(QString::fromUtf8(reply.raw_body).toStdString(), parsed)) {
      apply_rerun(parsed);
    } else {
      notice_->setText(tr("Rerun preview failed."));
    }
  });
}

ScreenDescriptor ProvenanceJoinScreen::descriptor() const {
  return {"provenance_join", "Provenance join", "Creation & Pipeline",
          "Join provenance by evidence strength and preview a rerun"};
}

QWidget* ProvenanceJoinScreen::widget() {
  if (!widget_) widget_ = new ProvenanceJoinWidget(parent_);
  return widget_;
}

void ProvenanceJoinScreen::attach(const ScreenContext& ctx) {
  widget();
  widget_->set_api_client(ctx.api);
}

}  // namespace rp::dashboard::provenance_join
