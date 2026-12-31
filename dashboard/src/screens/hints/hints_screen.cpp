#include "hints_screen.hpp"

#include <QHBoxLayout>
#include <QHeaderView>
#include <QJsonDocument>
#include <QJsonObject>

#include "core/json/json_lite.hpp"

#if defined(RP_DASHBOARD_HAS_API_CLIENT) && RP_DASHBOARD_HAS_API_CLIENT
#include "net/api_client.hpp"
#endif

namespace rp::dashboard::hints {

namespace {

QJsonObject payload_object(const json_lite::Value& payload) {
  return QJsonDocument::fromJson(QString::fromStdString(json_lite::dump(payload)).toUtf8())
      .object();
}

}  // namespace

HintsWidget::HintsWidget(QWidget* parent) : QWidget(parent) { build_ui(); }

void HintsWidget::build_ui() {
  auto* layout = new QVBoxLayout(this);
  status_strip_ = new rp::dashboard::common::ScreenStatusStrip(this);
  layout->addWidget(status_strip_);
  connect(status_strip_, &rp::dashboard::common::ScreenStatusStrip::retry_clicked, this,
          [this] { reload(); });

  notice_ = new QLabel(
      QStringLiteral("Hints, not solutions. Mark an item as yours and write the fix. "
                     "A hint stays hidden until you ask. Agents never patch your attempt."),
      this);
  notice_->setObjectName(QStringLiteral("hintsNotice"));
  notice_->setWordWrap(true);
  layout->addWidget(notice_);

  error_label_ = new QLabel(this);
  error_label_->setObjectName(QStringLiteral("hintsError"));
  layout->addWidget(error_label_);

  auto* reload_btn = new QPushButton(QStringLiteral("Reload hints store"), this);
  reload_btn->setObjectName(QStringLiteral("hintsReload"));
  connect(reload_btn, &QPushButton::clicked, this, [this] { reload(); });
  layout->addWidget(reload_btn);

  layout->addWidget(new QLabel(QStringLiteral("Mark an item as yours"), this));
  item_id_ = new QLineEdit(this);
  item_id_->setObjectName(QStringLiteral("hintsItemId"));
  item_id_->setPlaceholderText(QStringLiteral("id, e.g. issue-657"));
  item_title_ = new QLineEdit(this);
  item_title_->setObjectName(QStringLiteral("hintsItemTitle"));
  item_title_->setPlaceholderText(QStringLiteral("title"));
  auto* mark_btn = new QPushButton(QStringLiteral("Mark as mine"), this);
  mark_btn->setObjectName(QStringLiteral("hintsMark"));
  connect(mark_btn, &QPushButton::clicked, this, [this] { mark_item(); });
  layout->addWidget(item_id_);
  layout->addWidget(item_title_);
  layout->addWidget(mark_btn);

  layout->addWidget(new QLabel(QStringLiteral("Your diff (you write this)"), this));
  attempt_ = new QPlainTextEdit(this);
  attempt_->setObjectName(QStringLiteral("hintsAttempt"));
  attempt_->setPlaceholderText(QStringLiteral("Paste or type the diff you wrote."));
  auto* submit_btn = new QPushButton(QStringLiteral("Submit my diff"), this);
  submit_btn->setObjectName(QStringLiteral("hintsSubmit"));
  connect(submit_btn, &QPushButton::clicked, this, [this] { submit_attempt(); });
  layout->addWidget(attempt_);
  layout->addWidget(submit_btn);

  request_hint_btn_ = new QPushButton(QStringLiteral("Request a hint"), this);
  request_hint_btn_->setObjectName(QStringLiteral("hintsRequestHint"));
  connect(request_hint_btn_, &QPushButton::clicked, this, [this] { request_hint(); });
  layout->addWidget(request_hint_btn_);

  hint_label_ = new QLabel(QStringLiteral("Hint hidden until you ask."), this);
  hint_label_->setObjectName(QStringLiteral("hintsHint"));
  hint_label_->setWordWrap(true);
  layout->addWidget(hint_label_);

  auto* review_btn = new QPushButton(QStringLiteral("Review my diff"), this);
  review_btn->setObjectName(QStringLiteral("hintsReview"));
  connect(review_btn, &QPushButton::clicked, this, [this] { request_review(); });
  layout->addWidget(review_btn);

  auto* reject_btn = new QPushButton(QStringLiteral("Reject attempt (return unchanged)"), this);
  reject_btn->setObjectName(QStringLiteral("hintsReject"));
  connect(reject_btn, &QPushButton::clicked, this, [this] { reject_attempt(); });
  layout->addWidget(reject_btn);

  form_message_ = new QLabel(this);
  form_message_->setObjectName(QStringLiteral("hintsFormMessage"));
  layout->addWidget(form_message_);

  items_table_ = new QTableWidget(0, 4, this);
  items_table_->setObjectName(QStringLiteral("hintsItems"));
  items_table_->setHorizontalHeaderLabels({QStringLiteral("Id"), QStringLiteral("Title"),
                                           QStringLiteral("Status"), QStringLiteral("Marked by")});
  items_table_->horizontalHeader()->setStretchLastSection(true);
  layout->addWidget(items_table_);

  review_table_ = new QTableWidget(0, 2, this);
  review_table_->setObjectName(QStringLiteral("hintsReviewFindings"));
  review_table_->setHorizontalHeaderLabels({QStringLiteral("Kind"), QStringLiteral("Detail")});
  review_table_->horizontalHeader()->setStretchLastSection(true);
  layout->addWidget(review_table_);
}

void HintsWidget::set_api(ApiClient* api) { api_ = api; }

const Item* HintsWidget::current_item() const {
  const auto id = item_id_->text().toStdString();
  for (const auto& item : store_.items) {
    if (item.id == id) return &item;
  }
  if (!store_.items.empty()) return &store_.items.front();
  return nullptr;
}

void HintsWidget::apply_reply(const std::string& json, const char* fail_prefix) {
  rp::dashboard::json_lite::Value root;
  if (!rp::dashboard::json_lite::parse(json, root)) {
    error_label_->setText(QString::fromUtf8(fail_prefix) + QStringLiteral(": invalid JSON"));
    return;
  }
  Store store;
  if (!parse_store(root, store)) {
    error_label_->setText(QString::fromUtf8(fail_prefix) + QStringLiteral(": unexpected shape"));
    return;
  }
  error_label_->clear();
  set_store(store);
}

void HintsWidget::reload() {
#if defined(RP_DASHBOARD_HAS_API_CLIENT) && RP_DASHBOARD_HAS_API_CLIENT
  if (!api_) return;
  status_strip_->set_loading(QStringLiteral("Loading hints…"));
  ++in_flight_;
  api_->get_json("/hints", [this](const ApiResponse& resp) {
    if (in_flight_ > 0 && --in_flight_ == 0) status_strip_->settle();
    if (!resp.ok) {
      status_strip_->set_error(resp.error.isEmpty()
                                   ? QStringLiteral("Cannot reach the control server")
                                   : resp.error);
      error_label_->setText(QStringLiteral("hints failed: ") + resp.error);
      return;
    }
    apply_reply(resp.json.toJson(QJsonDocument::Compact).toStdString(), "hints");
  });
#endif
}

void HintsWidget::mark_item() {
#if defined(RP_DASHBOARD_HAS_API_CLIENT) && RP_DASHBOARD_HAS_API_CLIENT
  if (!api_) return;
  const auto payload = build_mark_payload(item_id_->text().toStdString(),
                                          item_title_->text().toStdString());
  api_->post_json("/hints/mark", payload_object(payload), [this](const ApiResponse& resp) {
    if (!resp.ok) {
      form_message_->setText(QStringLiteral("mark failed: ") + resp.error);
      return;
    }
    form_message_->setText(QStringLiteral("Item marked as yours. Write the fix yourself."));
    apply_reply(resp.json.toJson(QJsonDocument::Compact).toStdString(), "mark");
  });
#endif
}

void HintsWidget::submit_attempt() {
#if defined(RP_DASHBOARD_HAS_API_CLIENT) && RP_DASHBOARD_HAS_API_CLIENT
  if (!api_) return;
  const auto payload = build_attempt_payload(item_id_->text().toStdString(),
                                             attempt_->toPlainText().toStdString());
  api_->post_json("/hints/attempt", payload_object(payload), [this](const ApiResponse& resp) {
    if (!resp.ok) {
      form_message_->setText(QStringLiteral("submit failed: ") + resp.error);
      return;
    }
    form_message_->setText(QStringLiteral("Your diff was stored unchanged. Hint stays hidden."));
    apply_reply(resp.json.toJson(QJsonDocument::Compact).toStdString(), "attempt");
  });
#endif
}

void HintsWidget::request_hint() {
#if defined(RP_DASHBOARD_HAS_API_CLIENT) && RP_DASHBOARD_HAS_API_CLIENT
  if (!api_) return;
  const auto payload = build_id_payload(item_id_->text().toStdString());
  api_->post_json("/hints/hint", payload_object(payload), [this](const ApiResponse& resp) {
    if (!resp.ok) {
      form_message_->setText(QStringLiteral("hint failed: ") + resp.error);
      return;
    }
    form_message_->setText(QStringLiteral("Hint shown. It is not a patch."));
    apply_reply(resp.json.toJson(QJsonDocument::Compact).toStdString(), "hint");
  });
#endif
}

void HintsWidget::request_review() {
#if defined(RP_DASHBOARD_HAS_API_CLIENT) && RP_DASHBOARD_HAS_API_CLIENT
  if (!api_) return;
  const auto payload = build_id_payload(item_id_->text().toStdString());
  api_->post_json("/hints/review", payload_object(payload), [this](const ApiResponse& resp) {
    if (!resp.ok) {
      form_message_->setText(QStringLiteral("review failed: ") + resp.error);
      return;
    }
    form_message_->setText(QStringLiteral("Review finished. No patch was written."));
    apply_reply(resp.json.toJson(QJsonDocument::Compact).toStdString(), "review");
  });
#endif
}

void HintsWidget::reject_attempt() {
#if defined(RP_DASHBOARD_HAS_API_CLIENT) && RP_DASHBOARD_HAS_API_CLIENT
  if (!api_) return;
  const auto payload = build_id_payload(item_id_->text().toStdString());
  api_->post_json("/hints/reject", payload_object(payload), [this](const ApiResponse& resp) {
    if (!resp.ok) {
      form_message_->setText(QStringLiteral("reject failed: ") + resp.error);
      return;
    }
    rp::dashboard::json_lite::Value root;
    const auto json = resp.json.toJson(QJsonDocument::Compact).toStdString();
    if (rp::dashboard::json_lite::parse(json, root) && root.is_object()) {
      const auto attempt = root.string_or("attempt");
      attempt_->setPlainText(QString::fromStdString(attempt));
      form_message_->setText(QStringLiteral("Rejected attempt returned unchanged."));
    }
    reload();
  });
#endif
}

void HintsWidget::set_store(const Store& store) {
  store_ = store;
  loaded_ = true;
  render();
}

void HintsWidget::render() {
  if (!loaded_) return;
  if (!store_.notice.empty()) notice_->setText(QString::fromStdString(store_.notice));
  items_table_->setRowCount(static_cast<int>(store_.items.size()));
  for (int i = 0; i < static_cast<int>(store_.items.size()); ++i) {
    const auto& row = store_.items[i];
    items_table_->setItem(i, 0, new QTableWidgetItem(QString::fromStdString(row.id)));
    items_table_->setItem(i, 1, new QTableWidgetItem(QString::fromStdString(row.title)));
    items_table_->setItem(i, 2, new QTableWidgetItem(QString::fromStdString(row.status)));
    items_table_->setItem(i, 3, new QTableWidgetItem(QString::fromStdString(row.marked_by)));
  }
  const Item* item = current_item();
  review_table_->setRowCount(0);
  if (!item) {
    hint_label_->setText(QStringLiteral("Hint hidden until you ask."));
    return;
  }
  if (!item->attempt.empty() && attempt_->toPlainText().isEmpty()) {
    attempt_->setPlainText(QString::fromStdString(item->attempt));
  }
  if (item->hint_requested && !item->hint_hidden) {
    hint_label_->setText(QString::fromStdString(item->hint));
  } else {
    hint_label_->setText(QStringLiteral("Hint hidden until you ask."));
  }
  if (item->review_requested) {
    review_table_->setRowCount(static_cast<int>(item->review.findings.size()));
    for (int i = 0; i < static_cast<int>(item->review.findings.size()); ++i) {
      const auto& row = item->review.findings[i];
      review_table_->setItem(i, 0, new QTableWidgetItem(QString::fromStdString(row.kind)));
      review_table_->setItem(i, 1, new QTableWidgetItem(QString::fromStdString(row.detail)));
    }
  }
}

HintsScreen::HintsScreen(QWidget* parent) { widget_ = new HintsWidget(parent); }

rp::dashboard::ScreenDescriptor HintsScreen::descriptor() const {
  return {"hints", "Hints", "Command & Telemetry",
          "Cross writes the fix; agents may hint or review without a patch"};
}

void HintsScreen::attach(const rp::dashboard::ScreenContext& ctx) {
  ctx_ = ctx;
  widget_->set_api(ctx.api);
}

void HintsScreen::on_activated(const rp::dashboard::NavigationRequest&) { widget_->reload(); }

}  // namespace rp::dashboard::hints
