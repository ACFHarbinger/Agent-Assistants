#include "crawl_screen.hpp"

#include <QFileDialog>
#include <QFrame>
#include <QHBoxLayout>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSettings>
#include <QSizePolicy>
#include <QUrl>

#include <algorithm>

#include "core/json/json_lite.hpp"
#include "ui/frame/layout_store.hpp"
#include "ui/theme/theme_colors.hpp"
#include "ui/theme/theme_metrics.hpp"

#if defined(RP_DASHBOARD_HAS_API_CLIENT) && RP_DASHBOARD_HAS_API_CLIENT
#include "net/api_client.hpp"
#endif

namespace rp::dashboard::crawl {

namespace query_chips = rp::dashboard::query_chips;
namespace query_desk = rp::dashboard::query_desk;

namespace {

constexpr int kPollMs = 1000;
constexpr int kRetryMs = 2000;
constexpr int kMaxPollFailures = 10;

// Outside LayoutStore's "layout" group: a reset of the window layout keeps the folders.
QString output_dir_key(const QString& source) {
  return QStringLiteral("screens/crawl/output_dir/") +
         QString::fromLatin1(QUrl::toPercentEncoding(source.trimmed().toLower()));
}

}  // namespace

CrawlWidget::CrawlWidget(QWidget* parent) : QWidget(parent) {
  build_ui();
  set_role(DashboardRole::Partner);
}

void CrawlWidget::build_ui() {
  auto* layout = new QVBoxLayout(this);
  status_strip_ = new rp::dashboard::common::ScreenStatusStrip(this);
  layout->addWidget(status_strip_);
  connect(status_strip_, &rp::dashboard::common::ScreenStatusStrip::retry_clicked, this,
          [this] { reload_session(); });
  error_label_ = new QLabel(this);
  error_label_->setObjectName(QStringLiteral("crawl-error"));
  error_label_->setTextFormat(Qt::PlainText);
  error_label_->setWordWrap(true);
  error_label_->setTextInteractionFlags(Qt::TextSelectableByMouse);
  ui::set_label_tone(error_label_, "error");
  layout->addWidget(error_label_);

  source_box_ = new QComboBox(this);
  source_box_->setEditable(true);
  source_box_->addItems({"danbooru", "gelbooru", "e621"});
  layout->addWidget(new QLabel("Source", this));
  layout->addWidget(source_box_);

  include_edit_ = new QLineEdit(this);
  include_edit_->setPlaceholderText("include tags (comma separated)");
  exclude_edit_ = new QLineEdit(this);
  exclude_edit_->setPlaceholderText("exclude tags (comma separated)");
  rating_edit_ = new QLineEdit(this);
  rating_edit_->setPlaceholderText("blank: general and sensitive only; or one rating: g, s, q or e");
  exclude_chips_host_ = new QWidget(this);
  auto* chips_layout = new QHBoxLayout(exclude_chips_host_);
  chips_layout->setContentsMargins(0, 0, 0, 0);
  layout->addWidget(new QLabel("Include", this));
  layout->addWidget(include_edit_);
  layout->addWidget(new QLabel("Exclude", this));
  layout->addWidget(exclude_edit_);
  layout->addWidget(new QLabel("Effective excludes", this));
  layout->addWidget(exclude_chips_host_);
  build_locked_rules(layout);
  layout->addWidget(new QLabel("Rating", this));
  layout->addWidget(rating_edit_);
  connect(exclude_edit_, &QLineEdit::textChanged, this, [this] { rebuild_exclude_chips(); });
  rebuild_exclude_chips();

  layout->addWidget(new QLabel("Output folder", this));
  auto* output_row = new QHBoxLayout();
  output_dir_edit_ = new QLineEdit(this);
  output_dir_edit_->setObjectName(QStringLiteral("crawl-output-dir"));
  output_dir_edit_->setPlaceholderText(
      "Leave blank for the pipeline archive (archive/crawl/<source>/<date>/<job>)");
  output_dir_edit_->setToolTip(
      "Absolute folder on the control server's machine. Kept separately for each source.\n"
      "Files are saved directly in it as <post id>.<extension>. If another source's file already "
      "has that name, this one is saved as <source>-<post id>.<extension>.");
  output_browse_btn_ = new QPushButton("Browse…", this);
  output_browse_btn_->setObjectName(QStringLiteral("crawl-output-browse"));
  output_row->addWidget(output_dir_edit_, 1);
  output_row->addWidget(output_browse_btn_);
  layout->addLayout(output_row);
  load_output_dir();
  connect(source_box_, &QComboBox::currentTextChanged, this, [this] { load_output_dir(); });
  connect(output_dir_edit_, &QLineEdit::textChanged, this, [this](const QString& text) {
    auto settings = rp::dashboard::common::LayoutStore::make_settings();
    const QString key = output_dir_key(source_box_->currentText());
    if (text.trimmed().isEmpty()) {
      settings->remove(key);
    } else {
      settings->setValue(key, text.trimmed());
    }
  });
  connect(output_browse_btn_, &QPushButton::clicked, this, [this] {
    const QString chosen = QFileDialog::getExistingDirectory(
        this, QStringLiteral("Select Crawl Output Folder"), output_dir_edit_->text());
    if (!chosen.isEmpty()) output_dir_edit_->setText(chosen);
  });

  layout->addWidget(new QLabel("Posts to check", this));
  max_items_box_ = new QSpinBox(this);
  max_items_box_->setObjectName(QStringLiteral("crawl-max-items"));
  max_items_box_->setRange(1, 10000);
  max_items_box_->setValue(100);
  layout->addWidget(max_items_box_);

  dry_run_box_ = new QCheckBox("Dry run (no download)", this);
  dry_run_box_->setChecked(true);
  layout->addWidget(dry_run_box_);

  build_preview_panel(layout);
  auto add_metric = [this, layout](QLabel*& slot, const char* name, const QString& text) {
    slot = new QLabel(text, this);
    slot->setObjectName(QString::fromLatin1(name));
    slot->setWordWrap(true);
    layout->addWidget(slot);
  };
  add_metric(rate_label_, "desk-rate", QStringLiteral("Rate budget: unknown"));
  add_metric(paid_label_, "desk-paid", QStringLiteral("Paid tier: unknown"));
  add_metric(pass_label_, "desk-pass", QStringLiteral("Pass rate: —"));
  add_metric(hits_label_, "desk-hits", QStringLiteral("Character hits: none"));
  add_metric(samples_label_, "desk-samples", QStringLiteral("Preview samples: none"));

  enqueue_btn_ = new QPushButton("Queue dry-run crawl", this);
  message_ = new QLabel(this);
  message_->setObjectName(QStringLiteral("crawl-message"));
  message_->setTextFormat(Qt::PlainText);
  message_->setWordWrap(true);
  message_->setTextInteractionFlags(Qt::TextSelectableByMouse);
  poll_timer_ = new QTimer(this);
  poll_timer_->setSingleShot(true);
  connect(poll_timer_, &QTimer::timeout, this, [this] { poll_job(); });
  layout->addWidget(enqueue_btn_);
  layout->addWidget(message_);
  layout->addStretch(1);
  connect(dry_run_box_, &QCheckBox::toggled, this, [this](bool dry) {
    enqueue_btn_->setText(dry ? "Queue dry-run crawl" : "Queue crawl (overseer)");
  });

  connect(enqueue_btn_, &QPushButton::clicked, this, [this] { enqueue(); });
}

void CrawlWidget::show_message(const QString& text) {
  error_label_->clear();
  message_->setText(text);
}

void CrawlWidget::show_error(const QString& text) {
  message_->clear();
  error_label_->setText(text);
}

void CrawlWidget::set_busy(bool busy) {
  busy_ = busy;
  enqueue_btn_->setEnabled(!busy_ && role_ != DashboardRole::Partner);
  enqueue_btn_->setToolTip(busy_ ? QStringLiteral("Wait for this crawl to end, or cancel it in the "
                                                  "Job Queue screen.")
                                 : QString());
}

void CrawlWidget::load_output_dir() {
  // Loading is not an edit: nothing is written back.
  const QSignalBlocker block(output_dir_edit_);
  auto settings = rp::dashboard::common::LayoutStore::make_settings();
  output_dir_edit_->setText(settings->value(output_dir_key(source_box_->currentText())).toString());
}

void CrawlWidget::enqueue() {
#if defined(RP_DASHBOARD_HAS_API_CLIENT) && RP_DASHBOARD_HAS_API_CLIENT
  if (busy_) return;
  if (!api_) {
    show_error(QStringLiteral("Not connected to the control server, so no crawl was queued."));
    return;
  }
  const TagQueryDraft draft = current_draft();
  if (draft.include.empty()) {
    show_error(QStringLiteral("Type at least one include tag to crawl for. No crawl was queued."));
    return;
  }
  const bool dry = dry_run_box_->isChecked();
  const auto payload = build_enqueue_payload(current_source(), draft, dry,
                                             output_dir_edit_->text().toStdString(),
                                             max_items_box_->value());
  const QJsonObject obj =
      QJsonDocument::fromJson(QString::fromStdString(json_lite::dump(payload)).toUtf8()).object();
  // A slow answer to an older click must not replace what the newest one shows.
  const int generation = ++job_generation_;
  poll_timer_->stop();
  job_id_.clear();
  set_busy(true);
  show_message(QStringLiteral("Queueing the crawl…"));
  ApiRequest request;
  request.verb = "POST";
  request.path = QStringLiteral("/jobs/pipeline");
  request.body = QJsonDocument(obj).toJson(QJsonDocument::Compact);
  request.content_type = "application/json";
  request.timeout_ms = 30000;
  api_->send(request, this, [this, dry, generation](const ApiResponse& resp) {
    if (generation != job_generation_) return;
    if (!resp.ok) {
      in_flight_ = 0;
      set_busy(false);
      const QString reason = resp.error.isEmpty()
                                 ? QStringLiteral("Cannot reach the control server")
                                 : resp.error;
      status_strip_->set_error(reason);
      show_error(QStringLiteral("enqueue failed: ") + reason);
      return;
    }
    if (in_flight_ > 0 && --in_flight_ == 0) status_strip_->settle();
    const QString id = resp.json.object().value("id").toString();
    if (id.isEmpty()) {
      set_busy(false);
      show_error(QStringLiteral(
          "The control server answered without a job id, so this crawl cannot be followed."));
      return;
    }
    show_message((dry ? QStringLiteral("Crawl dry-run queued: ")
                      : QStringLiteral("Crawl queued (overseer): ")) +
                 id.left(8) + QStringLiteral("…"));
    track_job(id);
  });
#endif
}

void CrawlWidget::track_job(const QString& id) {
  job_id_ = id;
  poll_failures_ = 0;
  job_clock_.start();
  poll_timer_->start(kPollMs / 4);
}

void CrawlWidget::poll_job() {
#if defined(RP_DASHBOARD_HAS_API_CLIENT) && RP_DASHBOARD_HAS_API_CLIENT
  if (!api_ || job_id_.isEmpty()) return;
  const int generation = job_generation_;
  ApiRequest request;
  request.path = QStringLiteral("/jobs/pipeline/") +
                 QString::fromLatin1(QUrl::toPercentEncoding(job_id_));
  request.timeout_ms = 15000;
  api_->send(request, this, [this, generation](const ApiResponse& resp) {
    if (generation != job_generation_) return;
    json_lite::Value job;
    if (!resp.ok ||
        !json_lite::parse(resp.json.toJson(QJsonDocument::Compact).toStdString(), job)) {
      const QString reason =
          resp.error.isEmpty() ? QStringLiteral("no usable answer") : resp.error;
      if (resp.status == 404 || ++poll_failures_ >= kMaxPollFailures) {
        set_busy(false);
        show_error(QStringLiteral("Lost track of crawl job %1: %2. It may still be running; "
                                  "see the Job Queue screen.")
                       .arg(job_id_.left(8), reason));
        return;
      }
      show_error(QStringLiteral("Cannot read the crawl job's status (%1). Retrying…").arg(reason));
      poll_timer_->start(kRetryMs);
      return;
    }
    poll_failures_ = 0;
    const JobView view = describe_job(job, job_clock_.elapsed() / 1000, queued_warn_seconds_);
    if (view.terminal) set_busy(false);
    if (view.problem) {
      show_error(QString::fromStdString(view.text));
    } else {
      show_message(QString::fromStdString(view.text));
    }
    if (!view.terminal) poll_timer_->start(kPollMs);
  });
#endif
}

void CrawlWidget::set_api(ApiClient* api) { api_ = api; }

void CrawlWidget::reload_session() {
  status_strip_->set_loading(QStringLiteral("Loading the crawl session…"));
  ++in_flight_;
#if defined(RP_DASHBOARD_HAS_API_CLIENT) && RP_DASHBOARD_HAS_API_CLIENT
  if (!api_) return;
  request_preview();
  ApiRequest request;
  request.path = QStringLiteral("/health");
  api_->send(request, this, [this](const ApiResponse& resp) {
    if (!resp.ok) {
      set_role(DashboardRole::Partner);
      if (resp.status == 0 || resp.status >= 500) {
        in_flight_ = 0;
        status_strip_->set_error(resp.error.isEmpty() ? QStringLiteral("Cannot reach the control server")
                                                      : resp.error);
      } else if (in_flight_ > 0 && --in_flight_ == 0) {
        status_strip_->settle();
      }
      return;
    }
    rp::dashboard::json_lite::Value root;
    if (!rp::dashboard::json_lite::parse(resp.json.toJson(QJsonDocument::Compact).toStdString(), root)) {
      set_role(DashboardRole::Partner);
      if (in_flight_ > 0 && --in_flight_ == 0) status_strip_->settle();
      return;
    }
    set_role(parse_session_role(root));
    if (in_flight_ > 0 && --in_flight_ == 0) status_strip_->settle();
  });
#endif
}

TagQueryDraft CrawlWidget::current_draft() const {
  TagQueryDraft q = empty_query_draft();
  q.include = split_tags(include_edit_->text().toStdString());
  q.exclude = split_tags(exclude_edit_->text().toStdString());
  const std::string rating = rating_edit_->text().trimmed().toStdString();
  if (!rating.empty()) q.rating = rating;
  return q;
}

void CrawlWidget::set_draft(const TagQueryDraft& q) {
  auto join = [](const std::vector<std::string>& v) {
    std::string out;
    for (size_t i = 0; i < v.size(); ++i) {
      if (i) out += ", ";
      out += v[i];
    }
    return out;
  };
  include_edit_->setText(QString::fromStdString(join(q.include)));
  exclude_edit_->setText(QString::fromStdString(join(q.exclude)));
  rating_edit_->setText(q.rating ? QString::fromStdString(*q.rating) : QString());
  rebuild_exclude_chips();
}

void CrawlWidget::show_source_status(const std::string& source, const std::string& sources_json) {
  const query_desk::SourceStatus status = query_desk::source_status_from_json(sources_json, source);
  rate_label_->setText(QString::fromStdString(status.rate_line));
  paid_label_->setText(QString::fromStdString(status.paid_line));
  paid_label_->setToolTip(QString::fromStdString(status.paid_notes));
}

void CrawlWidget::show_preview_metrics(const std::string& preview_json) {
  const query_desk::PreviewMetrics metrics = query_desk::preview_metrics_from_json(preview_json);
  pass_label_->setText(QString::fromStdString(metrics.pass_line));
  hits_label_->setText(QString::fromStdString(metrics.character_line));
  samples_label_->setText(QString::fromStdString(metrics.samples_line));
}

void CrawlWidget::remove_shown_chip(const query_chips::ChipView& chip) {
  const bool partner = role_ == DashboardRole::Partner;
  if (!query_chips::chip_remove_allowed(chip, partner)) return;
  TagQueryDraft draft = current_draft();
  query_chips::try_remove_transient(draft.exclude, chip, partner);
  preview_chips_.erase(std::remove_if(preview_chips_.begin(), preview_chips_.end(),
                                      [&](const query_chips::ChipView& item) {
                                        return item.tag == chip.tag &&
                                               !query_chips::chip_is_permanent(item);
                                      }),
                       preview_chips_.end());
  set_draft(draft);
}

void CrawlWidget::rebuild_exclude_chips() {
  QLayout* layout = exclude_chips_host_->layout();
  while (QLayoutItem* item = layout->takeAt(0)) {
    delete item->widget();
    delete item;
  }
  const bool partner = role_ == DashboardRole::Partner;
  const std::vector<query_chips::ChipView> chips =
      query_chips::merge_exclude_chips(preview_chips_, current_draft().exclude);
  for (const query_chips::ChipView& chip : chips) {
    if (query_chips::chip_is_permanent(chip)) continue;  // in the locked rules list
    auto* frame = new QFrame(exclude_chips_host_);
    frame->setObjectName(QStringLiteral("crawl-chip"));
    frame->setProperty("chipTag", QString::fromStdString(chip.tag));
    frame->setProperty("chipBadge", QString::fromStdString(chip.badge));
    frame->setToolTip(QString::fromStdString(chip.reason));
    auto* row = new QHBoxLayout(frame);
    ui::theme_gaps(frame, row, nullptr, {"space_sm", "space_xxs"});
    const QString label = QStringLiteral("[%1] %2")
                              .arg(QString::fromStdString(chip.badge),
                                   QString::fromStdString(chip.tag));
    row->addWidget(new QLabel(label, frame));
    if (query_chips::chip_remove_allowed(chip, partner)) {
      auto* remove = new QPushButton(QStringLiteral("×"), frame);
      remove->setObjectName(QStringLiteral("crawl-chip-remove"));
      remove->setProperty("chipTag", QString::fromStdString(chip.tag));
      remove->setFlat(true);
      remove->setToolTip(QString::fromStdString(chip.reason));
      row->addWidget(remove);
      connect(remove, &QPushButton::clicked, this, [this, chip] { remove_shown_chip(chip); });
    }
    layout->addWidget(frame);
  }
  layout->addItem(new QSpacerItem(0, 0, QSizePolicy::Expanding, QSizePolicy::Minimum));
}

void CrawlWidget::set_role(DashboardRole role) {
  role_ = role;
  const bool partner = role == DashboardRole::Partner;
  dry_run_box_->setEnabled(!partner);
  enqueue_btn_->setEnabled(!partner && !busy_);
  source_box_->setEnabled(!partner);
  include_edit_->setEnabled(!partner);
  exclude_edit_->setEnabled(!partner);
  rating_edit_->setEnabled(!partner);
  output_dir_edit_->setEnabled(!partner);
  output_browse_btn_->setEnabled(!partner);
  max_items_box_->setEnabled(!partner);
  if (partner) dry_run_box_->setChecked(true);
  enqueue_btn_->setText(dry_run_box_->isChecked() ? "Queue dry-run crawl" : "Queue crawl (overseer)");
  rebuild_exclude_chips();
}

CrawlScreen::CrawlScreen(QWidget* parent) { widget_ = new CrawlWidget(parent); }

rp::dashboard::ScreenDescriptor CrawlScreen::descriptor() const {
  return {"crawl", "Crawl", "Dataset & Models",
          "Enqueue source crawls with a tag query; dry-run default, live needs overseer"};
}

void CrawlScreen::attach(const rp::dashboard::ScreenContext& ctx) {
  ctx_ = ctx;
  widget_->set_api(ctx.api);
}

void CrawlScreen::on_activated(const rp::dashboard::NavigationRequest&) { widget_->reload_session(); }

}  // namespace rp::dashboard::crawl
