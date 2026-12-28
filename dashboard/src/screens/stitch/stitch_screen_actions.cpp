#include "stitch_screen.hpp"

#include "stitch_screen_handoff.hpp"
#include "workspace_model.hpp"
#include "ui/frame/contact_sheet_keys.hpp"

#include <QEvent>
#include <QKeyEvent>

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
#include <QListWidgetItem>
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
            [this, id](bool ok, const QByteArray& bytes, const QString&) {
                if (!ok) return;
                if (!active_job_.has_value() || active_job_->id != id) return;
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
        incoming.push_back({f.toStdString(), std::nullopt, "", std::nullopt, "", "", true, true, "", false});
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
    auto id_of = [](const StitchInputItem& item) {
        return item.member_id.empty() ? item.path : item.member_id;
    };
    auto find_index = [&](const std::string& id) {
        for (size_t i = 0; i < state_.inputs.size(); ++i) {
            if (id_of(state_.inputs[i]) == id) return i;
        }
        return state_.inputs.size();
    };

    std::vector<rp::dashboard::TriageRow> rows;
    rows.reserve(state_.inputs.size());
    for (const auto& item : state_.inputs) {
        const std::string id = id_of(item);
        auto mark = triage_.mark_of(id);
        if (mark == rp::dashboard::TriageMark::Unmarked) {
            if (!item.role_registration)
                mark = rp::dashboard::TriageMark::Hide;
            else if (!item.role_composite)
                mark = rp::dashboard::TriageMark::Bridge;
        }
        rows.push_back({id, item.shot_id, mark});
    }
    triage_.set_rows(std::move(rows));

    for (const auto& row : triage_.rows()) {
        const size_t index = find_index(row.id);
        if (index >= state_.inputs.size()) continue;
        auto& item = state_.inputs[index];
        item.role_registration = rp::dashboard::ContactSheetTriage::registration_role(row.mark);
        item.role_composite = rp::dashboard::ContactSheetTriage::composite_role(row.mark);
    }

    inputs_list_->clear();
    for (const auto& row : triage_.visible_rows()) {
        const size_t index = find_index(row.id);
        if (index >= state_.inputs.size()) continue;
        const auto& item = state_.inputs[index];
        QString label = handoff::format_input_row(index, item);
        if (row.mark != rp::dashboard::TriageMark::Unmarked)
            label += QString(" · %1").arg(rp::dashboard::triage_mark_label(row.mark));
        auto* lw = new QListWidgetItem(label, inputs_list_);
        lw->setData(Qt::UserRole, QString::fromStdString(row.id));
    }
    const std::string focused = triage_.focused_id();
    for (int i = 0; i < inputs_list_->count(); ++i) {
        if (inputs_list_->item(i)->data(Qt::UserRole).toString().toStdString() == focused) {
            inputs_list_->setCurrentRow(i);
            break;
        }
    }
    update_member_preview_banner();
}

bool StitchWidget::eventFilter(QObject* watched, QEvent* event) {
    if (watched == inputs_list_ && event->type() == QEvent::KeyPress) {
        keyPressEvent(static_cast<QKeyEvent*>(event));
        if (event->isAccepted()) return true;
    }
    return QWidget::eventFilter(watched, event);
}

void StitchWidget::keyPressEvent(QKeyEvent* event) {
    std::vector<std::string> selected;
    if (inputs_list_ && inputs_list_->currentItem())
        selected.push_back(inputs_list_->currentItem()->data(Qt::UserRole).toString().toStdString());
    if (rp::dashboard::apply_contact_sheet_key(triage_, event, selected)) {
        rebuild_inputs_list();
        event->accept();
        return;
    }
    QWidget::keyPressEvent(event);
}

QString StitchWidget::member_preview_banner_text() const {
    return member_banner_label_ ? member_banner_label_->text() : QString();
}

void StitchWidget::update_member_preview_banner() {
    if (!member_banner_label_) return;
    const QString text = handoff::format_member_banner(state_, last_handoff_append_);
    member_banner_label_->setText(text);
    member_banner_label_->setVisible(!text.isEmpty());
}

void StitchWidget::apply_direct_items(std::vector<StitchInputItem> incoming,
                                      bool append_mode,
                                      const std::string& stem_source) {
    last_handoff_append_ = append_mode;
    if (append_mode) {
        state_.inputs = merge_stitch_inputs(state_.inputs, incoming);
    } else {
        state_.inputs = merge_stitch_inputs({}, incoming);
        state_.stem_touched = false;
    }
    if (!state_.stem_touched && !state_.inputs.empty()) {
        std::vector<std::string> paths;
        paths.reserve(state_.inputs.size());
        for (const auto& item : state_.inputs) paths.push_back(item.path);
        state_.stem = derive_stem_from_inputs(paths, stem_source);
        syncing_ = true;
        stem_edit_->setText(QString::fromStdString(state_.stem));
        syncing_ = false;
    }
    rebuild_inputs_list();
    refresh_ui();
}

bool StitchWidget::apply_manifest_bytes(const QByteArray& bytes,
                                        bool append_mode,
                                        const std::string& base_dir,
                                        std::optional<StitchMode> explicit_stitch_mode) {
    std::vector<StitchInputItem> incoming;
    std::string manifest_id;
    std::string err;
    if (!handoff::parse_manifest_items(bytes, base_dir, incoming, manifest_id, err)) {
        emit status_message(QStringLiteral("Invalid selection manifest: %1").arg(QString::fromStdString(err)));
        return false;
    }
    state_.mode = explicit_stitch_mode.value_or(StitchMode::Panorama);
    if (int idx = mode_combo_->findData(QString::fromStdString(to_string(state_.mode))); idx >= 0) {
        syncing_ = true;
        mode_combo_->setCurrentIndex(idx);
        syncing_ = false;
    }
    apply_direct_items(std::move(incoming), append_mode, manifest_id);
    return true;
}

void StitchWidget::apply_navigation_request(const rp::dashboard::NavigationRequest& req) {
    std::optional<StitchMode> stitch_mode;
    bool append_mode = handoff::parse_nav_append_mode(req, stitch_mode);
    auto set_mode_ui = [&](StitchMode m) {
        state_.mode = m;
        if (int idx = mode_combo_->findData(QString::fromStdString(to_string(m))); idx >= 0) {
            syncing_ = true;
            mode_combo_->setCurrentIndex(idx);
            syncing_ = false;
        }
    };
    if (auto it = req.params.find("manifest_json"); it != req.params.end() && !it->second.empty()) {
        apply_manifest_bytes(QByteArray::fromStdString(it->second), append_mode, "", stitch_mode);
        return;
    }
    if (auto it = req.params.find("manifest_path"); it != req.params.end() && !it->second.empty()) {
        const QString mp = QString::fromStdString(it->second);
        QFile f(mp);
        if (!f.open(QIODevice::ReadOnly)) {
            emit status_message(QStringLiteral("Cannot open selection manifest: %1").arg(mp));
            return;
        }
        apply_manifest_bytes(f.readAll(), append_mode, QFileInfo(mp).absolutePath().toStdString(), stitch_mode);
        return;
    }
    auto in_it = req.params.find("inputs");
    if (in_it == req.params.end() || in_it->second.empty()) {
        if (stitch_mode.has_value()) { set_mode_ui(*stitch_mode); refresh_ui(); }
        return;
    }
    const ParsedStitchInputs parsed = parse_stitch_inputs_param(in_it->second);
    if (parsed.append) append_mode = true;
    const std::optional<StitchMode> target_mode = stitch_mode.has_value() ? stitch_mode : parsed.mode;
    if (!parsed.manifest_json.empty()) {
        apply_manifest_bytes(QByteArray::fromStdString(parsed.manifest_json), append_mode, "", target_mode);
        return;
    }
    if (!parsed.manifest_path.empty()) {
        const QString mp = QString::fromStdString(parsed.manifest_path);
        QFile f(mp);
        if (f.open(QIODevice::ReadOnly)) {
            apply_manifest_bytes(f.readAll(), append_mode, QFileInfo(mp).absolutePath().toStdString(), target_mode);
        }
        return;
    }
    if (target_mode.has_value()) set_mode_ui(*target_mode);
    if (!parsed.extract_run_id.empty()) {
        QStringList ids;
        for (const auto& fid : parsed.frame_ids) ids << QString::fromStdString(fid);
        emit fetch_extract_run_frames_requested(QString::fromStdString(parsed.extract_run_id), ids);
        fetch_extract_run_frames_http(parsed.extract_run_id, parsed.frame_ids, append_mode);
        return;
    }
    if (!parsed.direct_paths.empty()) {
        std::vector<StitchInputItem> incoming;
        for (const auto& p : parsed.direct_paths) incoming.push_back({p, std::nullopt, "", std::nullopt, "", "", true, true, "", false});
        apply_direct_items(std::move(incoming), append_mode);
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
    const bool can_triage = state_.mode == StitchMode::Panorama &&
                            static_cast<int>(state_.inputs.size()) >= 2 && err.empty();
    if (triage_btn_) triage_btn_->setEnabled(can_triage);
    const bool has_graph = active_job_.has_value() && active_job_->triage.has_value() &&
                           !active_job_->triage->graph_path.empty();
    if (drop_btn_) drop_btn_->setEnabled(has_graph);
    if (split_btn_) split_btn_->setEnabled(has_graph);
    if (pin_btn_) pin_btn_->setEnabled(has_graph);

    const bool has_res = active_job_.has_value() && active_job_->result.has_value() &&
                         !active_job_->result->output_path.empty();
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
        if (active_job_->progress >= 0.50 && active_job_->progress <= 0.80 && triage_label_) {
            triage_label_->setText(QString::fromStdString(active_job_->status_text));
        }
    }
}

void StitchWidget::rebuild_triage_strip() {
    if (!triage_list_ || !triage_label_) return;
    triage_list_->clear();
    if (!active_job_.has_value() || !active_job_->triage.has_value()) {
        if (active_job_.has_value() && active_job_->progress >= 0.50 && active_job_->progress <= 0.80 &&
            !active_job_->status_text.empty()) {
            triage_label_->setText(QString::fromStdString(active_job_->status_text));
        } else {
            triage_label_->setText("Preview components before writing a panorama.");
        }
        return;
    }
    const auto& strip = *active_job_->triage;
    triage_label_->setText(QString("Components: %1    High-residual pairs: %2")
                               .arg(strip.components.size())
                               .arg(strip.high_residual.size()));
    for (size_t i = 0; i < strip.components.size(); ++i) {
        QStringList frames;
        for (int idx : strip.components[i]) frames << QString::number(idx);
        auto* item = new QListWidgetItem(
            QString("Component %1: frames %2").arg(i + 1).arg(frames.join(", ")));
        item->setData(Qt::UserRole, strip.components[i].empty() ? -1 : strip.components[i].front());
        triage_list_->addItem(item);
        for (int idx : strip.components[i]) {
            auto* frame_item = new QListWidgetItem(QString("  Frame %1").arg(idx));
            frame_item->setData(Qt::UserRole, idx);
            triage_list_->addItem(frame_item);
        }
    }
    for (const auto& flag : strip.high_residual) {
        auto* item = new QListWidgetItem(
            QString("High residual %1→%2%3")
                .arg(flag.src_index)
                .arg(flag.dst_index)
                .arg(flag.valid ? QString(" (%1 px)").arg(flag.residual_px, 0, 'f', 2)
                                : QString(" (unlinked)")));
        item->setData(Qt::UserRole, flag.src_index);
        triage_list_->addItem(item);
    }
}

int StitchWidget::selected_triage_frame() const {
    if (!triage_list_ || !triage_list_->currentItem()) return -1;
    return triage_list_->currentItem()->data(Qt::UserRole).toInt();
}

void StitchWidget::submit_triage_body(const JsonValue& body) {
    const std::string body_str = rp::dashboard::json_util::json_stringify(body);
    emit submit_stitch_job_requested(QString::fromStdString(body_str));
    submit_stitch_job_http(body_str);
}

void StitchWidget::on_preview_triage() {
    if (static_cast<int>(state_.inputs.size()) < 2) return;
    submit_triage_body(build_stitch_job_body(state_, true));
}

void StitchWidget::on_drop_frame() {
    if (!active_job_ || !active_job_->triage) return;
    const int frame = selected_triage_frame();
    if (frame < 0) return;
    submit_triage_body(build_triage_action_body(state_, active_job_->triage->graph_path,
                                                "drop_frame", frame));
}

void StitchWidget::on_split_cut() {
    if (!active_job_ || !active_job_->triage) return;
    const int frame = selected_triage_frame();
    if (frame < 0) return;
    submit_triage_body(build_triage_action_body(state_, active_job_->triage->graph_path,
                                                "split_cut", frame));
}

void StitchWidget::on_pin_region() {
    pin_first_frame_ = -2;  // armed: next two strip clicks are the bridge
    if (triage_label_) triage_label_->setText("Pin Region: click the first frame, then the second.");
}

void StitchWidget::on_triage_row_clicked() {
    const int frame = selected_triage_frame();
    if (frame < 0) return;
    if (pin_first_frame_ == -2) {
        pin_first_frame_ = frame;
        if (triage_label_) {
            triage_label_->setText(QString("Pin Region: first frame %1; click the second frame.").arg(frame));
        }
        return;
    }
    if (pin_first_frame_ >= 0 && active_job_ && active_job_->triage) {
        const int first = pin_first_frame_;
        pin_first_frame_ = -1;
        submit_triage_body(build_triage_action_body(state_, active_job_->triage->graph_path,
                                                    "pin_region", -1, first, frame));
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
    widget_->apply_navigation_request(req);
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

std::vector<rp::dashboard::ShortcutHint> StitchScreen::shortcuts() const {
    return rp::dashboard::contact_sheet_shortcuts("Stitch");
}

}  // namespace rp::dashboard::stitch
