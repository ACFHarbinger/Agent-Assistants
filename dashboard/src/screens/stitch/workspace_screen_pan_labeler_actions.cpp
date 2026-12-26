#include "pan_labeler_detail.hpp"

#include "ui/frame/contact_sheet_keys.hpp"
#include "ui/frame/layout_store.hpp"
#include "ui/theme/theme_colors.hpp"

#include <QApplication>
#include <QCheckBox>
#include <QComboBox>
#include <QDir>
#include <QEventLoop>
#include <QFileDialog>
#include <QFileInfo>
#include <QKeyEvent>
#include <QLabel>
#include <QLineEdit>
#include <QMetaObject>
#include <QProgressBar>
#include <QPushButton>
#include <QResizeEvent>
#include <QSignalBlocker>
#include <QSlider>
#include <QSpinBox>
#include <QTableWidget>
#include <QThreadPool>
#include <QTimer>

#include <algorithm>
#include <cstdlib>

namespace rp::dashboard::stitch {
namespace {

constexpr size_t kMaxUndoDepth = 20;
constexpr int kRowKindRole = Qt::UserRole + 101;
constexpr int kRowStartRole = Qt::UserRole + 102;
constexpr int kRowEndRole = Qt::UserRole + 103;
constexpr int kRowSugIdxRole = Qt::UserRole + 104;

QString default_suggestions_dir(const QString& current_text, const QString& folder_text) {
    if (!current_text.trimmed().isEmpty()) {
        const QFileInfo fi(current_text.trimmed());
        if (fi.exists()) return fi.isDir() ? fi.absoluteFilePath() : fi.absolutePath();
        if (fi.dir().exists()) return fi.dir().absolutePath();
    }
    const char* home = std::getenv("HOME");
    if (home && home[0]) {
        const QString w4 = QString::fromUtf8(home) + "/RoguePlay-Data/agent-scratch/codex-w4/cuts";
        if (QDir(w4).exists()) return w4;
        const QString scratch = QString::fromUtf8(home) + "/RoguePlay-Data/agent-scratch";
        if (QDir(scratch).exists()) return scratch;
    }
    if (!folder_text.trimmed().isEmpty()) {
        const QFileInfo fi(folder_text.trimmed());
        if (fi.exists()) return fi.isDir() ? fi.absoluteFilePath() : fi.absolutePath();
    }
    return QDir::homePath();
}

}  // namespace

bool PanLabelerWidget::load_folder_path(const QString& folder, int start_idx, int end_idx) {
    folder_edit_->setText(folder);
    start_spin_->setValue(start_idx);
    end_spin_->setValue(end_idx);
    load_folder();
    wait_until_idle();
    return !session_.frames.empty();
}

bool PanLabelerWidget::save_to_dir(const QString& dir) {
    export_dir_edit_->setText(dir);
    save_labels();
    wait_until_idle();
    return feedback_text().contains("Saved") || status_->text().contains("Saved");
}

bool PanLabelerWidget::load_suggestions_path(const QString& path) {
    const QString trimmed = path.trimmed();
    if (trimmed.isEmpty()) {
        set_feedback("Choose a candidate suggestions CSV or JSON file first.", "warn");
        return false;
    }
    suggestions_edit_->setText(trimmed);
    rp::dashboard::common::LayoutStore::save_filter_string(
        "stitch-workspace", "pan_labeler_suggestions_path", trimmed);
    std::string error;
    PanSuggestionLoadReport rep;
    if (!pan_labeler_load_suggestions(session_, trimmed.toStdString(), &error, &rep)) {
        last_sug_report_ = rep;
        set_feedback(QString::fromStdString(error.empty() ? "Suggestion load failed." : error),
                     "error");
        refresh_kpis();
        refresh_triage_bar();
        return false;
    }
    last_sug_report_ = rep;
    refresh_all();
    const char* tone = rep.loaded > 0 ? "ok" : "warn";
    set_feedback(QString::fromStdString(rep.summary), tone);
    if (rep.loaded > 0 && !session_.suggestions.empty()) {
        jump_to(session_.suggestions.front().start_idx);
    }
    return true;
}

QString PanLabelerWidget::feedback_text() const {
    return feedback_banner_ ? feedback_banner_->text() : QString();
}

void PanLabelerWidget::browse_folder() {
    const QString start = folder_edit_->text().trimmed().isEmpty()
                              ? QDir::homePath()
                              : folder_edit_->text().trimmed();
    const QString dir = QFileDialog::getExistingDirectory(this, "Frames folder", start);
    if (!dir.isEmpty()) {
        folder_edit_->setText(dir);
        load_folder();
    }
}

void PanLabelerWidget::browse_export_dir() {
    const QString start = export_dir_edit_->text().trimmed().isEmpty()
                              ? QString::fromStdString(pan_labeler_default_dir())
                              : export_dir_edit_->text().trimmed();
    const QString dir = QFileDialog::getExistingDirectory(this, "Export labels folder", start);
    if (!dir.isEmpty()) export_dir_edit_->setText(dir);
}

void PanLabelerWidget::browse_suggestions() {
    const QString start =
        default_suggestions_dir(suggestions_edit_->text(), folder_edit_->text());
    const QString path = QFileDialog::getOpenFileName(
        this, "Candidate suggestions", start, "Candidate Files (*.csv *.json);;All Files (*)");
    if (!path.isEmpty()) load_suggestions_path(path);
}

void PanLabelerWidget::load_suggestions() {
    const QString typed = suggestions_edit_->text().trimmed();
    if (typed.isEmpty() || !QFileInfo::exists(typed)) {
        browse_suggestions();
        return;
    }
    load_suggestions_path(typed);
}

void PanLabelerWidget::load_folder() {
    if (busy_) return;
    stop_playback();
    const std::string folder = folder_edit_->text().trimmed().toStdString();
    if (folder.empty()) {
        set_feedback("Enter or browse to an extracted frames folder first.", "warn");
        return;
    }
    cancel_.store(false);
    const int gen = ++work_generation_;
    std::optional<int> start = start_spin_->value();
    std::optional<int> end;
    if (end_spin_->value() >= 0) end = end_spin_->value();
    set_busy(true, "Scanning frames directory…");
    pool_->start([this, folder, start, end, gen] {
        if (cancel_.load() || gen != work_generation_) return;
        PanLabelSession loaded;
        std::string error;
        const bool ok = pan_labeler_load_folder(loaded, folder, start, end, &error);
        QMetaObject::invokeMethod(
            this,
            [this, gen, ok, loaded = std::move(loaded), error]() mutable {
                if (gen != work_generation_ || cancel_.load()) {
                    set_busy(false, "Load cancelled.");
                    return;
                }
                set_busy(false, {});
                if (!ok) {
                    set_feedback(QString::fromStdString(error), "error");
                    return;
                }
                session_ = std::move(loaded);
                undo_stack_.clear();
                dirty_ = false;
                if (preview_bank_) pan_bank_of(preview_bank_)->reset();
                refresh_all();

                const QString existing_path =
                    export_dir_edit_->text().trimmed() + "/" +
                    QString::fromStdString(session_.folder_hash) + ".json";
                const bool has_existing = QFileInfo::exists(existing_path);
                if (load_existing_btn_) {
                    load_existing_btn_->setVisible(has_existing);
                    if (has_existing) {
                        load_existing_btn_->setText(
                            QString("Load existing %1.json")
                                .arg(QString::fromStdString(session_.folder_hash)));
                    }
                }

                QString msg = QString("Loaded %1 frames (slice %2–%3) · folder hash %4")
                                  .arg(session_.frames.size())
                                  .arg(session_.slice_start)
                                  .arg(session_.slice_end)
                                  .arg(QString::fromStdString(session_.folder_hash));
                if (has_existing) msg += " · existing labels found on disk";

                const QString sug_path = suggestions_edit_->text().trimmed();
                if (!sug_path.isEmpty() && QFileInfo::exists(sug_path)) {
                    std::string sug_err;
                    PanSuggestionLoadReport rep;
                    if (pan_labeler_load_suggestions(session_, sug_path.toStdString(), &sug_err,
                                                     &rep)) {
                        last_sug_report_ = rep;
                        refresh_all();
                        msg += " · " + QString::fromStdString(rep.summary);
                    }
                }
                set_feedback(msg, "ok");
            },
            Qt::QueuedConnection);
    });
}

void PanLabelerWidget::cancel_work() {
    if (!busy_) return;
    cancel_.store(true);
    ++work_generation_;
    set_busy(false, "Cancelled.");
}

void PanLabelerWidget::save_labels() {
    if (busy_) return;
    if (session_.frames.empty()) {
        set_feedback("No frames loaded — load a frames folder before saving.", "warn");
        return;
    }
    cancel_.store(false);
    const int gen = ++work_generation_;
    const std::string dir = export_dir_edit_->text().trimmed().toStdString();
    const std::string path = dir + "/" + session_.folder_hash + ".json";
    set_busy(true, "Hashing marked frames for anonymized export…");
    PanLabelSession snapshot = session_;
    pool_->start([this, snapshot = std::move(snapshot), path, gen]() mutable {
        std::string error;
        auto progress = [](int done, int total, void* user) -> bool {
            auto* self = static_cast<PanLabelerWidget*>(user);
            if (self->cancel_.load()) return false;
            QMetaObject::invokeMethod(
                self,
                [self, done, total] {
                    if (!self->progress_) return;
                    self->progress_->setRange(0, std::max(1, total));
                    self->progress_->setValue(done);
                    self->set_feedback(
                        QString("Hashing marked frames… %1 / %2").arg(done).arg(total), "info");
                },
                Qt::QueuedConnection);
            return true;
        };
        const bool hashed = pan_labeler_hash_export_frames(snapshot, &error, progress, this);
        bool wrote = false;
        if (hashed) wrote = pan_labeler_save_json(snapshot, path, &error);
        QMetaObject::invokeMethod(
            this,
            [this, gen, hashed, wrote, snapshot = std::move(snapshot), error, path]() mutable {
                if (gen != work_generation_ || cancel_.load()) {
                    set_busy(false, "Save cancelled.");
                    return;
                }
                if (hashed) {
                    for (size_t i = 0; i < snapshot.frames.size() && i < session_.frames.size(); ++i) {
                        if (!snapshot.frames[i].sha256.empty())
                            session_.frames[i].sha256 = snapshot.frames[i].sha256;
                    }
                }
                set_busy(false, {});
                if (!wrote) {
                    set_feedback(QString::fromStdString(error.empty() ? "Save failed." : error),
                                 "error");
                    return;
                }
                mark_dirty(false);
                set_feedback(QString("Saved anonymized labels (%1 cuts, %2 pans) → %3.json")
                                 .arg(session_.cuts.size())
                                 .arg(session_.pans.size())
                                 .arg(QString::fromStdString(session_.folder_hash)),
                             "ok");
            },
            Qt::QueuedConnection);
    });
}

void PanLabelerWidget::load_existing_for_folder() {
    if (session_.folder_hash.empty()) return;
    const QString path = export_dir_edit_->text().trimmed() + "/" +
                         QString::fromStdString(session_.folder_hash) + ".json";
    std::string error;
    if (!pan_labeler_load_json(session_, path.toStdString(), &error)) {
        set_feedback(QString::fromStdString(error.empty() ? "Label load failed." : error), "error");
        return;
    }
    mark_dirty(false);
    refresh_all();
    if (load_existing_btn_) load_existing_btn_->hide();
    set_feedback(QString("Loaded %1 cuts and %2 pans from %3.json.")
                     .arg(session_.cuts.size())
                     .arg(session_.pans.size())
                     .arg(QString::fromStdString(session_.folder_hash)),
                 "ok");
}

void PanLabelerWidget::load_labels() {
    const QString path = QFileDialog::getOpenFileName(this, "Load labels", export_dir_edit_->text(),
                                                      "JSON (*.json)");
    if (path.isEmpty()) return;
    std::string error;
    if (!pan_labeler_load_json(session_, path.toStdString(), &error)) {
        set_feedback(QString::fromStdString(error.empty() ? "Label load failed." : error), "error");
        return;
    }
    mark_dirty(false);
    refresh_all();
    set_feedback(QString("Loaded %1 cuts and %2 pans from %3.")
                     .arg(session_.cuts.size())
                     .arg(session_.pans.size())
                     .arg(QFileInfo(path).fileName()),
                 "ok");
}

void PanLabelerWidget::jump_to(int idx) {
    if (session_.frames.empty()) return;
    session_.current_idx = std::clamp(idx, 0, static_cast<int>(session_.frames.size()) - 1);
    refresh_preview();
    refresh_scrubber();
    refresh_cut_gutter();
    if (filmstrip_) {
        pan_film_of(filmstrip_)->ensure_visible(session_.current_idx);
        pan_film_of(filmstrip_)->refresh_marks();
    }
    if (overview_bar_) pan_overview_of(overview_bar_)->refresh();
    refresh_filmstrip_page_label();
}

void PanLabelerWidget::refresh_preview() {
    if (session_.frames.empty()) {
        preview_left_header_->setText("Frame #—");
        preview_->setPixmap(QPixmap());
        preview_->setText("Load a frames folder to label pans and cuts.");
        preview_right_card_->hide();
        cut_gutter_->hide();
        return;
    }
    const int i = session_.current_idx;
    const int n = static_cast<int>(session_.frames.size());
    const auto frame_header = [&](int idx) {
        if (idx < 0 || idx >= n) return QString("End of slice");
        const auto& fr = session_.frames[static_cast<size_t>(idx)];
        QString h = QString("#%1 · %2").arg(idx).arg(QString::fromStdString(fr.filename));
        for (const auto& p : session_.pans) {
            if (idx >= p.start_idx && idx <= p.end_idx) {
                h += QString("  [%1 %2–%3]")
                         .arg(p.axis == "vertical" ? "VERT" : "HORIZ")
                         .arg(p.start_idx)
                         .arg(p.end_idx);
                break;
            }
        }
        for (const auto& s : session_.suggestions) {
            if (idx >= s.start_idx && idx <= s.end_idx) {
                h += QString("  [SUG %1–%2]").arg(s.start_idx).arg(s.end_idx);
                break;
            }
        }
        return h;
    };

    const bool sbs = view_mode_ == ViewMode::SideBySide;
    preview_right_card_->setVisible(sbs);
    cut_gutter_->setVisible(sbs);
    if (view_mode_ == ViewMode::OnionSkin) {
        preview_left_header_->setText(
            QString("Onion-Skin 50/50 · #%1 + #%2").arg(i).arg(std::min(n - 1, i + 1)));
    } else if (view_mode_ == ViewMode::MotionDiff) {
        preview_left_header_->setText(
            QString("Motion Diff ×3 · |#%2 − #%1|").arg(i).arg(std::min(n - 1, i + 1)));
    } else {
        preview_left_header_->setText(frame_header(i));
    }
    preview_right_header_->setText(i + 1 < n ? frame_header(i + 1) : "End of slice");

    const QSize bound = preview_->size().expandedTo(QSize(240, 180));
    request_preview(i, bound);
    if (sbs || view_mode_ == ViewMode::OnionSkin || view_mode_ == ViewMode::MotionDiff) {
        if (i + 1 < n) {
            request_preview(i + 1, bound);
        } else if (sbs) {
            preview_next_->setPixmap(QPixmap());
            preview_next_->setText("End of slice");
        }
    }
    if (i - 1 >= 0) request_preview(i - 1, bound);
    if (i + 2 < n) request_preview(i + 2, bound);
}

void PanLabelerWidget::request_preview(int idx, const QSize& bound) {
    if (!preview_bank_ || idx < 0 || idx >= static_cast<int>(session_.frames.size())) return;
    auto* bank = pan_bank_of(preview_bank_);
    const auto& frame = session_.frames[static_cast<size_t>(idx)];
    const QString path = QString::fromStdString(frame.path);
    const QString key = PanLabelerPreviewBank::key_for(path, bound);
    if (const QImage* hit = bank->cached(key)) {
        apply_preview_image(idx, *hit, work_generation_);
        return;
    }
    if (idx == session_.current_idx) {
        preview_->setPixmap(QPixmap());
        preview_->setText(QString("Loading frame #%1…").arg(idx));
    } else if (side_by_side() && idx == session_.current_idx + 1) {
        preview_next_->setPixmap(QPixmap());
        preview_next_->setText(QString("Loading frame #%1…").arg(idx));
    }
    bank->request(idx, path, bound);
}

void PanLabelerWidget::compose_single_preview(const QImage& curr, const QImage* next) {
    QImage out = curr;
    if (view_mode_ == ViewMode::OnionSkin && next && !next->isNull()) {
        out = pan_labeler_blend_onion_skin(curr, *next);
    } else if (view_mode_ == ViewMode::MotionDiff && next && !next->isNull()) {
        out = pan_labeler_blend_motion_diff(curr, *next);
    }
    const QPixmap pix = QPixmap::fromImage(out);
    preview_->setPixmap(
        pix.scaled(preview_->size(), Qt::KeepAspectRatio, Qt::SmoothTransformation));
}

void PanLabelerWidget::apply_preview_image(int idx, const QImage& image, int) {
    if (image.isNull()) return;
    const int i = session_.current_idx;
    if (view_mode_ == ViewMode::SideBySide) {
        const QPixmap pix = QPixmap::fromImage(image);
        if (idx == i) {
            preview_->setPixmap(
                pix.scaled(preview_->size(), Qt::KeepAspectRatio, Qt::SmoothTransformation));
        } else if (idx == i + 1) {
            preview_next_->setPixmap(
                pix.scaled(preview_next_->size(), Qt::KeepAspectRatio, Qt::SmoothTransformation));
        }
        return;
    }
    if (view_mode_ == ViewMode::Single) {
        if (idx == i) compose_single_preview(image, nullptr);
        return;
    }
    if (idx == i || idx == i + 1) {
        auto* bank = pan_bank_of(preview_bank_);
        const QSize bound = preview_->size().expandedTo(QSize(240, 180));
        const QImage* cur_img =
            (idx == i) ? &image
                       : bank->cached(PanLabelerPreviewBank::key_for(
                             QString::fromStdString(session_.frames[static_cast<size_t>(i)].path),
                             bound));
        const QImage* nxt_img = nullptr;
        if (i + 1 < static_cast<int>(session_.frames.size())) {
            nxt_img =
                (idx == i + 1)
                    ? &image
                    : bank->cached(PanLabelerPreviewBank::key_for(
                          QString::fromStdString(session_.frames[static_cast<size_t>(i + 1)].path),
                          bound));
        }
        if (cur_img) compose_single_preview(*cur_img, nxt_img);
    }
}

void PanLabelerWidget::resizeEvent(QResizeEvent* event) {
    QWidget::resizeEvent(event);
    if (!session_.frames.empty()) refresh_preview();
}

void PanLabelerWidget::refresh_lists() {
    syncing_table_ = true;
    const int prev_row = marks_table_->currentRow();
    marks_table_->setRowCount(0);
    auto add_row = [&](const QString& kind, int a, int b, const QString& axis_text,
                       const char* tone, int sug_idx) {
        const int row = marks_table_->rowCount();
        marks_table_->insertRow(row);
        auto* k_item = new QTableWidgetItem(kind);
        k_item->setFlags(k_item->flags() & ~Qt::ItemIsEditable);
        k_item->setData(kRowKindRole, kind);
        k_item->setData(kRowStartRole, a);
        k_item->setData(kRowEndRole, b);
        k_item->setData(kRowSugIdxRole, sug_idx);
        marks_table_->setItem(row, 0, k_item);
        marks_table_->setItem(row, 1, new QTableWidgetItem(QString::number(a)));
        marks_table_->setItem(row, 2, new QTableWidgetItem(QString::number(b)));
        auto* ax_item = new QTableWidgetItem(axis_text);
        if (kind == "cut" || kind == "suggest") ax_item->setFlags(ax_item->flags() & ~Qt::ItemIsEditable);
        marks_table_->setItem(row, 3, ax_item);
        for (int c = 0; c < 4; ++c) {
            ui::set_item_tone(marks_table_, marks_table_->item(row, c), tone);
            ui::set_item_tint(marks_table_, marks_table_->item(row, c), tone);
        }
    };

    if (filter_mode_ == 0 || filter_mode_ == 1) {
        for (int idx = 0; idx < static_cast<int>(session_.suggestions.size()); ++idx) {
            const auto& sug = session_.suggestions[static_cast<size_t>(idx)];
            QString note = QString::fromStdString(sug.axis.empty() ? "axis?" : sug.axis);
            if (!sug.label.empty()) note += " · " + QString::fromStdString(sug.label);
            add_row("suggest", sug.start_idx, sug.end_idx, note, "warn", idx);
        }
    }
    if (filter_mode_ == 0 || filter_mode_ == 2) {
        for (const auto& pan : session_.pans) {
            add_row("pan", pan.start_idx, pan.end_idx, QString::fromStdString(pan.axis),
                    pan.axis == "vertical" ? "info" : "ok", -1);
        }
    }
    if (filter_mode_ == 0 || filter_mode_ == 3) {
        for (const auto& cut : session_.cuts) {
            add_row("cut", cut.after_idx, cut.after_idx + 1, "cut barrier", "error", -1);
        }
    }
    if (prev_row >= 0 && prev_row < marks_table_->rowCount()) {
        marks_table_->setCurrentCell(prev_row, 0);
    } else if (marks_table_->rowCount() > 0) {
        marks_table_->setCurrentCell(0, 0);
    }
    syncing_table_ = false;
    refresh_triage_bar();
}

void PanLabelerWidget::refresh_scrubber() {
    if (!scrubber_) return;
    syncing_scrubber_ = true;
    const int n = static_cast<int>(session_.frames.size());
    const int hi = std::max(0, n - 1);
    scrubber_->setRange(0, hi);
    scrubber_->setValue(n > 0 ? session_.current_idx : 0);
    if (jump_spin_) {
        jump_spin_->setRange(0, hi);
        jump_spin_->setValue(n > 0 ? session_.current_idx : 0);
    }
    frame_label_->setText(
        QString("frame %1 / %2").arg(n > 0 ? session_.current_idx : 0).arg(n));
    if (session_.pan_start && session_.pan_end) {
        const int lo = std::min(*session_.pan_start, *session_.pan_end);
        const int end = std::max(*session_.pan_start, *session_.pan_end);
        const bool crosses = pan_labeler_span_crosses_cut(session_, lo, end);
        span_label_->setText(QString("span %1–%2 (%3f)").arg(lo).arg(end).arg(end - lo + 1));
        if (draft_card_label_) {
            if (crosses) {
                draft_card_label_->setText(
                    QString("⚠ Active draft %1–%2 (%3 frames) crosses a marked cut — remove the cut or trim.")
                        .arg(lo)
                        .arg(end)
                        .arg(end - lo + 1));
                ui::set_label_tone(draft_card_label_, "error");
            } else {
                QString txt = QString("Active draft: #%1 – #%2 (%3 frames). Press V (vertical) or H (horizontal).")
                                  .arg(lo)
                                  .arg(end)
                                  .arg(end - lo + 1);
                if (session_.trimming_suggestion_idx) txt += " (trimming suggestion)";
                draft_card_label_->setText(txt);
                ui::set_label_tone(draft_card_label_, "ok");
            }
        }
    } else if (session_.pan_start || session_.pan_end) {
        const int bound = session_.pan_start ? *session_.pan_start : *session_.pan_end;
        span_label_->setText(session_.pan_start ? QString("span %1–…").arg(bound)
                                                : QString("span …–%1").arg(bound));
        if (draft_card_label_) {
            draft_card_label_->setText(
                session_.pan_start
                    ? QString("Active draft: Start #%1 set — move to end frame and press ].").arg(bound)
                    : QString("Active draft: End #%1 set — move to start frame and press [.").arg(bound));
            ui::set_label_tone(draft_card_label_, "warn");
        }
    } else {
        span_label_->setText("span —");
        if (draft_card_label_) {
            draft_card_label_->setText("Active pan draft: set [ Start and ] End, then V or H.");
            ui::set_label_tone(draft_card_label_, "secondary");
        }
    }
    const bool has_draft = session_.pan_start.has_value() || session_.pan_end.has_value();
    if (clear_span_btn_) clear_span_btn_->setEnabled(has_draft);
    const bool can_commit = session_.pan_start.has_value() && session_.pan_end.has_value() &&
                            !session_.frames.empty();
    if (commit_v_btn_) commit_v_btn_->setEnabled(can_commit);
    if (commit_h_btn_) commit_h_btn_->setEnabled(can_commit);
    syncing_scrubber_ = false;
}

void PanLabelerWidget::refresh_kpis() {
    if (kpi_hash_) {
        kpi_hash_->setText(session_.folder_hash.empty()
                               ? "Hash: —"
                               : QString("Hash: %1").arg(QString::fromStdString(session_.folder_hash)));
        ui::set_chip_tone(kpi_hash_, session_.folder_hash.empty() ? "muted" : "info");
    }
    if (kpi_counts_) {
        int v_count = 0;
        int h_count = 0;
        for (const auto& p : session_.pans) {
            if (p.axis == "vertical") ++v_count;
            else if (p.axis == "horizontal") ++h_count;
        }
        kpi_counts_->setText(
            QString("%1 frames · %2 cuts · %3 pans (%4V / %5H) · %6 suggestions")
                .arg(session_.frames.size())
                .arg(session_.cuts.size())
                .arg(session_.pans.size())
                .arg(v_count)
                .arg(h_count)
                .arg(session_.suggestions.size()));
    }
    if (kpi_dirty_) {
        if (session_.frames.empty()) {
            kpi_dirty_->setText("No folder");
            ui::set_chip_tone(kpi_dirty_, "muted");
        } else if (dirty_) {
            kpi_dirty_->setText("Unsaved •");
            ui::set_chip_tone(kpi_dirty_, "warn");
        } else {
            kpi_dirty_->setText("Saved");
            ui::set_chip_tone(kpi_dirty_, "ok");
        }
    }
    if (save_btn_) save_btn_->setText(dirty_ ? "Save JSON *" : "Save JSON");
    if (undo_btn_) undo_btn_->setEnabled(!undo_stack_.empty());
}

void PanLabelerWidget::refresh_triage_bar() {
    const bool has_sug = !session_.suggestions.empty();
    const int idx = active_suggestion_index();
    if (triage_summary_) {
        if (!has_sug) {
            triage_summary_->setText("Candidate triage: no pending suggestions.");
            ui::set_label_tone(triage_summary_, "muted");
        } else if (idx >= 0) {
            const auto& s = session_.suggestions[static_cast<size_t>(idx)];
            QString msg = QString("Candidate %1/%2 · #%3–#%4 (%5f) · axis: %6")
                              .arg(idx + 1)
                              .arg(session_.suggestions.size())
                              .arg(s.start_idx)
                              .arg(s.end_idx)
                              .arg(s.end_idx - s.start_idx + 1)
                              .arg(s.axis.empty() ? "unspecified" : QString::fromStdString(s.axis));
            if (!s.label.empty()) msg += " · " + QString::fromStdString(s.label);
            triage_summary_->setText(msg);
            ui::set_label_tone(triage_summary_, "warn");
        }
    }
    for (auto* b : {prev_sug_btn_, next_sug_btn_, preview_end_btn_, accept_btn_, accept_v_btn_,
                    accept_h_btn_, trim_btn_, reject_btn_}) {
        if (b) b->setEnabled(has_sug && idx >= 0);
    }
    if (del_btn_) del_btn_->setEnabled(selected_row() >= 0);
}

void PanLabelerWidget::refresh_cut_gutter() {
    const int i = session_.current_idx;
    const bool has_next = !session_.frames.empty() && i + 1 < static_cast<int>(session_.frames.size());
    const bool is_cut = has_next && std::any_of(session_.cuts.begin(), session_.cuts.end(),
                                                [&](const PanCutMark& c) { return c.after_idx == i; });
    if (cut_gutter_) {
        cut_gutter_->setEnabled(has_next);
        cut_gutter_->setText(is_cut ? "✂\nCUT" : "✂\nC");
        cut_gutter_->setProperty("role", is_cut ? "danger" : "ghost");
        ui::set_style_property(cut_gutter_, "role", is_cut ? QString("danger") : QString("ghost"));
    }
    if (cut_btn_) {
        cut_btn_->setEnabled(has_next);
        cut_btn_->setText(is_cut ? QString("✂ Remove Cut #%1 (C)").arg(i)
                                 : QString("✂ Cut after #%1 (C)").arg(i));
        ui::set_style_property(cut_btn_, "role", is_cut ? QString("danger") : QString("secondary"));
    }
}

void PanLabelerWidget::refresh_all() {
    if (filmstrip_) pan_film_of(filmstrip_)->reload();
    if (overview_bar_) pan_overview_of(overview_bar_)->refresh();
    refresh_preview();
    refresh_lists();
    refresh_scrubber();
    refresh_kpis();
    refresh_cut_gutter();
    refresh_filmstrip_page_label();
}

void PanLabelerWidget::set_status(const QString& msg) {
    if (!msg.isEmpty() && status_) status_->setText(msg);
}

void PanLabelerWidget::set_feedback(const QString& msg, const char* tone) {
    if (msg.isEmpty() || !feedback_banner_) return;
    feedback_banner_->setText(msg);
    ui::set_boxed_tone(feedback_banner_, tone ? tone : "info");
}

void PanLabelerWidget::set_busy(bool busy, const QString& status) {
    busy_ = busy;
    if (progress_) {
        progress_->setVisible(busy);
        if (busy) progress_->setRange(0, 0);
    }
    if (cancel_btn_) {
        cancel_btn_->setVisible(busy);
        cancel_btn_->setEnabled(busy);
    }
    if (!status.isEmpty()) set_feedback(status, "info");
}

void PanLabelerWidget::wait_until_idle() {
    while (busy_) QApplication::processEvents(QEventLoop::AllEvents, 50);
    QApplication::processEvents();
}

void PanLabelerWidget::push_undo() {
    undo_stack_.push_back(PanLabelUndoEntry{session_.cuts, session_.pans, session_.suggestions,
                                            session_.pan_start, session_.pan_end,
                                            session_.trimming_suggestion_idx});
    if (undo_stack_.size() > kMaxUndoDepth) undo_stack_.erase(undo_stack_.begin());
    refresh_kpis();
}

void PanLabelerWidget::undo() {
    if (undo_stack_.empty()) {
        set_feedback("Nothing to undo.", "info");
        return;
    }
    const auto prev = std::move(undo_stack_.back());
    undo_stack_.pop_back();
    session_.cuts = prev.cuts;
    session_.pans = prev.pans;
    session_.suggestions = prev.suggestions;
    session_.pan_start = prev.pan_start;
    session_.pan_end = prev.pan_end;
    session_.trimming_suggestion_idx = prev.trimming_suggestion_idx;
    mark_dirty(true);
    refresh_all();
    set_feedback("Undid last label edit.", "info");
}

void PanLabelerWidget::mark_dirty(bool dirty) {
    dirty_ = dirty;
    refresh_kpis();
}

void PanLabelerWidget::set_side_by_side(bool on) {
    set_view_mode(on ? ViewMode::SideBySide : ViewMode::Single);
}

void PanLabelerWidget::set_view_mode(ViewMode mode) {
    view_mode_ = mode;
    if (side_by_side_chk_) {
        const QSignalBlocker block(side_by_side_chk_);
        side_by_side_chk_->setChecked(mode == ViewMode::SideBySide);
    }
    if (view_mode_combo_) {
        const QSignalBlocker block(view_mode_combo_);
        const int idx = view_mode_combo_->findData(static_cast<int>(mode));
        if (idx >= 0) view_mode_combo_->setCurrentIndex(idx);
    }
    refresh_preview();
    if (filmstrip_) pan_film_of(filmstrip_)->refresh_marks();
}

void PanLabelerWidget::set_filmstrip_paged(bool paged) {
    filmstrip_paged_ = paged;
    apply_filmstrip_settings();
    persist_filmstrip_settings();
}

void PanLabelerWidget::set_filmstrip_page_size(int page_size) {
    filmstrip_page_size_ = std::clamp(page_size, 1, 10000);
    apply_filmstrip_settings();
    persist_filmstrip_settings();
}

void PanLabelerWidget::apply_filmstrip_settings() {
    if (film_mode_combo_) {
        const int want = filmstrip_paged_ ? 1 : 0;
        if (film_mode_combo_->currentIndex() != want) film_mode_combo_->setCurrentIndex(want);
    }
    if (film_page_spin_ && film_page_spin_->value() != filmstrip_page_size_)
        film_page_spin_->setValue(filmstrip_page_size_);
    if (film_page_spin_) film_page_spin_->setEnabled(filmstrip_paged_);
    if (film_prev_page_) film_prev_page_->setEnabled(filmstrip_paged_);
    if (film_next_page_) film_next_page_->setEnabled(filmstrip_paged_);
    if (filmstrip_) pan_film_of(filmstrip_)->set_paged(filmstrip_paged_, filmstrip_page_size_);
    refresh_filmstrip_page_label();
}

void PanLabelerWidget::persist_filmstrip_settings() {
    rp::dashboard::common::LayoutStore::save_filter_string(
        "stitch-workspace", "pan_labeler_film_mode",
        filmstrip_paged_ ? QStringLiteral("paged") : QStringLiteral("continuous"));
    rp::dashboard::common::LayoutStore::save_filter_int("stitch-workspace", "pan_labeler_page_size",
                                                        filmstrip_page_size_);
}

void PanLabelerWidget::refresh_filmstrip_page_label() {
    if (!film_page_label_) return;
    if (!filmstrip_paged_ || !filmstrip_) {
        film_page_label_->setText("continuous strip");
        return;
    }
    auto* film = pan_film_of(filmstrip_);
    const int start = film->page_start();
    const int end = std::max(start, film->page_end() - 1);
    film_page_label_->setText(QString("frames %1–%2").arg(start).arg(end));
}

void PanLabelerWidget::step_filmstrip_page(int direction) {
    if (filmstrip_) pan_film_of(filmstrip_)->step_page(direction);
    refresh_filmstrip_page_label();
}

std::vector<int> PanLabelerWidget::filmstrip_painted_indices() const {
    return filmstrip_ ? pan_film_of(filmstrip_)->painted_indices() : std::vector<int>{};
}

int PanLabelerWidget::filmstrip_decode_requests() const {
    return filmstrip_ ? pan_film_of(filmstrip_)->decode_requests() : 0;
}

int PanLabelerWidget::selected_row() const { return marks_table_ ? marks_table_->currentRow() : -1; }

void PanLabelerWidget::jump_from_row(int row) {
    if (row < 0 || row >= marks_table_->rowCount()) return;
    jump_to(marks_table_->item(row, 1)->text().toInt());
}

void PanLabelerWidget::apply_inline_edit(int row) {
    if (syncing_table_ || row < 0 || row >= marks_table_->rowCount()) return;
    auto* k_item = marks_table_->item(row, 0);
    if (!k_item) return;
    const QString kind = k_item->data(kRowKindRole).toString();
    const int old_a = k_item->data(kRowStartRole).toInt();
    const int old_b = k_item->data(kRowEndRole).toInt();
    const int a = marks_table_->item(row, 1)->text().toInt();
    const int b = marks_table_->item(row, 2)->text().toInt();
    const QString axis = marks_table_->item(row, 3)->text().trimmed();
    push_undo();
    if (kind == "cut") {
        pan_labeler_remove_cut(session_, old_a);
        pan_labeler_toggle_cut(session_, a);
        mark_dirty(true);
    } else if (kind == "pan") {
        if (!pan_labeler_edit_pan(session_, old_a, old_b, a, b, axis.toStdString())) {
            undo_stack_.pop_back();
            if (!session_.last_warning.empty())
                set_feedback(QString::fromStdString(session_.last_warning), "warn");
        } else {
            mark_dirty(true);
        }
    }
    refresh_all();
}

void PanLabelerWidget::delete_selected() {
    const int row = selected_row();
    if (row < 0 || row >= marks_table_->rowCount()) return;
    auto* k_item = marks_table_->item(row, 0);
    if (!k_item) return;
    const QString kind = k_item->data(kRowKindRole).toString();
    const int a = k_item->data(kRowStartRole).toInt();
    const int b = k_item->data(kRowEndRole).toInt();
    const int sug_idx = k_item->data(kRowSugIdxRole).toInt();
    push_undo();
    bool changed = false;
    if (kind == "cut") changed = pan_labeler_remove_cut(session_, a);
    else if (kind == "pan") changed = pan_labeler_remove_pan(session_, a, b);
    else if (kind == "suggest") changed = pan_labeler_reject_suggestion(session_, sug_idx);
    if (changed) mark_dirty(true);
    else undo_stack_.pop_back();
    refresh_all();
}

int PanLabelerWidget::active_suggestion_index() const {
    if (session_.suggestions.empty()) return -1;
    const int row = selected_row();
    if (row >= 0 && row < marks_table_->rowCount()) {
        if (auto* k_item = marks_table_->item(row, 0)) {
            const int idx = k_item->data(kRowSugIdxRole).toInt();
            if (idx >= 0 && idx < static_cast<int>(session_.suggestions.size())) return idx;
        }
    }
    for (int i = 0; i < static_cast<int>(session_.suggestions.size()); ++i) {
        const auto& s = session_.suggestions[static_cast<size_t>(i)];
        if (session_.current_idx >= s.start_idx && session_.current_idx <= s.end_idx) return i;
    }
    return 0;
}

void PanLabelerWidget::step_suggestion(int direction) {
    if (session_.suggestions.empty()) {
        set_feedback("No pending candidate suggestions.", "info");
        return;
    }
    const int cur = session_.current_idx;
    int target = -1;
    if (direction > 0) {
        for (int i = 0; i < static_cast<int>(session_.suggestions.size()); ++i) {
            if (session_.suggestions[static_cast<size_t>(i)].start_idx > cur) {
                target = i;
                break;
            }
        }
        if (target < 0) target = 0;
    } else {
        for (int i = static_cast<int>(session_.suggestions.size()) - 1; i >= 0; --i) {
            if (session_.suggestions[static_cast<size_t>(i)].start_idx < cur) {
                target = i;
                break;
            }
        }
        if (target < 0) target = static_cast<int>(session_.suggestions.size()) - 1;
    }
    for (int r = 0; r < marks_table_->rowCount(); ++r) {
        if (marks_table_->item(r, 0)->data(kRowSugIdxRole).toInt() == target) {
            marks_table_->setCurrentCell(r, 0);
            break;
        }
    }
    jump_to(session_.suggestions[static_cast<size_t>(target)].start_idx);
    refresh_triage_bar();
}

void PanLabelerWidget::accept_selected_suggestion(const std::string& axis_override) {
    const int idx = active_suggestion_index();
    if (idx < 0) {
        set_feedback("No candidate suggestion to accept.", "info");
        return;
    }
    push_undo();
    if (!pan_labeler_accept_suggestion_with_axis(session_, idx, axis_override)) {
        undo_stack_.pop_back();
        if (!session_.last_warning.empty())
            set_feedback(QString::fromStdString(session_.last_warning), "warn");
        return;
    }
    mark_dirty(true);
    refresh_all();
    set_feedback(QString("Accepted suggestion (%1 remaining).")
                     .arg(session_.suggestions.size()),
                 "ok");
    if (!session_.suggestions.empty()) {
        const int next = std::min(idx, static_cast<int>(session_.suggestions.size()) - 1);
        jump_to(session_.suggestions[static_cast<size_t>(next)].start_idx);
    }
}

void PanLabelerWidget::accept_current_suggestion(const QString& axis_override) {
    accept_selected_suggestion(axis_override.toStdString());
}

void PanLabelerWidget::trim_selected_suggestion() {
    const int idx = active_suggestion_index();
    if (idx < 0) {
        set_feedback("No candidate suggestion to trim.", "info");
        return;
    }
    pan_labeler_trim_suggestion(session_, idx);
    jump_to(*session_.pan_start);
    refresh_scrubber();
    if (filmstrip_) pan_film_of(filmstrip_)->refresh_marks();
    if (overview_bar_) pan_overview_of(overview_bar_)->refresh();
    set_feedback("Copied suggestion to active draft span — adjust with [ and ], then commit V or H.",
                 "info");
}

void PanLabelerWidget::trim_current_suggestion() { trim_selected_suggestion(); }

void PanLabelerWidget::reject_selected_suggestion() {
    const int idx = active_suggestion_index();
    if (idx < 0) {
        set_feedback("No candidate suggestion to reject.", "info");
        return;
    }
    push_undo();
    if (!pan_labeler_reject_suggestion(session_, idx)) {
        undo_stack_.pop_back();
        return;
    }
    mark_dirty(true);
    refresh_all();
    set_feedback(QString("Rejected suggestion (%1 remaining).")
                     .arg(session_.suggestions.size()),
                 "info");
    if (!session_.suggestions.empty()) {
        const int next = std::min(idx, static_cast<int>(session_.suggestions.size()) - 1);
        jump_to(session_.suggestions[static_cast<size_t>(next)].start_idx);
    }
}

void PanLabelerWidget::reject_current_suggestion() { reject_selected_suggestion(); }

void PanLabelerWidget::step_cut(int direction) {
    if (session_.cuts.empty()) {
        set_feedback("No cuts marked yet.", "info");
        return;
    }
    if (direction < 0) {
        int best = -1;
        for (const auto& cut : session_.cuts)
            if (cut.after_idx < session_.current_idx) best = cut.after_idx;
        if (best >= 0) jump_to(best);
        else set_feedback("No earlier cut.", "info");
        return;
    }
    for (const auto& cut : session_.cuts) {
        if (cut.after_idx > session_.current_idx) {
            jump_to(cut.after_idx);
            return;
        }
    }
    set_feedback("No later cut.", "info");
}

void PanLabelerWidget::toggle_cut_at(int after_idx) {
    if (session_.frames.empty()) return;
    if (after_idx < 0 || after_idx + 1 >= static_cast<int>(session_.frames.size())) {
        set_feedback("Cannot mark a cut after the final frame.", "warn");
        return;
    }
    push_undo();
    pan_labeler_toggle_cut(session_, after_idx);
    mark_dirty(true);
    refresh_all();
}

void PanLabelerWidget::toggle_cut() { toggle_cut_at(session_.current_idx); }

void PanLabelerWidget::set_span_start() {
    if (session_.frames.empty()) return;
    session_.pan_start = session_.current_idx;
    refresh_scrubber();
    if (filmstrip_) pan_film_of(filmstrip_)->refresh_marks();
    if (overview_bar_) pan_overview_of(overview_bar_)->refresh();
}

void PanLabelerWidget::set_span_end() {
    if (session_.frames.empty()) return;
    session_.pan_end = session_.current_idx;
    refresh_scrubber();
    if (filmstrip_) pan_film_of(filmstrip_)->refresh_marks();
    if (overview_bar_) pan_overview_of(overview_bar_)->refresh();
}

void PanLabelerWidget::clear_span() {
    pan_labeler_clear_span(session_);
    refresh_scrubber();
    if (filmstrip_) pan_film_of(filmstrip_)->refresh_marks();
    if (overview_bar_) pan_overview_of(overview_bar_)->refresh();
}

void PanLabelerWidget::commit_axis(const std::string& axis) {
    push_undo();
    if (!pan_labeler_commit_span(session_, axis)) {
        undo_stack_.pop_back();
        set_feedback(QString::fromStdString(session_.last_warning), "warn");
        return;
    }
    mark_dirty(true);
    refresh_all();
    set_feedback(QString("Committed %1 pan (%2 total pans).")
                     .arg(QString::fromStdString(axis))
                     .arg(session_.pans.size()),
                 "ok");
}

void PanLabelerWidget::toggle_playback() {
    if (session_.frames.empty()) return;
    if (play_timer_->isActive()) {
        stop_playback();
        return;
    }
    play_timer_->setInterval(std::max(16, 1000 / std::max(1, playback_fps_)));
    play_timer_->start();
    if (play_btn_) play_btn_->setText("⏸ Pause (Space)");
}

void PanLabelerWidget::stop_playback() {
    if (play_timer_ && play_timer_->isActive()) play_timer_->stop();
    if (play_btn_) play_btn_->setText("▶ Play (Space)");
}

void PanLabelerWidget::on_playback_tick() {
    if (session_.frames.empty()) {
        stop_playback();
        return;
    }
    int lo = 0;
    int hi = static_cast<int>(session_.frames.size()) - 1;
    if (loop_span_) {
        if (session_.pan_start && session_.pan_end) {
            lo = std::min(*session_.pan_start, *session_.pan_end);
            hi = std::max(*session_.pan_start, *session_.pan_end);
        } else if (const int idx = active_suggestion_index(); idx >= 0) {
            lo = session_.suggestions[static_cast<size_t>(idx)].start_idx;
            hi = session_.suggestions[static_cast<size_t>(idx)].end_idx;
        }
    }
    const int cur = session_.current_idx;
    if (cur >= hi) {
        if (loop_span_) jump_to(lo);
        else stop_playback();
        return;
    }
    const bool cut_here = std::any_of(session_.cuts.begin(), session_.cuts.end(),
                                      [&](const PanCutMark& c) { return c.after_idx == cur; });
    if (cut_here && !loop_span_) {
        stop_playback();
        set_feedback(QString("Paused at marked cut after frame #%1.").arg(cur), "info");
        return;
    }
    jump_to(cur + 1);
}

void PanLabelerWidget::keyPressEvent(QKeyEvent* event) {
    if (rp::dashboard::contact_sheet_typing()) {
        if (event->key() == Qt::Key_Escape) {
            setFocus();
            event->accept();
            return;
        }
        QWidget::keyPressEvent(event);
        return;
    }
    const int key = event->key();
    const bool shift = event->modifiers() & Qt::ShiftModifier;
    const bool ctrl = event->modifiers() & Qt::ControlModifier;

    if (ctrl && key == Qt::Key_S) {
        save_labels();
        return;
    }
    if ((ctrl && key == Qt::Key_Z) || (key == Qt::Key_Z && !shift)) {
        undo();
        return;
    }
    if (session_.frames.empty()) {
        QWidget::keyPressEvent(event);
        return;
    }
    if (key == Qt::Key_Left || key == Qt::Key_A) {
        jump_to(session_.current_idx - (shift ? 10 : 1));
        return;
    }
    if (key == Qt::Key_Right || key == Qt::Key_D) {
        jump_to(session_.current_idx + (shift ? 10 : 1));
        return;
    }
    if (key == Qt::Key_Home) {
        jump_to(0);
        return;
    }
    if (key == Qt::Key_End) {
        jump_to(static_cast<int>(session_.frames.size()) - 1);
        return;
    }
    if (key == Qt::Key_Space) {
        toggle_playback();
        return;
    }
    if (key == Qt::Key_L) {
        if (loop_span_chk_) loop_span_chk_->toggle();
        return;
    }
    if (key == Qt::Key_1) { set_view_mode(ViewMode::SideBySide); return; }
    if (key == Qt::Key_2) { set_view_mode(ViewMode::Single); return; }
    if (key == Qt::Key_3) { set_view_mode(ViewMode::OnionSkin); return; }
    if (key == Qt::Key_4) { set_view_mode(ViewMode::MotionDiff); return; }
    if (key == Qt::Key_C) { toggle_cut(); return; }
    if (key == Qt::Key_BracketLeft) { set_span_start(); return; }
    if (key == Qt::Key_BracketRight) { set_span_end(); return; }
    if (key == Qt::Key_Escape) { clear_span(); return; }
    if (key == Qt::Key_V) {
        if (shift) accept_selected_suggestion("vertical");
        else commit_axis("vertical");
        return;
    }
    if (key == Qt::Key_H) {
        if (shift) accept_selected_suggestion("horizontal");
        else commit_axis("horizontal");
        return;
    }
    if (key == Qt::Key_N) { step_suggestion(1); return; }
    if (key == Qt::Key_P) { step_suggestion(-1); return; }
    if (key == Qt::Key_Y) { accept_selected_suggestion(); return; }
    if (key == Qt::Key_T) { trim_selected_suggestion(); return; }
    if (key == Qt::Key_X) { reject_selected_suggestion(); return; }
    if (key == Qt::Key_Delete || key == Qt::Key_Backspace) {
        delete_selected();
        return;
    }
    QWidget::keyPressEvent(event);
}

}  // namespace rp::dashboard::stitch
