// The Crawl screen's query preview (#59): the locked rules, the local catalog count and what
// a crawl will send, from POST /pipeline/query/preview.
#include "crawl_screen.hpp"

#include <QFrame>
#include <QHBoxLayout>
#include <QListWidget>
#include <QPlainTextEdit>

#include "core/json/json_lite.hpp"
#include "ui/theme/theme_colors.hpp"

#if defined(RP_DASHBOARD_HAS_API_CLIENT) && RP_DASHBOARD_HAS_API_CLIENT
#include "net/api_client.hpp"
#endif

namespace rp::dashboard::crawl {

namespace query_chips = rp::dashboard::query_chips;

namespace {

constexpr int kPreviewDebounceMs = 200;  // as on Search
constexpr int kPreviewTimeoutMs = 30000;

QLabel* text_label(QWidget* parent, const char* name) {
  auto* label = new QLabel(parent);
  label->setObjectName(QString::fromLatin1(name));
  label->setTextFormat(Qt::PlainText);
  label->setWordWrap(true);
  return label;
}

QPlainTextEdit* text_box(QWidget* parent, const char* name, int height) {
  auto* box = new QPlainTextEdit(parent);
  box->setObjectName(QString::fromLatin1(name));
  box->setReadOnly(true);
  box->setTabChangesFocus(true);
  box->setMaximumHeight(height);
  return box;
}

// A button that folds `target` away; it starts folded.
QPushButton* fold_button(QWidget* parent, const char* name, const QString& what, QWidget* target) {
  auto* button = new QPushButton(QStringLiteral("Show ") + what, parent);
  button->setObjectName(QString::fromLatin1(name));
  button->setCheckable(true);
  target->setVisible(false);
  QObject::connect(button, &QPushButton::toggled, target, [button, what, target](bool on) {
    target->setVisible(on);
    button->setText((on ? QStringLiteral("Hide ") : QStringLiteral("Show ")) + what);
  });
  return button;
}

void show_text(QLabel* label, const std::string& text) {
  label->setText(QString::fromStdString(text));
  label->setVisible(!text.empty());
}

QString lines(const std::vector<std::string>& items, const QString& bullet = {}) {
  QStringList out;
  for (const std::string& item : items) out << bullet + QString::fromStdString(item);
  return out.join(QLatin1Char('\n'));
}

}  // namespace

void CrawlWidget::build_locked_rules(QVBoxLayout* layout) {
  locked_label_ = text_label(this, "crawl-locked-count");
  locked_label_->setText(QStringLiteral("Locked rules: not loaded yet"));
  locked_list_ = new QListWidget(this);
  locked_list_->setObjectName(QStringLiteral("crawl-locked-list"));
  locked_list_->setSelectionMode(QAbstractItemView::NoSelection);
  locked_list_->setMaximumHeight(160);
  auto* row = new QHBoxLayout();
  row->addWidget(locked_label_, 1);
  row->addWidget(fold_button(this, "crawl-locked-toggle", QStringLiteral("locked rules"), locked_list_));
  layout->addLayout(row);
  layout->addWidget(locked_list_);
}

void CrawlWidget::build_preview_panel(QVBoxLayout* layout) {
  preview_count_ = text_label(this, "crawl-preview-count");
  preview_status_ = text_label(this, "crawl-preview-status");
  preview_status_->setTextInteractionFlags(Qt::TextSelectableByMouse);

  auto* panel = new QFrame(this);
  panel->setObjectName(QStringLiteral("crawl-effective-panel"));
  panel->setFrameShape(QFrame::StyledPanel);
  auto* body = new QVBoxLayout(panel);
  body->addWidget(new QLabel(QStringLiteral("<b>Sent to the site</b>"), panel));
  preview_sent_ = text_box(panel, "crawl-preview-sent", 72);
  body->addWidget(preview_sent_);
  preview_slots_ = text_label(panel, "crawl-preview-slots");
  body->addWidget(preview_slots_);
  body->addWidget(new QLabel(QStringLiteral("<b>Applied only on this side</b>"), panel));
  preview_rating_ = text_label(panel, "crawl-preview-rating");
  body->addWidget(preview_rating_);
  preview_client_ = text_box(panel, "crawl-preview-client", 96);
  body->addWidget(preview_client_);
  body->addWidget(new QLabel(QStringLiteral("<b>Post-download checks</b>"), panel));
  preview_checks_ = text_label(panel, "crawl-preview-checks");
  body->addWidget(preview_checks_);

  auto* refresh = new QPushButton(QStringLiteral("Refresh"), this);
  refresh->setObjectName(QStringLiteral("crawl-preview-refresh"));
  refresh->setToolTip(QStringLiteral("Ask the control server for this preview again."));
  auto* row = new QHBoxLayout();
  row->addWidget(preview_count_, 1);
  row->addWidget(fold_button(this, "crawl-effective-toggle", QStringLiteral("effective query"), panel));
  row->addWidget(refresh);
  layout->addLayout(row);
  layout->addWidget(preview_status_);
  layout->addWidget(panel);
  show_preview_values({});
  set_preview_status({}, false);

  preview_timer_ = new QTimer(this);
  preview_timer_->setSingleShot(true);
  preview_timer_->setInterval(kPreviewDebounceMs);
  connect(preview_timer_, &QTimer::timeout, this, [this] { request_preview(); });
  connect(refresh, &QPushButton::clicked, this, [this] { request_preview(); });
  connect(source_box_, &QComboBox::currentTextChanged, this, [this] { schedule_preview(); });
  for (QLineEdit* edit : {include_edit_, exclude_edit_, rating_edit_})
    connect(edit, &QLineEdit::textChanged, this, [this] { schedule_preview(); });
}

std::string CrawlWidget::current_source() const {
  return source_box_->currentText().trimmed().toStdString();
}

void CrawlWidget::schedule_preview() {
  // From this edit on, an answer still under way belongs to an older draft.
  ++preview_generation_;
  show_preview_pending();
  preview_timer_->start();
}

void CrawlWidget::show_preview_pending() {
  set_preview_status(preview_sent_->toPlainText().isEmpty()
                         ? QStringLiteral("Loading the preview…")
                         : QStringLiteral("Updating the preview… What is shown is for the previous query."),
                     false);
}

void CrawlWidget::request_preview() {
#if defined(RP_DASHBOARD_HAS_API_CLIENT) && RP_DASHBOARD_HAS_API_CLIENT
  preview_timer_->stop();
  const int generation = ++preview_generation_;
  const std::string source = current_source();
  if (source.empty()) {
    fail_preview(QStringLiteral("Choose a source to preview the crawl."));
    return;
  }
  if (!api_) {
    fail_preview(QStringLiteral("Preview unavailable: not connected to the control server."));
    return;
  }
  const TagQueryDraft draft = current_draft();
  show_preview_pending();
  ApiRequest request;
  request.verb = "POST";
  request.path = QStringLiteral("/pipeline/query/preview");
  request.body = QByteArray::fromStdString(json_lite::dump(build_preview_payload(source, draft)));
  request.content_type = "application/json";
  request.timeout_ms = kPreviewTimeoutMs;
  api_->send(request, this, [this, generation, source, draft](const ApiResponse& resp) {
    if (generation != preview_generation_) return;
    if (!resp.ok) {
      fail_preview(QStringLiteral("Preview unavailable: ") +
                   (resp.error.isEmpty() ? QStringLiteral("cannot reach the control server") : resp.error));
      return;
    }
    PreviewView view;
    if (!describe_preview(resp.raw_body.toStdString(), source, draft, view)) {
      fail_preview(QStringLiteral("Preview unavailable: the control server's answer could not be read."));
      return;
    }
    set_preview_status({}, false);
    set_preview_chips(view.locked);
    show_preview_values(view);
  });
#else
  fail_preview(QStringLiteral("Preview unavailable: this build has no control client."));
#endif
}

void CrawlWidget::set_preview_status(const QString& text, bool problem) {
  ui::set_label_tone(preview_status_, problem ? "error" : "");
  preview_status_->setText(text);
  preview_status_->setVisible(!text.isEmpty());
}

void CrawlWidget::show_preview_values(const PreviewView& view) {
  preview_count_->setText(view.count_line.empty() ? QStringLiteral("Local catalog matches: —")
                                                  : QString::fromStdString(view.count_line));
  preview_sent_->setPlainText(QString::fromStdString(view.sent));
  show_text(preview_slots_, view.slots_line);
  show_text(preview_rating_, view.rating_line);
  preview_client_->setPlainText(lines(view.client_side));
  preview_checks_->setText(lines(view.checks, QStringLiteral("• ")));
}

void CrawlWidget::fail_preview(const QString& reason) {
  set_preview_chips({});
  show_preview_values({});
  set_preview_status(reason, true);
}

void CrawlWidget::set_preview_chips(const std::vector<query_chips::ChipView>& chips) {
  preview_chips_ = chips;
  locked_list_->clear();
  for (const query_chips::ChipView& chip : chips) {
    if (chip.tag.empty() || !query_chips::chip_is_permanent(chip)) continue;
    const QString reason = QString::fromStdString(chip.reason);
    QString text = QStringLiteral("[%1] %2").arg(QString::fromStdString(chip.badge),
                                                 QString::fromStdString(chip.tag));
    if (!reason.isEmpty()) text += QStringLiteral(" (%1)").arg(reason);
    auto* item = new QListWidgetItem(text, locked_list_);
    item->setToolTip(reason);
  }
  // Every crawl has locked rules: none listed means that the server did not say which.
  const int count = locked_list_->count();
  locked_label_->setText(
      count == 0 ? QStringLiteral("Locked rules: unknown. They still apply to every crawl.")
                 : QStringLiteral("Locked rules: %1. They apply to every crawl and cannot be removed here.")
                       .arg(count));
  rebuild_exclude_chips();
}

}  // namespace rp::dashboard::crawl
