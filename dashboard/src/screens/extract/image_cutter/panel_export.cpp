// Cutting detected panels out of comic pages, one page or a folder at a time. No widgets, so it
// runs on any thread.
#include "auto_panels.hpp"

#include "screens/extract/options/options_model.hpp"

#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QHash>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QMap>
#include <QPainter>
#include <QPainterPath>
#include <QSaveFile>
#include <QSet>

#include <memory>
#include <tuple>

namespace rp::dashboard::extract {

namespace {

bool is_panel_image_file(const QString& name) {
    const QString ext = QFileInfo(name).suffix().toLower();
    return ext == "png" || ext == "jpg" || ext == "jpeg" || ext == "webp" ||
           ext == "bmp" || ext == "tif" || ext == "tiff";
}

}  // namespace

QImage crop_panel_polygon(const QImage& source, const QPolygon& polygon) {
    if (source.isNull() || polygon.size() < 3) return {};
    const QRect bbox = polygon.boundingRect().intersected(source.rect());
    if (bbox.isEmpty()) return {};
    QImage out(bbox.size(), QImage::Format_ARGB32);
    out.fill(Qt::transparent);
    QPainter p(&out);
    p.setRenderHint(QPainter::Antialiasing, true);
    QPainterPath clip;
    clip.addPolygon(QPolygonF(polygon.translated(-bbox.topLeft())));
    clip.closeSubpath();
    p.setClipPath(clip);
    p.drawImage(QPoint(0, 0), source, bbox);
    return out;
}

QByteArray compute_source_sha256_hex(const std::string& path) {
    QFile f(QString::fromStdString(path));
    if (!f.open(QIODevice::ReadOnly)) return {};
    QCryptographicHash h(QCryptographicHash::Sha256);
    if (!h.addData(&f)) return {};
    return h.result().toHex();
}

selection::Selection build_panel_selection_manifest(
    const std::string& manifest_id,
    const std::vector<std::tuple<std::string, std::string, QByteArray, DetectedPanel>>& records) {
    QList<selection::Member> members;
    members.reserve(static_cast<int>(records.size()));
    int idx = 0;
    for (const auto& [src_path, out_rel_path, crop_sha, panel] : records) {
        QList<QPoint> pts;
        pts.reserve(panel.polygon.size());
        for (const auto& pt : panel.polygon) pts.append(pt);
        const QString mid = QStringLiteral("panel-%1").arg(++idx);
        members.append(selection::Member{
            mid, QString::fromStdString(out_rel_path), crop_sha,
            QString::fromStdString(src_path), QString::fromStdString(manifest_id),
            QString::fromStdString(panel.filename),
            QString::fromStdString(stem_from_path(src_path)),
            std::nullopt, false, selection::Roles{true, false, true, false},
            std::nullopt, std::move(pts)});
    }
    return selection::Selection(std::move(members), {}, QString::fromStdString(manifest_id));
}

namespace {

constexpr auto kProgressName = "auto_panels_progress.json";
constexpr auto kProvenanceName = "panel_provenance.json";

QString canon_path(const QString& path) {
    const QString c = QFileInfo(path).canonicalFilePath();
    return c.isEmpty() ? QFileInfo(path).absoluteFilePath() : c;
}

QJsonObject load_json(const QString& path) {
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly)) return {};
    const auto doc = QJsonDocument::fromJson(f.readAll());
    return doc.isObject() ? doc.object() : QJsonObject{};
}

void write_json(const QString& path, const QJsonObject& obj) {
    QSaveFile f(path);
    if (f.open(QIODevice::WriteOnly) && f.write(QJsonDocument(obj).toJson(QJsonDocument::Compact)) > 0)
        f.commit();
}

QJsonArray poly_json(const QPolygon& poly) {
    QJsonArray arr;
    for (const QPoint& pt : poly) arr.append(QJsonArray{pt.x(), pt.y()});
    return arr;
}

using PanelRecord = std::tuple<std::string, std::string, QByteArray, DetectedPanel>;

struct PageExportRecord {
    QString entry, source_path, page_dir;
    QByteArray source_sha;
    std::vector<PanelRecord> panels;
    bool intact{true};  // its crops are as they were written
};

QJsonObject page_to_json(const PageExportRecord& page) {
    QJsonArray panels;
    for (const auto& rec : page.panels) {
        const auto& panel = std::get<3>(rec);
        const QRect b = panel.polygon.boundingRect();
        panels.append(QJsonObject{{"crop_path", QString::fromStdString(std::get<1>(rec))},
                                  {"crop_sha256", QString::fromLatin1(std::get<2>(rec))},
                                  {"filename", QString::fromStdString(panel.filename)},
                                  {"index", panel.index},
                                  {"polygon", poly_json(panel.polygon)},
                                  {"transform", QJsonObject{{"bbox_x", b.x()},
                                                            {"bbox_y", b.y()},
                                                            {"bbox_w", b.width()},
                                                            {"bbox_h", b.height()}}}});
    }
    return QJsonObject{{"entry", page.entry},
                       {"source_path", page.source_path},
                       {"source_sha256", QString::fromLatin1(page.source_sha)},
                       {"page_dir", page.page_dir},
                       {"panels", panels}};
}

// Checks the crops too when `out_root` is given.
bool page_from_json(const QJsonObject& obj, const QDir* out_root, PageExportRecord* out) {
    PageExportRecord page;
    page.entry = obj.value("entry").toString();
    page.source_path = obj.value("source_path").toString();
    page.source_sha = obj.value("source_sha256").toString().toLatin1();
    page.page_dir = obj.value("page_dir").toString();
    if (page.entry.isEmpty() || page.source_sha.size() != 64) return false;
    for (const auto& item : obj.value("panels").toArray()) {
        const QJsonObject p = item.toObject();
        const QString rel = p.value("crop_path").toString();
        const QByteArray crop_sha = p.value("crop_sha256").toString().toLatin1();
        if (rel.isEmpty() || crop_sha.size() != 64) return false;
        if (out_root && compute_source_sha256_hex(out_root->filePath(rel).toStdString()) != crop_sha)
            page.intact = false;
        DetectedPanel panel;
        panel.index = p.value("index").toInt();
        panel.filename = p.value("filename").toString().toStdString();
        for (const auto& pt : p.value("polygon").toArray()) {
            const QJsonArray xy = pt.toArray();
            if (xy.size() == 2) panel.polygon.append(QPoint(xy[0].toInt(), xy[1].toInt()));
        }
        if (panel.polygon.size() < 3) return false;
        page.panels.emplace_back(page.source_path.toStdString(), rel.toStdString(), crop_sha, panel);
    }
    *out = std::move(page);
    return true;
}

std::vector<DetectedPanel> panels_of(const PageExportRecord& page) {
    std::vector<DetectedPanel> panels;
    for (const auto& rec : page.panels) panels.push_back(std::get<3>(rec));
    return panels;
}

// The page's panels numbered for `wanted`, if they were numbered in the other reading order, and
// otherwise nothing. Corners the user moved are kept; they can also put panels in neither order,
// and such a page is left as it is.
std::vector<DetectedPanel> renumbered(const PageExportRecord& page, ReadingOrder wanted, const std::string& stem) {
    const auto sorted = [&](ReadingOrder order) {
        auto panels = panels_of(page);
        sort_panels_reading_order(panels, order, stem);
        return panels;
    };
    const auto is_recorded = [&](const std::vector<DetectedPanel>& panels) {
        for (size_t i = 0; i < panels.size(); ++i)
            if (panels[i].polygon != std::get<3>(page.panels[i]).polygon) return false;
        return true;
    };
    auto panels = sorted(wanted);
    const auto other = wanted == ReadingOrder::Rtl ? ReadingOrder::Ltr : ReadingOrder::Rtl;
    if (is_recorded(panels) || !is_recorded(sorted(other))) return {};
    return panels;
}

void write_records(const QDir& out_root, const QJsonArray& pages, const QJsonArray& completed) {
    write_json(out_root.filePath(kProvenanceName),
               QJsonObject{{"schema", "rp.auto_panels_provenance.v1"}, {"pages", pages}});
    write_json(out_root.filePath(kProgressName), QJsonObject{{"completed", completed}});
}

}  // namespace

std::vector<DetectedPanel> recorded_panels(const std::string& out_dir, const std::string& source_path,
                                           ReadingOrder order) {
    const QDir out_root(QString::fromStdString(out_dir));
    const QString entry = QFileInfo(QString::fromStdString(source_path)).fileName();
    for (const auto& item : load_json(out_root.filePath(kProvenanceName)).value("pages").toArray()) {
        PageExportRecord page;
        if (item.toObject().value("entry").toString() != entry) continue;
        if (!page_from_json(item.toObject(), nullptr, &page)) return {};
        if (compute_source_sha256_hex(source_path) != page.source_sha) return {};
        auto panels = renumbered(page, order, stem_from_path(source_path));
        return panels.empty() ? panels_of(page) : panels;
    }
    return {};
}

std::string record_cut_page(const std::string& out_dir, const EditedPage& cut) {
    const QDir out_root(QString::fromStdString(out_dir));
    const QFileInfo source(QString::fromStdString(cut.source_path));
    PageExportRecord page{source.fileName(), source.filePath(), {}, compute_source_sha256_hex(cut.source_path), {}};
    if (page.source_sha.isEmpty() || source.lastModified() != cut.modified)
        return "the image file has changed since it was opened";
    for (const auto& panel : cut.panels) {
        const QByteArray sha = compute_source_sha256_hex((out_dir + "/").append(panel.filename));
        if (sha.isEmpty()) return "a frame could not be read back";
        page.panels.emplace_back(cut.source_path, panel.filename, sha, panel);
    }
    QJsonArray pages, completed;
    for (const auto& item : load_json(out_root.filePath(kProvenanceName)).value("pages").toArray()) {
        const QJsonObject other = item.toObject();
        if (other.value("entry").toString() != page.entry) {
            pages.append(item);
            continue;
        }
        // Records go by file name. A page that a batch export put here has its crops in its own
        // folder, which this cut did not touch: it keeps its record while it is another image, from
        // another place, that still exists. In every other case the record follows the crops.
        const QString from = other.value("source_path").toString();
        if (!other.value("page_dir").toString().isEmpty() &&
            other.value("source_sha256").toString().toLatin1() != page.source_sha &&
            canon_path(from) != canon_path(page.source_path) && QFileInfo::exists(from))
            return "the folder holds another page named " + page.entry.toStdString();
    }
    pages.append(page_to_json(page));
    // Not completed: a batch export still has to put it in the page's own folder.
    for (const auto& item : load_json(out_root.filePath(kProgressName)).value("completed").toArray())
        if (item.toString() != page.entry) completed.append(item);
    write_records(out_root, pages, completed);
    return {};
}

BatchPanelExportResult export_batch_panel_folder(const std::string& folder_path,
                                                 const std::string& out_dir,
                                                 const AutoPanelParams& params,
                                                 const std::vector<EditedPage>& edited,
                                                 const std::function<bool(int, int)>& keep_going) {
    BatchPanelExportResult res;
    const QDir in_dir(QString::fromStdString(folder_path));
    if (!in_dir.exists()) {
        res.error = "Input folder does not exist.";
        return res;
    }
    const QDir out_root(QString::fromStdString(out_dir));
    if (!out_root.mkpath(".")) {
        res.error = "Cannot create output directory.";
        return res;
    }

    QStringList entries;
    for (const QString& entry : in_dir.entryList(QDir::Files | QDir::Readable, QDir::Name)) {
        if (is_panel_image_file(entry)) entries.append(entry);
    }
    if (entries.isEmpty()) {
        res.error = "There are no images in the input folder.";
        return res;
    }
    QMap<QString, int> stem_counts;
    for (const QString& entry : entries) {
        stem_counts[QString::fromStdString(stem_from_path(in_dir.filePath(entry).toStdString()))] += 1;
    }

    QHash<QString, int> position;  // of a page in this folder
    for (int i = 0; i < entries.size(); ++i) position.insert(entries[i], i);
    QMap<QString, PageExportRecord> prior;
    for (const auto& item : load_json(out_root.filePath(kProvenanceName)).value("pages").toArray()) {
        // Checking earlier crops can take a while too. Nothing has changed yet, so just stop.
        if (keep_going && !keep_going(0, int(entries.size()))) {
            res.cancelled = true;
            return res;
        }
        // The crops of a page from another folder are not looked at: its record is only kept.
        const QJsonObject obj = item.toObject();
        PageExportRecord page;
        if (page_from_json(obj, position.contains(obj.value("entry").toString()) ? &out_root : nullptr, &page))
            prior.insert(page.entry, page);
    }
    QSet<QString> completed;
    for (const auto& item : load_json(out_root.filePath(kProgressName)).value("completed").toArray())
        completed.insert(item.toString());

    QMap<QString, const EditedPage*> edits;
    for (const auto& page : edited) edits.insert(canon_path(QString::fromStdString(page.source_path)), &page);
    const QString manifest_path = out_root.filePath("selection_manifest.json");
    std::vector<PageExportRecord> pages;
    // Records the pages done so far and what was recorded before for the rest: pages from `next`
    // on, and pages of another input folder. Written after every page, so a run that is stopped or
    // killed can be continued.
    const auto save_state = [&](int next) {
        QJsonArray provenance, names;
        const auto add = [&](const PageExportRecord& page, bool done) {
            provenance.append(page_to_json(page));
            if (done) names.append(page.entry);
        };
        for (const auto& page : pages) add(page, true);
        for (const auto& page : prior)
            if (position.value(page.entry, next) >= next) add(page, completed.contains(page.entry));
        write_records(out_root, provenance, names);
    };
    for (int i = 0; i < entries.size(); ++i) {
        const QString& entry = entries[i];
        if (keep_going && !keep_going(i, int(entries.size()))) {
            // An earlier manifest is still right if no page was cut, and is gone otherwise.
            res.cancelled = true;
            save_state(i);
            return res;
        }
        const QString src_path = in_dir.filePath(entry);
        const QByteArray src_sha = compute_source_sha256_hex(src_path.toStdString());
        if (src_sha.isEmpty()) continue;
        const EditedPage* edit = edits.value(canon_path(src_path));
        if (edit && edit->modified.isValid() && edit->modified != QFileInfo(src_path).lastModified())
            edit = nullptr;
        const std::string stem = stem_from_path(src_path.toStdString());
        std::vector<DetectedPanel> panels;
        if (edit) {
            panels = edit->panels;
        } else if (prior.contains(entry) && prior[entry].source_sha == src_sha) {
            const auto& page = prior[entry];
            panels = renumbered(page, params.order, stem);
            if (panels.empty() && page.intact && completed.contains(entry)) {
                pages.push_back(page);
                res.panels_exported += static_cast<int>(page.panels.size());
                ++res.pages_processed;
                continue;
            }
            if (panels.empty()) panels = panels_of(page);
        }

        const QImage img(src_path);
        if (img.isNull()) continue;
        const QString stem_q = QString::fromStdString(stem);
        QString page_dir = stem_q;
        if (stem_counts[stem_q] > 1) {
            page_dir = entry;
            page_dir.replace('.', '_');
        }
        if (panels.empty()) panels = detect_comic_panels(img, stem, params);
        PageExportRecord page{entry, src_path, page_dir, src_sha, {}};
        out_root.mkpath(page_dir);
        // Replace the page's crops only when all the new ones are written.
        std::vector<std::pair<std::unique_ptr<QSaveFile>, DetectedPanel>> crops;
        for (const auto& panel : panels) {
            const QImage crop = crop_panel_polygon(img, panel.polygon);
            if (crop.isNull()) continue;
            const QString path = out_root.filePath(page_dir + "/" + QString::fromStdString(panel.filename));
            auto file = std::make_unique<QSaveFile>(path);
            if (!file->open(QIODevice::WriteOnly) || !crop.save(file.get(), "PNG") || !file->flush()) {
                res.error = ("Could not write " + path).toStdString();
                save_state(i);
                return res;
            }
            crops.emplace_back(std::move(file), panel);
        }
        if (crops.empty()) continue;
        QFile::remove(manifest_path);  // it describes the crops replaced here
        for (auto& [file, panel] : crops) {
            const std::string rel = (page_dir + "/" + QString::fromStdString(panel.filename)).toStdString();
            const std::string path = file->fileName().toStdString();
            const QByteArray crop_sha = file->commit() ? compute_source_sha256_hex(path) : QByteArray{};
            if (crop_sha.isEmpty()) {
                res.error = "Could not write " + path;
                save_state(i + 1);
                return res;
            }
            page.panels.emplace_back(src_path.toStdString(), rel, crop_sha, panel);
            ++res.panels_exported;
        }
        pages.push_back(std::move(page));
        ++res.pages_processed;
        save_state(i + 1);
    }
    save_state(int(entries.size()));

    std::vector<PanelRecord> records;
    for (const auto& page : pages) records.insert(records.end(), page.panels.begin(), page.panels.end());
    try {
        const auto sel = build_panel_selection_manifest("auto-panels-batch", records);
        sel.write_file(manifest_path);
        res.manifest_path = manifest_path.toStdString();
        res.ok = true;
    } catch (const std::exception& ex) {
        res.error = ex.what();
    }
    return res;
}

}  // namespace rp::dashboard::extract
