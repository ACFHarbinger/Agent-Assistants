#include "app/pipeline_status_strip.hpp"

#include "core/json/json_util.hpp"
#include "net/api_client.hpp"

#include <QComboBox>
#include <QHBoxLayout>
#include <QJsonObject>
#include <QLabel>
#include <QPointer>
#include <QProgressBar>
#include <QPushButton>
#include <QSignalBlocker>

#include <algorithm>
#include <cctype>

namespace rp::dashboard {

namespace {

std::string to_lower(std::string s) {
    for (char& c : s) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return s;
}

bool is_terminal_state(const std::string& state) {
    const std::string low = to_lower(state);
    return low == "succeeded" || low == "failed" || low == "cancelled" ||
           low == "canceled" || low == "interrupted" || low == "done";
}

QString short_id(const std::string& id) {
    return QString::fromStdString(id.substr(0, std::min<size_t>(10, id.size())));
}

}  // namespace

std::vector<ActivePipelineJob> parse_active_pipeline_jobs(const std::string& raw_body) {
    std::vector<ActivePipelineJob> out;
    json_util::JsonValue root;
    if (!json_util::json_parse(raw_body, root)) return out;
    const json_util::JsonValue* arr = root.is_array() ? &root : root.find("jobs");
    if (!arr || !arr->is_array()) return out;
    for (const auto& item : *arr->as_array()) {
        if (!item.is_object()) continue;
        const auto* id_val = item.find("id");
        const auto* state_val = item.find("state");
        if (!id_val || !id_val->is_string() || id_val->as_string().empty()) continue;
        const std::string state = state_val ? state_val->as_string() : "";
        if (is_terminal_state(state)) continue;
        ActivePipelineJob job;
        job.id = id_val->as_string();
        if (const auto* k = item.find("kind")) job.kind = k->as_string();
        job.state = state.empty() ? "queued" : state;
        if (const auto* p = item.find("progress"); p && p->is_number()) {
            job.progress = std::clamp(p->as_double(-1.0), 0.0, 1.0);
        }
        if (const auto* st = item.find("status_text")) job.status_text = st->as_string();
        out.push_back(std::move(job));
    }
    return out;
}

PipelineStatusStrip::PipelineStatusStrip(QWidget* parent) : QFrame(parent) {
    setObjectName(QStringLiteral("pipelineStatusStrip"));
    setAccessibleName(QStringLiteral("Active pipeline jobs strip"));
    auto* lay = new QHBoxLayout(this);
    lay->setContentsMargins(12, 3, 12, 3);
    lay->setSpacing(8);

    summary_label_ = new QLabel(this);
    summary_label_->setObjectName(QStringLiteral("pipelineStripSummary"));
    summary_label_->setTextFormat(Qt::PlainText);
    lay->addWidget(summary_label_, 1);

    job_combo_ = new QComboBox(this);
    job_combo_->setObjectName(QStringLiteral("pipelineStripJobCombo"));
    job_combo_->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
    job_combo_->setMinimumContentsLength(18);
    job_combo_->hide();
    lay->addWidget(job_combo_);

    progress_bar_ = new QProgressBar(this);
    progress_bar_->setObjectName(QStringLiteral("pipelineStripProgress"));
    progress_bar_->setMaximumWidth(140);
    progress_bar_->setMaximumHeight(14);
    progress_bar_->setTextVisible(false);
    lay->addWidget(progress_bar_);

    cancel_btn_ = new QPushButton(QStringLiteral("Cancel"), this);
    cancel_btn_->setObjectName(QStringLiteral("pipelineStripCancelBtn"));
    cancel_btn_->setToolTip(QStringLiteral("Cancel the active /jobs/pipeline job"));
    lay->addWidget(cancel_btn_);

    connect(job_combo_, qOverload<int>(&QComboBox::currentIndexChanged), this,
            [this](int) { rebuild_ui(); });
    connect(cancel_btn_, &QPushButton::clicked, this,
            &PipelineStatusStrip::trigger_cancel_selected);

    hide();
}

void PipelineStatusStrip::refresh() {
    if (!api_ || poll_in_flight_) return;
    poll_in_flight_ = true;
    QPointer<PipelineStatusStrip> self(this);
    api_->get_json(QStringLiteral("/jobs/pipeline?limit=20&summary=1"),
                   [self](const ApiResponse& res) {
                       if (!self) return;
                       self->poll_in_flight_ = false;
                       if (!res.ok) return;
                       self->apply_pipeline_jobs_json(res.raw_body.toStdString());
                   });
}

void PipelineStatusStrip::apply_pipeline_jobs_json(const std::string& raw_body) {
    active_jobs_ = parse_active_pipeline_jobs(raw_body);
    const std::string prev_id = selected_job_id();
    {
        const QSignalBlocker block(job_combo_);
        job_combo_->clear();
        for (const auto& j : active_jobs_) {
            const QString label = QStringLiteral("%1 · %2 (%3)")
                                      .arg(QString::fromStdString(j.kind.empty() ? "job" : j.kind),
                                           short_id(j.id),
                                           QString::fromStdString(j.state));
            job_combo_->addItem(label, QString::fromStdString(j.id));
        }
        const int idx = job_combo_->findData(QString::fromStdString(prev_id));
        job_combo_->setCurrentIndex(idx >= 0 ? idx : (active_jobs_.empty() ? -1 : 0));
    }
    rebuild_ui();
    emit jobs_changed(static_cast<int>(active_jobs_.size()));
}

std::string PipelineStatusStrip::selected_job_id() const {
    if (!job_combo_ || job_combo_->currentIndex() < 0) return {};
    return job_combo_->currentData().toString().toStdString();
}

QString PipelineStatusStrip::summary_text() const {
    return summary_label_ ? summary_label_->text() : QString();
}

void PipelineStatusStrip::rebuild_ui() {
    if (active_jobs_.empty()) {
        summary_label_->clear();
        cancel_btn_->setEnabled(false);
        hide();
        return;
    }
    const int idx = std::clamp(job_combo_->currentIndex(), 0, static_cast<int>(active_jobs_.size()) - 1);
    const auto& job = active_jobs_[static_cast<size_t>(idx)];
    const QString kind = QString::fromStdString(job.kind.empty() ? "pipeline" : job.kind);
    QString text = QStringLiteral("Pipeline %1 [%2]: %3")
                       .arg(kind, short_id(job.id), QString::fromStdString(job.state));
    if (job.progress >= 0.0) {
        const int pct = static_cast<int>(job.progress * 100.0 + 0.5);
        text += QStringLiteral(" %1%").arg(pct);
        progress_bar_->setRange(0, 100);
        progress_bar_->setValue(pct);
    } else {
        progress_bar_->setRange(0, 0);
    }
    if (!job.status_text.empty()) {
        text += QStringLiteral(" · %1").arg(QString::fromStdString(job.status_text));
    }
    if (active_jobs_.size() > 1) {
        text += QStringLiteral(" (+%1 more)").arg(active_jobs_.size() - 1);
    }
    summary_label_->setText(text);
    job_combo_->setVisible(active_jobs_.size() > 1);
    const bool cancelling = to_lower(job.state) == "cancelling";
    cancel_btn_->setEnabled(!cancelling);
    cancel_btn_->setText(cancelling ? QStringLiteral("Cancelling…") : QStringLiteral("Cancel"));
    show();
}

void PipelineStatusStrip::trigger_cancel_selected() {
    const std::string id = selected_job_id();
    if (id.empty()) return;
    emit cancel_requested(QString::fromStdString(id));
    cancel_job_http(id);
}

void PipelineStatusStrip::cancel_job_http(const std::string& job_id) {
    if (!api_) return;
    cancel_btn_->setEnabled(false);
    cancel_btn_->setText(QStringLiteral("Cancelling…"));
    const QString path = QString::fromStdString(
        "/jobs/pipeline/" + json_util::url_encode(job_id) + "/cancel");
    QPointer<PipelineStatusStrip> self(this);
    api_->post_json(path, QJsonObject{}, [self](const ApiResponse& res) {
        if (!self) return;
        if (!res.ok) {
            self->cancel_btn_->setEnabled(true);
            self->cancel_btn_->setText(QStringLiteral("Cancel"));
            return;
        }
        self->refresh();
    });
}

}  // namespace rp::dashboard
