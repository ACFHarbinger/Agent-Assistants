// What ImageCutterPanel does off the GUI thread: load a page, find its panels, cut, batch export.
#include "image_cutter_panel.hpp"

#include "screens/extract/options/options_model.hpp"

#include <QFileDialog>
#include <QFileInfo>
#include <QLabel>
#include <QLineEdit>
#include <QProgressBar>
#include <QPushButton>
#include <QScrollArea>

#include <ctime>
#include <filesystem>

namespace rp::dashboard::extract {
namespace {

// One file to cut: a rectangle, or a polygon when there is one.
struct Cut {
    QRect rect;
    QPolygon polygon;
    std::string filename;
    int index;
};

struct CutResult {
    std::vector<GalleryItem> items;
    bool stopped = false;
    std::string unrecorded{};  // why the page's panels were not recorded, if they were not
};

bool save_cut(const QImage& source, const Cut& cut, const std::string& out_dir, GalleryItem& item) {
    const bool panel = !cut.polygon.isEmpty();
    const QImage crop = panel ? crop_panel_polygon(source, cut.polygon) : source.copy(cut.rect);
    const auto file = std::filesystem::path(out_dir) / cut.filename;
    if (crop.isNull() || !crop.save(QString::fromStdString(file.string()), "PNG")) return false;
    std::error_code ec;
    const auto size = std::filesystem::file_size(file, ec);
    item.id = item.name = cut.filename;
    item.index = cut.index - 1;
    item.path = file.string();
    item.kind = "image";
    item.mode = panel ? "auto_panels" : "sheet_cut";
    item.mtime = static_cast<double>(std::time(nullptr));
    if (!ec) item.size_bytes = static_cast<int64_t>(size);
    return true;
}

}  // namespace

void ImageCutterPanel::load_image_file(const QString& path) {
    const QString clean = path.trimmed();
    if (clean.isEmpty()) return;
    summary_label_->setText(QStringLiteral("Loading %1…").arg(QFileInfo(clean).fileName()));
    cut_btn_->setEnabled(false);
    struct Loaded {
        std::string key;
        QDateTime modified;
        QImage image;
    };
    const auto load = [clean](const auto&) {
        const QFileInfo file(clean);
        return Loaded{file.canonicalFilePath().toStdString(), file.lastModified(), QImage(clean)};
    };
    load_job_.start(load, [this, clean, before = source_edit_->text()](const Loaded& loaded) {
        if (loaded.image.isNull()) {
            refresh_overlay();  // the image before this one, if any, can still be cut
            summary_label_->setText("Failed to load image: " + clean);
            emit status_message("Image Sheet: failed to load " + clean);
            return;
        }
        const bool changed = config_.source_path != clean.toStdString();
        source_image_ = loaded.image;
        source_key_ = loaded.key;
        source_modified_ = loaded.modified;
        config_.source_path = clean.toStdString();
        forget_panels();  // they belong to the image before this one, whatever the arrangement
        const auto edit = edited_.find(source_key_);
        if (edit != edited_.end() && edit->second.modified != source_modified_) edited_.erase(edit);
        updating_ui_ = true;
        // Another path may have been typed while this one loaded.
        if (source_edit_->text() == before) source_edit_->setText(clean);
        updating_ui_ = false;
        canvas_->set_image(source_image_);
        canvas_->set_fit_mode(true, scroll_area_->viewport()->size());
        zoom_label_->setText("Fit");
        refresh_overlay();
        if (changed) emit config_changed();
    });
}

void ImageCutterPanel::forget_panels() {
    find_job_.cancel();
    recorded_job_.cancel();
    finding_ = recorded_ = false;
    panels_for_ = 0;
    detected_panels_.clear();
    show_panels();
}

void ImageCutterPanel::show_panels() {
    canvas_->set_panels(auto_panels() ? detected_panels_ : std::vector<DetectedPanel>{});
}

// Another reading order only changes the numbers; the user's corners stay.
void ImageCutterPanel::renumber_panels() {
    if (numbered_for_ == config_.reading_order) return;
    numbered_for_ = config_.reading_order;
    const auto order = parse_reading_order(numbered_for_);
    sort_panels_reading_order(detected_panels_, order, stem_from_path(config_.source_path));
    for (auto& [key, page] : edited_)
        sort_panels_reading_order(page.panels, order, stem_from_path(page.source_path));
    show_panels();
}

// Shows the open page's panels: as the user left them, else as an earlier export recorded them,
// else as a search finds them.
void ImageCutterPanel::find_panels() {
    if (panels_for_ == source_image_.cacheKey()) return;
    forget_panels();
    panels_for_ = source_image_.cacheKey();
    const auto edit = edited_.find(source_key_);
    if (edit != edited_.end() && !edit->second.panels.empty()) {
        detected_panels_ = edit->second.panels;
        show_panels();
        return;
    }
    const bool afresh = edit != edited_.end();  // the user asked for a new search
    finding_ = true;
    struct Found {
        std::vector<DetectedPanel> panels;
        bool recorded = false;
    };
    const std::string out_dir = resolve_target_out_dir();
    find_job_.start(
        [image = source_image_, source = config_.source_path, order = parse_reading_order(config_.reading_order),
         out_dir, afresh](const common::BackgroundJob::Handle& job) {
            Found found;
            if (!afresh) found.panels = recorded_panels(out_dir, source, order);
            found.recorded = !found.panels.empty();
            AutoPanelParams params;
            params.order = order;
            if (!found.recorded)
                found.panels = detect_comic_panels(image, stem_from_path(source), params, [&] { return job.cancelled(); });
            return found;
        },
        [this, order = config_.reading_order, out_dir, afresh](Found found) {
            finding_ = false;
            detected_panels_ = std::move(found.panels);
            recorded_ = found.recorded;
            if (order != config_.reading_order)
                sort_panels_reading_order(detected_panels_, parse_reading_order(config_.reading_order),
                                          stem_from_path(config_.source_path));
            if (afresh) edited_[source_key_] = open_page();
            show_panels();
            refresh_overlay();
            if (out_dir != resolve_target_out_dir()) look_up_recorded_panels();
        });
}

void ImageCutterPanel::find_panels_again() {
    if (source_image_.isNull() || !auto_panels()) return;
    forget_panels();
    edited_[source_key_] = {config_.source_path, {}, source_modified_};  // no panels: search afresh
    refresh_overlay();
}

// Another output folder may hold an earlier export of the open page.
void ImageCutterPanel::look_up_recorded_panels() {
    recorded_job_.cancel();
    if (!panels_for_ || finding_ || edited_.count(source_key_)) return;
    recorded_job_.start(
        [out_dir = resolve_target_out_dir(), source = config_.source_path,
         order = parse_reading_order(config_.reading_order)](const auto&) {
            return recorded_panels(out_dir, source, order);
        },
        [this, order = config_.reading_order](std::vector<DetectedPanel> panels) {
            if (panels.empty() || edited_.count(source_key_)) return;
            if (order != config_.reading_order)
                sort_panels_reading_order(panels, parse_reading_order(config_.reading_order),
                                          stem_from_path(config_.source_path));
            detected_panels_ = std::move(panels);
            recorded_ = true;
            show_panels();
            refresh_overlay();
        });
}

void ImageCutterPanel::refresh_overlay() {
    cut_btn_->setEnabled(false);
    planned_rects_.clear();
    const bool auto_mode = auto_panels();
    renumber_panels();
    if (source_image_.isNull() || (!auto_mode && finding_)) forget_panels();
    if (!source_image_.isNull() && auto_mode) find_panels();
    // Drawing them anew ends a drag, so only when they appear or go.
    if (canvas_->panels().empty() != (!auto_mode || detected_panels_.empty())) show_panels();
    find_again_btn_->setEnabled(auto_mode && !source_image_.isNull() && !finding_);
    if (!source_image_.isNull() && !auto_mode) {
        planned_rects_ =
            compute_sheet_cut_rects(source_image_.width(), source_image_.height(), config_);
    }
    canvas_->set_rects(planned_rects_);
    if (source_image_.isNull()) return;

    const std::string target_out = resolve_target_out_dir();
    const std::string err = validate_extract_output_dir(target_out, config_.source_path);
    if (!err.empty()) {
        summary_label_->setText("Output blocked: " + QString::fromStdString(err));
        return;
    }
    if (finding_) {
        summary_label_->setText("Finding panels…");
        return;
    }
    if (auto_mode) {
        summary_label_->setText(
            QString("Auto Panels %1×%2 · %3 panel(s) (%4) · Output: %5")
                .arg(source_image_.width())
                .arg(source_image_.height())
                .arg(detected_panels_.size())
                .arg(QString::fromStdString(config_.reading_order).toUpper(),
                     QString::fromStdString(target_out)));
        cut_btn_->setEnabled(!running_ && !detected_panels_.empty());
        return;
    }
    int partial_count = 0;
    for (const auto& r : planned_rects_) {
        if (r.partial) ++partial_count;
    }
    summary_label_->setText(
        QString("Sheet %1×%2 · %3 frame(s)%4 · Output: %5")
            .arg(source_image_.width())
            .arg(source_image_.height())
            .arg(planned_rects_.size())
            .arg(partial_count > 0 ? QString(" (%1 partial)").arg(partial_count) : QString(),
                 QString::fromStdString(target_out)));
    cut_btn_->setEnabled(!running_ && !planned_rects_.empty());
}

void ImageCutterPanel::begin_run() {
    running_ = true;
    stop_ = std::make_shared<std::atomic<bool>>(false);
    progress_bar_->setValue(0);
    cut_btn_->setEnabled(false);
    batch_btn_->setEnabled(false);
    cancel_btn_->setEnabled(true);
}

void ImageCutterPanel::finish_run(const QString& summary) {
    running_ = false;
    batch_btn_->setEnabled(true);
    cancel_btn_->setEnabled(false);
    refresh_overlay();
    summary_label_->setText(summary);
    emit status_message(summary);
}

void ImageCutterPanel::cancel_cut() {
    if (!running_) return;
    *stop_ = true;
    cancel_btn_->setEnabled(false);
    summary_label_->setText("Stopping…");
}

void ImageCutterPanel::start_cut_now() {
    if (running_ || source_image_.isNull()) return;
    std::vector<Cut> cuts;
    for (const auto& r : planned_rects_) cuts.push_back({{r.x, r.y, r.w, r.h}, {}, r.filename, r.index});
    if (auto_panels())
        for (const auto& p : detected_panels_) cuts.push_back({{}, p.polygon, p.filename, p.index});
    if (cuts.empty()) return;
    const std::string out_dir = resolve_target_out_dir();
    const std::string err = validate_extract_output_dir(out_dir, config_.source_path);
    if (!err.empty()) {
        emit status_message("Image Sheet output refused: " + QString::fromStdString(err));
        return;
    }
    std::error_code ec;
    std::filesystem::create_directories(std::filesystem::path(out_dir), ec);
    if (ec) {
        emit status_message("Image Sheet failed to create output folder.");
        return;
    }

    begin_run();
    const int total = static_cast<int>(cuts.size());
    run_job_.start(
        [this, stop = stop_, image = source_image_, cuts = std::move(cuts), out_dir, total, panels = auto_panels(),
         page = open_page()](const common::BackgroundJob::Handle& job) {
            CutResult result;
            for (int i = 0; i < total; ++i) {
                if (*stop || job.cancelled()) {
                    result.stopped = true;
                    break;
                }
                GalleryItem item;
                if (save_cut(image, cuts[static_cast<size_t>(i)], out_dir, item))
                    result.items.push_back(std::move(item));
                job.post([this, percent = (i + 1) * 100 / total] { progress_bar_->setValue(percent); });
            }
            if (panels && static_cast<int>(result.items.size()) == total)
                result.unrecorded = record_cut_page(out_dir, page);
            return result;
        },
        [this, total, out_dir](const CutResult& result) {
            QString summary = result.stopped
                                  ? QString("Cancelled after %1 / %2 frame(s).").arg(result.items.size()).arg(total)
                                  : QString("Cut %1 frame(s) into %2")
                                        .arg(result.items.size())
                                        .arg(QString::fromStdString(out_dir));
            if (!result.unrecorded.empty())
                summary += QString(". Panels not recorded: %1.").arg(QString::fromStdString(result.unrecorded));
            finish_run(summary);
            if (!result.items.empty()) emit cut_completed(result.items);
        });
}

void ImageCutterPanel::export_batch_folder(const QString& folder_path, const QString& out_dir) {
    if (running_) return;
    begin_run();
    summary_label_->setText("Batch export: reading the folder…");
    AutoPanelParams params;
    params.order = parse_reading_order(config_.reading_order);
    std::vector<EditedPage> edited;
    for (const auto& [key, page] : edited_) edited.push_back(page);
    if (recorded_) edited.push_back(open_page());  // what is on screen, also for another folder
    run_job_.start(
        [this, stop = stop_, folder = folder_path.toStdString(), out = out_dir.toStdString(), params,
         edited = std::move(edited)](const common::BackgroundJob::Handle& job) {
            return export_batch_panel_folder(folder, out, params, edited, [&](int done, int total) {
                if (*stop || job.cancelled()) return false;
                job.post([this, done, total] {
                    progress_bar_->setValue(done * 100 / total);
                    if (!*stop_) summary_label_->setText(QString("Batch export: page %1 of %2").arg(done + 1).arg(total));
                });
                return true;
            });
        },
        [this](const BatchPanelExportResult& res) {
            if (res.ok) progress_bar_->setValue(100);
            finish_run(res.ok ? QStringLiteral("Batch Auto Panels: %1 page(s), %2 panel(s) → %3")
                                    .arg(res.pages_processed)
                                    .arg(res.panels_exported)
                                    .arg(QString::fromStdString(res.manifest_path))
                       : res.cancelled
                           ? QStringLiteral("Batch export stopped after %1 page(s). Run it again with the same "
                                            "output folder to continue.")
                                 .arg(res.pages_processed)
                           : QStringLiteral("Batch export failed: %1").arg(QString::fromStdString(res.error)));
            emit batch_finished(res);
        });
}

void ImageCutterPanel::on_batch_folder_clicked() {
    const QString in_dir = QFileDialog::getExistingDirectory(this, "Select Comic/Manga Pages Folder");
    if (in_dir.isEmpty()) return;
    QString out_dir = QString::fromStdString(resolve_target_out_dir());
    if (out_dir.isEmpty()) {
        out_dir = QFileDialog::getExistingDirectory(this, "Select Batch Output Folder");
    }
    if (out_dir.isEmpty()) return;
    export_batch_folder(in_dir, out_dir);
}

}  // namespace rp::dashboard::extract
