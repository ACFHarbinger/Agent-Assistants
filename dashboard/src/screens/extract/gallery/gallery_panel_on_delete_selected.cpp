#include "gallery_panel.hpp"

#include "lightbox_dialog.hpp"
#include "selection_handoff.hpp"
#include "screens/extract/options/options_model.hpp"
#include <QApplication>
#include <QClipboard>
#include <QComboBox>
#include <QFileDialog>
#include <QHBoxLayout>
#include <QIcon>
#include <QInputDialog>
#include <QKeyEvent>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QMenu>
#include <QMessageBox>
#include <QMouseEvent>
#include <QPushButton>
#include <QRubberBand>
#include <QSlider>
#include <QTimer>
#include <QVBoxLayout>
#include <QWheelEvent>
#include <algorithm>
#include <unordered_set>





namespace rp::dashboard::extract {

void ExtractGalleryPanel::on_delete_selected() {
    const auto sel = selected_items();
    if (sel.empty()) return;
    const auto reply = QMessageBox::question(
        this, "Move to Trash",
        QString("Move %1 selected file(s) to extract/_trash?").arg(sel.size()),
        QMessageBox::Yes | QMessageBox::No, QMessageBox::No);
    if (reply != QMessageBox::Yes) return;

    std::vector<std::string> paths;
    paths.reserve(sel.size());
    for (const auto& item : sel) paths.push_back(item.path);
    const json_util::JsonValue payload = build_delete_payload(paths);
    emit delete_paths_requested(QString::fromStdString(json_util::json_stringify(payload)));
}

void ExtractGalleryPanel::select_indices(const std::vector<size_t>& indices) {
    selection_.clear();
    for (size_t idx : indices) {
        if (idx < visible_items_.size()) {
            selection_.selected_ids.insert(visible_items_[idx].id);
            selection_.focused_id = visible_items_[idx].id;
            selection_.anchor_id = visible_items_[idx].id;
        }
    }
    sync_list_selection_from_state();
}

void ExtractGalleryPanel::trigger_compare_selected() {
    on_compare_selected();
}

void ExtractGalleryPanel::on_compare_selected() {
    const auto sel = selected_items();
    if (sel.size() < 2) {
        emit status_message("Select at least 2 frames to compare in Inspect (C).");
        return;
    }
    emit compare_selected_requested(QString::fromStdString(sel[0].path),
                                    QString::fromStdString(sel[1].path));
}

void ExtractGalleryPanel::on_send_to_stitch() {
    const auto sel = selected_items();
    const auto& targets = sel.empty() ? visible_items_ : sel;
    if (targets.empty()) return;
    const std::string manifest =
        build_selection_manifest_for_gallery(run_id_, targets, "", nullptr, &triage_);
    if (!manifest.empty()) {
        emit send_existing_frames_manifest_requested(QString::fromStdString(manifest));
        return;
    }
    const std::string param = build_stitch_inputs_param(run_id_, targets);
    if (!param.empty()) {
        emit send_to_stitch_requested(QString::fromStdString(param));
    }
}

void ExtractGalleryPanel::on_run_and_stitch() {
    emit run_and_stitch_requested();
}

size_t ExtractGalleryPanel::append_items(const std::vector<GalleryItem>& items) {
    std::unordered_set<std::string> known;
    for (const auto& existing : all_items_) known.insert(existing.path);
    size_t added = 0;
    for (const auto& item : items) {
        if (!known.insert(item.path).second) continue;
        all_items_.push_back(item);
        ++added;
    }
    if (added > 0) rebuild_view();
    return added;
}

}  // namespace rp::dashboard::extract
