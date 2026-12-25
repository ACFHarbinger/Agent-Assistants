#pragma once

// Builds canonical rp.selection_manifest.v1 JSON payloads for Extract -> Stitch handoffs (#597).

#include "core/contact_sheet_triage.hpp"
#include "core/selection_manifest.hpp"
#include "gallery_model.hpp"

#include <QDir>
#include <QFileInfo>
#include <QString>

#include <algorithm>
#include <cctype>
#include <set>
#include <string>
#include <vector>

namespace rp::dashboard::extract {

inline bool is_extract_stitch_image(const std::string& path) {
    const size_t dot = path.find_last_of('.');
    if (dot == std::string::npos || dot + 1 >= path.size()) return false;
    std::string ext = path.substr(dot + 1);
    for (char& c : ext) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return ext == "png" || ext == "jpg" || ext == "jpeg" || ext == "webp" ||
           ext == "bmp" || ext == "tif" || ext == "tiff";
}

inline std::string build_selection_manifest_for_gallery(
    const std::string& run_id, const std::vector<GalleryItem>& items, const std::string& shot_id = "",
    std::string* out_error = nullptr,
    const rp::dashboard::ContactSheetTriage* triage = nullptr) {
    QList<selection::Member> members;
    std::set<std::string> seen;
    int idx = 0;
    const QString qrun = QString::fromStdString(run_id.empty() ? "extract-existing" : run_id);
    const std::optional<QString> qshot =
        shot_id.empty() ? std::nullopt : std::optional<QString>(QString::fromStdString(shot_id));
    for (const auto& item : items) {
        if (item.path.empty() || !is_extract_stitch_image(item.path)) continue;
        if (!seen.insert(item.path).second) continue;
        const auto mark = triage ? triage->mark_of(item.id) : rp::dashboard::TriageMark::Unmarked;
        if (mark == rp::dashboard::TriageMark::Hide) continue;
        const QFileInfo fi(QString::fromStdString(item.path));
        if (!fi.isFile()) continue;
        try {
            const QString mid = QStringLiteral("ext-%1").arg(++idx);
            const QByteArray sha = selection::digest(fi.dir(), fi.fileName(), mid);
            const QString frame_id = QString::fromStdString(
                item.id.empty() ? fi.fileName().toStdString() : item.id);
            const std::optional<QString> item_shot =
                !item.shot_id.empty() ? std::optional<QString>(QString::fromStdString(item.shot_id))
                                      : qshot;
            const std::optional<QString> item_hold =
                !item.hold_id.empty() ? std::optional<QString>(QString::fromStdString(item.hold_id))
                                      : std::nullopt;
            members.append(selection::Member{
                mid, fi.absoluteFilePath(), sha,
                QStringLiteral("extract"), qrun, frame_id,
                item_shot, item_hold, item.cut_barrier,
                selection::Roles{true, rp::dashboard::ContactSheetTriage::registration_role(mark),
                                 rp::dashboard::ContactSheetTriage::composite_role(mark), item.cut_barrier},
                item.t_ms.has_value() ? std::optional<qint64>(*item.t_ms) : std::nullopt,
                {}});
        } catch (const std::exception&) {
            continue;
        }
    }
    if (members.isEmpty()) {
        if (out_error) *out_error = "No readable image files available for SelectionManifest.";
        return {};
    }
    try {
        selection::Selection sel(std::move(members), {}, qrun);
        return sel.to_json_bytes().toStdString();
    } catch (const std::exception& ex) {
        if (out_error) *out_error = ex.what();
        return {};
    }
}

}  // namespace rp::dashboard::extract
