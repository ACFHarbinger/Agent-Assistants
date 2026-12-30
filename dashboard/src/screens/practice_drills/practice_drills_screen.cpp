#include "practice_drills_screen.hpp"

#include <QJsonDocument>
#include <QJsonObject>
#include <QVBoxLayout>

#include "core/json/json_lite.hpp"

#if defined(RP_DASHBOARD_HAS_API_CLIENT) && RP_DASHBOARD_HAS_API_CLIENT
#include "net/api_client.hpp"
#endif

namespace rp::dashboard::practice_drills {

PracticeDrillsWidget::PracticeDrillsWidget(QWidget* parent) : QWidget(parent) { build_ui(); }

void PracticeDrillsWidget::build_ui() {
  auto* layout = new QVBoxLayout(this);
  status_strip_ = new rp::dashboard::common::ScreenStatusStrip(this);
  layout->addWidget(status_strip_);
  connect(status_strip_, &rp::dashboard::common::ScreenStatusStrip::retry_clicked, this,
          [this] { reload(); });

  error_label_ = new QLabel(this);
  error_label_->setObjectName(QStringLiteral("practiceDrillsError"));
  layout->addWidget(error_label_);

  drill_box_ = new QComboBox(this);
  drill_box_->setObjectName(QStringLiteral("practiceDrillsList"));
  layout->addWidget(drill_box_);
  connect(drill_box_, &QComboBox::currentIndexChanged, this, [this](int) { show_selected(); });

  prompt_ = new QLabel(this);
  prompt_->setObjectName(QStringLiteral("practiceDrillsPrompt"));
  prompt_->setWordWrap(true);
  layout->addWidget(prompt_);

  attempt_ = new QPlainTextEdit(this);
  attempt_->setObjectName(QStringLiteral("practiceDrillsAttempt"));
  attempt_->setPlaceholderText(QStringLiteral("Write your attempt. The checker will not fill this in."));
  layout->addWidget(attempt_);

  submit_ = new QPushButton(QStringLiteral("Submit attempt"), this);
  submit_->setObjectName(QStringLiteral("practiceDrillsSubmit"));
  layout->addWidget(submit_);
  connect(submit_, &QPushButton::clicked, this, [this] { submit_attempt(); });

  result_ = new QLabel(this);
  result_->setObjectName(QStringLiteral("practiceDrillsResult"));
  result_->setWordWrap(true);
  layout->addWidget(result_);
}

void PracticeDrillsWidget::set_api(ApiClient* api) { api_ = api; }

void PracticeDrillsWidget::reload() {
#if defined(RP_DASHBOARD_HAS_API_CLIENT) && RP_DASHBOARD_HAS_API_CLIENT
  if (!api_) return;
  status_strip_->set_loading(QStringLiteral("Loading practice drills…"));
  api_->get_json("/practice-drills", [this](const ApiResponse& resp) {
    if (!resp.ok) {
      status_strip_->set_error(resp.error.isEmpty() ? QStringLiteral("Cannot reach the control server")
                                                    : resp.error);
      error_label_->setText(QStringLiteral("practice drills failed: ") + resp.error);
      return;
    }
    json_lite::Value root;
    if (!json_lite::parse(resp.json.toJson(QJsonDocument::Compact).toStdString(), root)) {
      error_label_->setText(QStringLiteral("practice drills: invalid JSON"));
      return;
    }
    DrillList list;
    if (!parse_drill_list(root, list)) {
      error_label_->setText(QStringLiteral("practice drills: unexpected shape"));
      return;
    }
    status_strip_->settle();
    error_label_->clear();
    set_drills(list);
  });
#endif
}

void PracticeDrillsWidget::set_drills(const DrillList& list) {
  drills_ = list;
  drill_box_->blockSignals(true);
  drill_box_->clear();
  for (const auto& row : drills_.drills) {
    drill_box_->addItem(QString::fromStdString(row.kind + " · " + row.title),
                        QString::fromStdString(row.id));
  }
  drill_box_->blockSignals(false);
  show_selected();
}

void PracticeDrillsWidget::show_selected() {
  const int index = drill_box_->currentIndex();
  if (index < 0 || index >= static_cast<int>(drills_.drills.size())) {
    prompt_->clear();
    return;
  }
  const auto& row = drills_.drills[static_cast<size_t>(index)];
  prompt_->setText(QString::fromStdString(row.prompt));
  // Restore Cross's last attempt only. Never paste a solver solution.
  if (!row.last_attempt.empty() && attempt_->toPlainText().isEmpty()) {
    attempt_->setPlainText(QString::fromStdString(row.last_attempt));
  }
}

void PracticeDrillsWidget::submit_attempt() {
  const int index = drill_box_->currentIndex();
  if (index < 0 || index >= static_cast<int>(drills_.drills.size())) return;
  const std::string id = drills_.drills[static_cast<size_t>(index)].id;
  const std::string attempt = attempt_->toPlainText().toStdString();
#if defined(RP_DASHBOARD_HAS_API_CLIENT) && RP_DASHBOARD_HAS_API_CLIENT
  if (!api_) return;
  const auto payload = build_submit_payload(attempt);
  const QJsonObject obj =
      QJsonDocument::fromJson(QString::fromStdString(json_lite::dump(payload)).toUtf8()).object();
  api_->post_json(QStringLiteral("/practice-drills/") + QString::fromStdString(id) +
                      QStringLiteral("/submit"),
                  obj, [this, attempt](const ApiResponse& resp) {
                    if (!resp.ok) {
                      result_->setText(QStringLiteral("submit failed: ") + resp.error);
                      return;
                    }
                    json_lite::Value root;
                    if (!json_lite::parse(resp.json.toJson(QJsonDocument::Compact).toStdString(),
                                          root)) {
                      result_->setText(QStringLiteral("check: invalid JSON"));
                      return;
                    }
                    CheckResult check;
                    if (!parse_check_result(root, check)) {
                      result_->setText(QStringLiteral("check: unexpected shape"));
                      return;
                    }
                    apply_check_result(check);
                    // Keep the editor as Cross wrote it, even when the checker rejects.
                    if (attempt_->toPlainText().toStdString() != attempt) {
                      attempt_->setPlainText(QString::fromStdString(attempt));
                    }
                  });
#else
  (void)attempt;
#endif
}

void PracticeDrillsWidget::apply_check_result(const CheckResult& result) {
  QString text = QString::fromStdString(result.verdict + ": " + result.detail);
  if (result.rewritten) {
    text += QStringLiteral(" (checker reported a rewrite; attempt kept as submitted)");
  }
  result_->setText(text);
}

PracticeDrillsScreen::PracticeDrillsScreen(QWidget* parent) {
  widget_ = new PracticeDrillsWidget(parent);
}

rp::dashboard::ScreenDescriptor PracticeDrillsScreen::descriptor() const {
  return {"practice-drills", "Practice Drills", "Command & Telemetry",
          "Lean proofs, optimization models and routing checked against solvers"};
}

void PracticeDrillsScreen::attach(const rp::dashboard::ScreenContext& ctx) {
  ctx_ = ctx;
  widget_->set_api(ctx.api);
}

void PracticeDrillsScreen::on_activated(const rp::dashboard::NavigationRequest&) { widget_->reload(); }

}  // namespace rp::dashboard::practice_drills
