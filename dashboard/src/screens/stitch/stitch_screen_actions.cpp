#include "stitch_screen.hpp"

#include "workspace_model.hpp"

#include <QApplication>
#include <QCheckBox>
#include <QClipboard>
#include <QComboBox>
#include <QFileDialog>
#include <QFileInfo>
#include <QFormLayout>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QPixmap>
#include <QPointer>
#include <QPushButton>
#include <QScrollArea>
#include <QSpinBox>
#include <QSplitter>
#include <QVBoxLayout>

#include <algorithm>
#include <set>

namespace rp::dashboard::stitch {

void StitchWidget::cancel_stitch_job_http(const std::string& job_id) {
    post_json_raw("/jobs/pipeline/" + rp::dashboard::json_util::url_encode(job_id) + "/cancel", "{}",
                  [this](bool ok, const std::string& resp, const QString& err) {
                      if (!ok) {
                          emit status_message("Cancel failed: " + err);
                          return;
                      }
                      if (!resp.empty()) apply_job_json(resp);
                      refresh_recent_jobs();
                  });
}

void StitchWidget::on_poll_active_job() {
    if (!active_job_.has_value() || active_job_->id.empty() || active_job_->is_terminal()) {
        poll_timer_.stop();
        return;
    }
    const std::string id = active_job_->id;
    get_raw("/jobs/pipeline/" + rp::dashboard::json_util::url_encode(id),
            [this](bool ok, const QByteArray& bytes, const QString&) {
                if (!ok) return;
                apply_job_json(bytes.toStdString());
                if (active_job_.has_value() && active_job_->is_terminal()) {
                    poll_timer_.stop();
                    refresh_recent_jobs();
                    if (active_job_->state == "succeeded" && active_job_->result.has_value()) {
                        emit status_message("Stitch succeeded: " +
                                            QString::fromStdString(active_job_->result->output_path));
                    } else {
                        emit status_message("Stitch finished with state: " +
                                            QString::fromStdString(active_job_->state));
                    }
                }
            });
}

void StitchWidget::on_add_images() {
    const QStringList files = QFileDialog::getOpenFileNames(
        this, "Select Images to Stitch", QString(),
        "Images (*.png *.jpg *.jpeg *.webp *.bmp);;All Files (*)");
    if (files.isEmpty()) return;
    const bool had = !state_.inputs.empty();
    std::vector<StitchInputItem> incoming;
    std::vector<std::string> raw_paths;
    for (const auto& f : files) {
        incoming.push_back({f.toStdString(), std::nullopt, "", std::nullopt});
        raw_paths.push_back(f.toStdString());
    }
    state_.inputs = merge_stitch_inputs(state_.inputs, incoming);
    if (!had && !state_.stem_touched) {
        state_.stem = derive_stem_from_inputs(raw_paths);
        syncing_ = true;
        stem_edit_->setText(QString::fromStdString(state_.stem));
        syncing_ = false;
    }
    rebuild_inputs_list();
    refresh_ui();
}

void StitchWidget::on_add_draft() {
    const QString raw = path_draft_edit_->text().trimmed();
    if (raw.isEmpty()) return;
    apply_inputs_param(raw.toStdString());
    path_draft_edit_->clear();
}

void StitchWidget::on_move_up() {
    int row = inputs_list_->currentRow();
    if (row > 0 && move_stitch_input(state_.inputs, static_cast<size_t>(row), -1)) {
        rebuild_inputs_list();
        inputs_list_->setCurrentRow(row - 1);
    }
}

void StitchWidget::on_move_down() {
    int row = inputs_list_->currentRow();
    if (row >= 0 && move_stitch_input(state_.inputs, static_cast<size_t>(row), 1)) {
        rebuild_inputs_list();
        inputs_list_->setCurrentRow(row + 1);
    }
}

void StitchWidget::on_remove_input() {
    int row = inputs_list_->currentRow();
    if (row >= 0 && static_cast<size_t>(row) < state_.inputs.size()) {
        state_.inputs.erase(state_.inputs.begin() + row);
        rebuild_inputs_list();
        refresh_ui();
    }
}

void StitchWidget::on_reverse_inputs() {
    std::reverse(state_.inputs.begin(), state_.inputs.end());
    rebuild_inputs_list();
}

void StitchWidget::on_clear_inputs() {
    state_.inputs.clear();
    state_.stem = "stitch";
    state_.stem_touched = false;
    syncing_ = true;
    stem_edit_->setText("stitch");
    syncing_ = false;
    rebuild_inputs_list();
    refresh_ui();
}

void StitchWidget::on_browse_out_dir() {
    const QString dir = QFileDialog::getExistingDirectory(this, "Select Stitch Output Folder", out_dir_edit_->text());
    if (!dir.isEmpty()) out_dir_edit_->setText(dir);
}

void StitchWidget::on_control_changed() {
    if (syncing_) return;
    if (auto m = parse_stitch_mode(mode_combo_->currentData().toString().toStdString())) state_.mode = *m;
    state_.spacing = spacing_spin_->value();
    if (auto a = parse_stitch_alignment(align_combo_->currentData().toString().toStdString())) state_.alignment = *a;
    state_.gif_ms = gif_ms_spin_->value();
    state_.grid_rows = grid_rows_spin_->value() > 0 ? std::optional<int>(grid_rows_spin_->value()) : std::nullopt;
    state_.grid_cols = grid_cols_spin_->value() > 0 ? std::optional<int>(grid_cols_spin_->value()) : std::nullopt;
    if (auto e = parse_pan_engine(pan_engine_combo_->currentData().toString().toStdString())) state_.pan_engine = *e;
    if (auto pm = parse_pan_mode(pan_mode_combo_->currentData().toString().toStdString())) state_.pan_mode = *pm;
    state_.out_dir = out_dir_edit_->text().trimmed().toStdString();
    state_.stem = stem_edit_->text().trimmed().toStdString();
    if (auto t = parse_content_tier(tier_combo_->currentData().toString().toStdString())) state_.content_tier = *t;
    state_.catalog = catalog_check_->isChecked();
    refresh_ui();
}

void StitchWidget::on_submit() {
    if (static_cast<int>(state_.inputs.size()) < state_.min_inputs()) return;
    if (!validate_stitch_output_dir(state_.out_dir).empty()) return;
    const JsonValue body = build_stitch_job_body(state_);
    const std::string body_str = rp::dashboard::json_util::json_stringify(body);
    emit submit_stitch_job_requested(QString::fromStdString(body_str));
    submit_stitch_job_http(body_str);
}

void StitchWidget::on_cancel() {
    if (active_job_.has_value() && !active_job_->is_terminal()) {
        emit cancel_stitch_job_requested(QString::fromStdString(active_job_->id));
        cancel_stitch_job_http(active_job_->id);
    }
}

void StitchWidget::on_copy_output_path() {
    if (active_job_.has_value() && active_job_->result.has_value() && QApplication::clipboard()) {
        QApplication::clipboard()->setText(QString::fromStdString(active_job_->result->output_path));
        emit status_message("Copied stitch output path to clipboard.");
    }
}

void StitchWidget::on_open_workspace() {
    if (active_job_.has_value() && can_open_in_workspace(active_job_->result)) {
        emit open_workspace_requested(QString::fromStdString(active_job_->result->output_path));
    }
}

void StitchWidget::on_open_inspect() {
    if (!active_job_.has_value() || !active_job_->result.has_value()) return;
    const std::string cur = active_job_->result->output_path;
    std::string other;
    for (const auto& j : recent_jobs_) {
        if (j.result.has_value() && !j.result->output_path.empty() && j.result->output_path != cur) {
            other = j.result->output_path;
            break;
        }
    }
    if (other.empty()) other = cur;
    const std::string uri = inspect_local_ab_target(cur, other);
    if (!uri.empty()) emit open_inspect_requested(QString::fromStdString(uri));
}

void StitchWidget::on_recent_job_selected() {
    const int row = recent_list_->currentRow();
    if (row < 0 || static_cast<size_t>(row) >= recent_jobs_.size()) return;
    active_job_ = recent_jobs_[static_cast<size_t>(row)];
    refresh_ui();
    update_preview_pixmap();
}

void StitchWidget::rebuild_inputs_list() {
    inputs_list_->clear();
    for (size_t i = 0; i < state_.inputs.size(); ++i) {
        inputs_list_->addItem(QString("%1. %2").arg(i + 1).arg(QString::fromStdString(state_.inputs[i].path)));
    }
}

void StitchWidget::rebuild_recent_jobs_list() {
    recent_list_->blockSignals(true);
    recent_list_->clear();
    for (const auto& j : recent_jobs_) {
        QString label = QString("[%1] %2").arg(QString::fromStdString(j.state), QString::fromStdString(j.id.substr(0, std::min<size_t>(10, j.id.size()))));
        if (j.result.has_value()) {
            const QFileInfo fi(QString::fromStdString(j.result->output_path));
            const QString eng = QString::fromStdString(j.result->engine_used.empty() ? j.result->mode : j.result->engine_used);
            label += QString(" · %1 (%2×%3, %4)")
                         .arg(fi.fileName(), QString::number(j.result->width), QString::number(j.result->height), eng);
        } else if (!j.error.empty()) {
            label += " · " + QString::fromStdString(j.error);
        }
        recent_list_->addItem(label);
    }
    recent_list_->blockSignals(false);
}

void StitchWidget::update_preview_pixmap() {
    if (!active_job_.has_value() || !active_job_->result.has_value() ||
        active_job_->result->output_path.empty()) {
        preview_label_->setPixmap(QPixmap());
        preview_label_->setText("No stitch preview yet");
        sidecar_label_->clear();
        return;
    }
    const QString path = QString::fromStdString(active_job_->result->output_path);
    QPixmap pm(path);
    if (!pm.isNull()) {
        const QSize target = preview_label_->size().expandedTo(QSize(420, 260));
        preview_label_->setPixmap(pm.scaled(target, Qt::KeepAspectRatio, Qt::SmoothTransformation));
        preview_label_->setText(QString());
    } else {
        preview_label_->setPixmap(QPixmap());
        preview_label_->setText("Output file not readable locally: " + path);
    }

    QStringList sc;
    const auto& r = *active_job_->result;
    if (!r.poses_path.empty()) sc << "poses: " + QFileInfo(QString::fromStdString(r.poses_path)).fileName();
    if (!r.match_graph_path.empty()) sc << "match_graph: " + QFileInfo(QString::fromStdString(r.match_graph_path)).fileName();
    if (!r.adjustments_path.empty()) sc << "adjustments: " + QFileInfo(QString::fromStdString(r.adjustments_path)).fileName();
    if (sc.isEmpty() && r.engine_used == "opencv") {
        sc << "OpenCV Stitcher output (Stitch Workspace is ASP-only).";
    }
    sidecar_label_->setText(sc.join("  |  "));
}

void StitchWidget::refresh_ui() {
    spacing_spin_->setEnabled(mode_uses_spacing(state_.mode));
    align_combo_->setEnabled(mode_uses_alignment(state_.mode));
    gif_ms_spin_->setEnabled(state_.mode == StitchMode::Gif);
    grid_rows_spin_->setEnabled(state_.mode == StitchMode::Grid);
    grid_cols_spin_->setEnabled(state_.mode == StitchMode::Grid);
    pan_engine_combo_->setEnabled(state_.mode == StitchMode::Panorama);
    pan_mode_combo_->setEnabled(state_.mode == StitchMode::Panorama && state_.pan_engine == PanEngine::Asp);

    const int next_n = compute_lowest_unused_n(known_outputs_, state_.stem, output_extension_for_mode(state_.mode));
    planned_label_->setText(QString::fromStdString(format_planned_output_name(state_.stem, state_.mode, next_n)));

    const std::string err = validate_stitch_output_dir(state_.out_dir);
    if (err.empty()) {
        error_label_->hide();
    } else {
        error_label_->setText(QString::fromStdString(err));
        error_label_->show();
    }

    submit_btn_->setEnabled(static_cast<int>(state_.inputs.size()) >= state_.min_inputs() && err.empty());
    cancel_btn_->setEnabled(active_job_.has_value() && !active_job_->is_terminal());

    const bool has_res = active_job_.has_value() && active_job_->result.has_value();
    copy_out_btn_->setEnabled(has_res);
    inspect_btn_->setEnabled(has_res);
    workspace_btn_->setEnabled(active_job_.has_value() && can_open_in_workspace(active_job_->result));

    if (active_job_.has_value()) {
        if (has_res) {
            result_label_->setText(
                QString("Output: %1 (%2×%3, engine=%4)")
                    .arg(QString::fromStdString(active_job_->result->output_path),
                         QString::number(active_job_->result->width),
                         QString::number(active_job_->result->height),
                         QString::fromStdString(active_job_->result->engine_used.empty()
                                                    ? active_job_->result->mode
                                                    : active_job_->result->engine_used)));
            // The job appends a note after " · " when it could not use every input.
            const auto note =
                QString::fromStdString(active_job_->status_text).section(QStringLiteral(" · "), 1);
            if (!note.isEmpty()) result_label_->setText(result_label_->text() + "\n" + note);
        } else {
            result_label_->setText(
                QString("Job %1: %2 %3")
                    .arg(QString::fromStdString(active_job_->id),
                         QString::fromStdString(active_job_->state),
                         QString::fromStdString(active_job_->error.empty() ? active_job_->status_text : active_job_->error)));
        }
    }
}

rp::dashboard::ScreenDescriptor StitchScreen::descriptor() const {
    return {"stitch", "Stitch", "Dataset & Models",
            "Join frames or stitch overlapping panoramas (ASP / OpenCV)"};
}

QWidget* StitchScreen::widget() {
    if (!widget_) widget_ = new StitchWidget();
    return widget_;
}

void StitchScreen::attach(const rp::dashboard::ScreenContext& ctx) {
    ctx_ = ctx;
    if (!widget_) widget_ = new StitchWidget();
    widget_->set_api_client(ctx_.api);
    QObject::connect(widget_, &StitchWidget::open_workspace_requested, widget_, [this](const QString& path) {
        if (ctx_.navigate) {
            ctx_.navigate(rp::dashboard::NavigationRequest{"stitch-workspace", {{"path", path.toStdString()}}});
        }
    });
    QObject::connect(widget_, &StitchWidget::open_inspect_requested, widget_, [this](const QString& uri) {
        if (ctx_.navigate) {
            ctx_.navigate(rp::dashboard::parse_navigation_uri(uri.toStdString()));
        }
    });
    QObject::connect(widget_, &StitchWidget::status_message, widget_, [this](const QString& msg) {
        if (ctx_.set_status) ctx_.set_status(msg.toStdString());
    });
}

void StitchScreen::on_activated(const rp::dashboard::NavigationRequest& req) {
    if (!widget_) return;
    widget_->refresh_recent_jobs();
    auto it = req.params.find("inputs");
    if (it != req.params.end() && !it->second.empty()) {
        widget_->apply_inputs_param(it->second);
    }
}

void StitchScreen::on_deactivated() {}

std::vector<rp::dashboard::ScreenCommand> StitchScreen::commands() {
    if (!widget_) return {};
    return {
        {"stitch.refresh_recent", "Refresh Recent Stitch Jobs", "Stitch", "F5",
         "reload recent stitch panorama jobs",
         [this]() { if (widget_) widget_->refresh_recent_jobs(); }},
        {"stitch.submit", "Submit Stitch Job", "Stitch", "",
         "run merge panorama layout gif",
         [this]() { if (widget_) widget_->submit_current_job(); }},
    };
}

}  // namespace rp::dashboard::stitch
