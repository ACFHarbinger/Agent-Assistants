#include "report_card_screen.hpp"

#include <QHBoxLayout>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLayoutItem>

#include "ui/theme/theme_colors.hpp"

#if defined(RP_DASHBOARD_HAS_API_CLIENT) && RP_DASHBOARD_HAS_API_CLIENT
#include "net/api_client.hpp"
#endif

namespace rp::dashboard::report_card {

namespace {

const char* tone_for(const std::string& colour) {
  if (colour == "green") return "ok";
  if (colour == "yellow") return "warn";
  if (colour == "red") return "error";
  return "muted";
}

}  // namespace

ReportCardWidget::ReportCardWidget(QWidget* parent) : QWidget(parent) { build_ui(); }

void ReportCardWidget::build_ui() {
  auto* layout = new QVBoxLayout(this);
  status_strip_ = new rp::dashboard::common::ScreenStatusStrip(this);
  layout->addWidget(status_strip_);
  connect(status_strip_, &rp::dashboard::common::ScreenStatusStrip::retry_clicked, this,
          [this] { reload(); });

  note_ = new QLabel("Advisory only. The overseer picks the checkpoint.", this);
  note_->setObjectName("reportCardNote");
  note_->setWordWrap(true);
  rp::dashboard::ui::set_label_tone(note_, "muted");
  layout->addWidget(note_);

  auto* row = new QHBoxLayout();
  run_edit_ = new QLineEdit(this);
  run_edit_->setObjectName("reportCardRun");
  run_edit_->setPlaceholderText("training run name");
  load_btn_ = new QPushButton("Load card", this);
  load_btn_->setObjectName("reportCardLoad");
  connect(load_btn_, &QPushButton::clicked, this, [this] { reload(); });
  row->addWidget(run_edit_);
  row->addWidget(load_btn_);
  layout->addLayout(row);

  error_ = new QLabel(this);
  error_->setObjectName("reportCardError");
  layout->addWidget(error_);

  for (int i = 0; i < 3; ++i) {
    question_[i] = new QLabel(this);
    question_[i]->setObjectName(QStringLiteral("reportCardQuestion%1").arg(i));
    answer_[i] = new QLabel(this);
    answer_[i]->setObjectName(QStringLiteral("reportCardAnswer%1").arg(i));
    threshold_[i] = new QLabel(this);
    threshold_[i]->setObjectName(QStringLiteral("reportCardThreshold%1").arg(i));
    threshold_[i]->setWordWrap(true);
    source_[i] = new QLabel(this);
    source_[i]->setObjectName(QStringLiteral("reportCardSource%1").arg(i));
    chips_[i] = new QWidget(this);
    chips_[i]->setObjectName(QStringLiteral("reportCardChips%1").arg(i));
    auto* chip_layout = new QHBoxLayout(chips_[i]);
    chip_layout->setContentsMargins(0, 0, 0, 0);
    layout->addWidget(question_[i]);
    layout->addWidget(answer_[i]);
    layout->addWidget(threshold_[i]);
    layout->addWidget(source_[i]);
    layout->addWidget(chips_[i]);
  }

  evidence_ = new QLabel(this);
  evidence_->setObjectName("reportCardEvidence");
  evidence_->setWordWrap(true);
  layout->addWidget(evidence_);

  auto* tourney = new QLabel("Blind checkpoint tournament", this);
  tourney->setObjectName("reportCardTournamentTitle");
  layout->addWidget(tourney);
  pair_label_ = new QLabel("No pair yet", this);
  pair_label_->setObjectName("reportCardPair");
  layout->addWidget(pair_label_);
  auto* picks = new QHBoxLayout();
  left_btn_ = new QPushButton("Left", this);
  left_btn_->setObjectName("reportCardPickLeft");
  right_btn_ = new QPushButton("Right", this);
  right_btn_->setObjectName("reportCardPickRight");
  connect(left_btn_, &QPushButton::clicked, this, [this] { pick(true); });
  connect(right_btn_, &QPushButton::clicked, this, [this] { pick(false); });
  picks->addWidget(left_btn_);
  picks->addWidget(right_btn_);
  layout->addLayout(picks);
  ranking_ = new QListWidget(this);
  ranking_->setObjectName("reportCardRanking");
  layout->addWidget(ranking_);
}

void ReportCardWidget::set_api(ApiClient* api) { api_ = api; }

void ReportCardWidget::reload() {
  error_->clear();
  const QString run = run_edit_->text().trimmed();
  if (run.isEmpty()) {
    status_strip_->set_error(QStringLiteral("Name a training run"));
    return;
  }
  status_strip_->set_loading(QStringLiteral("Loading the report card…"));
#if defined(RP_DASHBOARD_HAS_API_CLIENT) && RP_DASHBOARD_HAS_API_CLIENT
  if (!api_) {
    status_strip_->settle();
    return;
  }
  api_->get_json(QString::fromStdString(report_url(run.toStdString())), this,
                 [this](const ApiResponse& resp) {
                   if (!resp.ok) {
                     status_strip_->set_error(resp.error.isEmpty()
                                                  ? QStringLiteral("Cannot reach the control server")
                                                  : resp.error);
                     error_->setText(resp.error);
                     return;
                   }
                   ReportCard card;
                   const auto body = resp.json.toJson(QJsonDocument::Compact).toStdString();
                   if (!parse_report_card_json(body, card)) {
                     status_strip_->set_error(QStringLiteral("report card: invalid JSON"));
                     return;
                   }
                   set_card(card);
                   status_strip_->settle();
                 });
  api_->get_json(QStringLiteral("/research/bench/tournament"), this,
                 [this](const ApiResponse& resp) {
                   if (!resp.ok) return;
                   TournamentView view;
                   const auto body = resp.json.toJson(QJsonDocument::Compact).toStdString();
                   if (parse_tournament_json(body, view)) set_tournament(view);
                 });
#else
  status_strip_->settle();
#endif
}

void ReportCardWidget::set_card(const ReportCard& card) {
  card_ = card;
  card_loaded_ = true;
  render_card();
}

void ReportCardWidget::set_tournament(const TournamentView& view) {
  tournament_ = view;
  render_tournament();
}

QString ReportCardWidget::evidence_text() const { return evidence_->text(); }

void ReportCardWidget::render_card() {
  note_->setText(QString::fromStdString(
      card_.note.empty() ? "Advisory only. The overseer picks the checkpoint." : card_.note));
  for (int i = 0; i < 3; ++i) {
    auto* chip_layout = qobject_cast<QHBoxLayout*>(chips_[i]->layout());
    while (QLayoutItem* item = chip_layout->takeAt(0)) {
      delete item->widget();
      delete item;
    }
    if (i >= static_cast<int>(card_.answers.size())) {
      question_[i]->clear();
      answer_[i]->clear();
      threshold_[i]->clear();
      source_[i]->clear();
      continue;
    }
    const CardAnswer& answer = card_.answers[static_cast<size_t>(i)];
    question_[i]->setText(QString::fromStdString(answer.question));
    answer_[i]->setText(QString::fromStdString(answer.answer + " · " + answer.detail));
    answer_[i]->setProperty("colour", QString::fromStdString(colour_token(answer.colour)));
    rp::dashboard::ui::set_label_tone(answer_[i], tone_for(answer.colour));
    threshold_[i]->setText(QString::fromStdString("threshold: " + answer.threshold));
    source_[i]->setText(QString::fromStdString("source: " + answer.source));
    for (int c = 0; c < static_cast<int>(answer.evidence.size()); ++c) {
      const EvidenceChip& chip = answer.evidence[static_cast<size_t>(c)];
      auto* btn = new QPushButton(QString::fromStdString(chip.label), chips_[i]);
      btn->setObjectName(QStringLiteral("reportCardChip%1_%2").arg(i).arg(c));
      connect(btn, &QPushButton::clicked, this, [this, i, c] { show_evidence(i, c); });
      chip_layout->addWidget(btn);
    }
    chip_layout->addStretch();
  }
}

void ReportCardWidget::show_evidence(int answer_index, int chip_index) {
  if (answer_index < 0 || answer_index >= static_cast<int>(card_.answers.size())) return;
  const auto& chips = card_.answers[static_cast<size_t>(answer_index)].evidence;
  if (chip_index < 0 || chip_index >= static_cast<int>(chips.size())) return;
  const EvidenceChip& chip = chips[static_cast<size_t>(chip_index)];
  QString text = QString::fromStdString(chip.label + " · " + chip.source);
  if (chip.has_step) text += QStringLiteral(" · step %1").arg(chip.step);
  if (chip.has_value) text += QStringLiteral(" · %1").arg(chip.value, 0, 'g', 6);
  evidence_->setText(text);
}

void ReportCardWidget::render_tournament() {
  ranking_->clear();
  if (!tournament_.next_left.empty() && !tournament_.next_right.empty()) {
    pair_label_->setText(QStringLiteral("Pair: %1 vs %2")
                             .arg(QString::fromStdString(tournament_.next_left),
                                  QString::fromStdString(tournament_.next_right)));
  }
  for (const auto& row : tournament_.leaderboard) {
    ranking_->addItem(QStringLiteral("%1  rating %2  CI [%3, %4]")
                          .arg(QString::fromStdString(row.item))
                          .arg(row.rating, 0, 'f', 3)
                          .arg(row.ci_lo, 0, 'f', 3)
                          .arg(row.ci_hi, 0, 'f', 3));
  }
}

void ReportCardWidget::pick(bool left) {
#if defined(RP_DASHBOARD_HAS_API_CLIENT) && RP_DASHBOARD_HAS_API_CLIENT
  if (!api_ || tournament_.next_left.empty()) return;
  QJsonObject payload;
  payload.insert("left", QString::fromStdString(tournament_.next_left));
  payload.insert("right", QString::fromStdString(tournament_.next_right));
  payload.insert("choice", left ? "left" : "right");
  api_->post_json(QStringLiteral("/research/bench/tournament/pick"), payload, this,
                  [this](const ApiResponse& resp) {
                    if (!resp.ok) {
                      error_->setText(resp.error);
                      return;
                    }
                    TournamentView view;
                    const auto body = resp.json.toJson(QJsonDocument::Compact).toStdString();
                    if (parse_tournament_json(body, view)) set_tournament(view);
                  });
#else
  (void)left;
#endif
}

ReportCardScreen::ReportCardScreen(QWidget* parent) { widget_ = new ReportCardWidget(parent); }

rp::dashboard::ScreenDescriptor ReportCardScreen::descriptor() const {
  return {"report_card", "Report Card", "Creation & Pipeline",
          "Advisory training report card and blind checkpoint tournament"};
}

void ReportCardScreen::attach(const rp::dashboard::ScreenContext& ctx) {
  ctx_ = ctx;
  widget_->set_api(ctx.api);
}

void ReportCardScreen::on_activated(const rp::dashboard::NavigationRequest& request) {
  if (!request.params.empty()) {
    auto it = request.params.find("run");
    if (it != request.params.end()) {
      widget_->findChild<QLineEdit*>("reportCardRun")->setText(QString::fromStdString(it->second));
    }
  }
  widget_->reload();
}

}  // namespace rp::dashboard::report_card
