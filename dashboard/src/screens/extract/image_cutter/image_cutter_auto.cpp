#include "image_cutter_panel.hpp"

#include "screens/extract/options/options_model.hpp"

#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QFileDialog>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLabel>
#include <QMap>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QPen>
#include <QPushButton>
#include <QSet>

#include <algorithm>
#include <cmath>
#include <tuple>

namespace rp::dashboard::extract {

namespace {

bool is_panel_image_file(const QString& name) {
    const QString ext = QFileInfo(name).suffix().toLower();
    return ext == "png" || ext == "jpg" || ext == "jpeg" || ext == "webp" ||
           ext == "bmp" || ext == "tif" || ext == "tiff";
}

}  // namespace

SheetOverlayCanvas::SheetOverlayCanvas(QWidget* parent) : QWidget(parent) {
    setMinimumSize(320, 240);
}

void SheetOverlayCanvas::set_image(const QImage& image) {
    image_ = image;
    update_canvas_size(last_viewport_);
    update();
}

void SheetOverlayCanvas::set_rects(const std::vector<SheetCutRect>& rects) { rects_ = rects; update(); }

void SheetOverlayCanvas::set_panels(const std::vector<DetectedPanel>& panels) {
    panels_ = panels;
    drag_panel_ = -1;
    drag_vertex_ = -1;
    update();
}

void SheetOverlayCanvas::set_fit_mode(bool fit, const QSize& viewport_size) {
    fit_mode_ = fit;
    if (viewport_size.isValid()) last_viewport_ = viewport_size;
    update_canvas_size(last_viewport_);
    update();
}

void SheetOverlayCanvas::set_zoom(double zoom) {
    fit_mode_ = false;
    zoom_ = std::clamp(zoom, 0.1, 8.0);
    update_canvas_size(last_viewport_);
    update();
}

void SheetOverlayCanvas::update_canvas_size(const QSize& viewport_size) {
    if (viewport_size.isValid()) last_viewport_ = viewport_size;
    if (image_.isNull()) {
        resize(std::max(320, last_viewport_.width()), std::max(240, last_viewport_.height()));
        return;
    }
    if (fit_mode_ && last_viewport_.width() > 24 && last_viewport_.height() > 24) {
        const double sx = static_cast<double>(last_viewport_.width() - 16) /
                          static_cast<double>(image_.width());
        const double sy = static_cast<double>(last_viewport_.height() - 16) /
                          static_cast<double>(image_.height());
        zoom_ = std::clamp(std::min(sx, sy), 0.05, 8.0);
    }
    const int cw = std::max(1, static_cast<int>(image_.width() * zoom_));
    const int ch = std::max(1, static_cast<int>(image_.height() * zoom_));
    resize(cw + 16, ch + 16);
}

void SheetOverlayCanvas::paintEvent(QPaintEvent* /*event*/) {
    QPainter p(this);
    p.fillRect(rect(), QColor(20, 18, 22));
    if (image_.isNull()) {
        p.setPen(QColor(154, 167, 189));
        p.drawText(rect(), Qt::AlignCenter,
                   "Load a strip, sprite-sheet, or comic page to preview cut overlay");
        return;
    }

    const QRectF dst(8.0, 8.0, image_.width() * zoom_, image_.height() * zoom_);
    p.setRenderHint(QPainter::SmoothPixmapTransform, zoom_ < 2.0);
    p.drawImage(dst, image_);

    QFont badge_font = p.font();
    badge_font.setPointSize(8);
    badge_font.setBold(true);
    p.setFont(badge_font);

    if (!panels_.empty()) {
        p.setRenderHint(QPainter::Antialiasing, true);
        for (const auto& panel : panels_) {
            QPolygonF screen_poly;
            for (const auto& pt : panel.polygon) {
                screen_poly.append(QPointF(8.0 + pt.x() * zoom_, 8.0 + pt.y() * zoom_));
            }
            QPen pen(QColor(99, 179, 237));
            pen.setWidth(2);
            p.setPen(pen);
            p.setBrush(QColor(99, 179, 237, 28));
            p.drawPolygon(screen_poly);

            // Draggable vertex handles
            p.setPen(QPen(Qt::white, 1));
            p.setBrush(QColor(245, 176, 65));
            for (const auto& pt : screen_poly) {
                p.drawRect(QRectF(pt.x() - 4.0, pt.y() - 4.0, 8.0, 8.0));
            }

            const QRectF bb = screen_poly.boundingRect();
            const QRectF tag(bb.left() + 4, bb.top() + 4, 30, 16);
            p.fillRect(tag, QColor(0, 0, 0, 180));
            p.setPen(Qt::white);
            p.drawText(tag, Qt::AlignCenter, QString("#%1").arg(panel.index));
        }
        return;
    }

    for (const auto& r : rects_) {
        const QRectF box(8.0 + r.x * zoom_, 8.0 + r.y * zoom_, r.w * zoom_, r.h * zoom_);
        QPen pen(r.partial ? QColor(245, 176, 65) : QColor(72, 209, 204));
        pen.setWidth(2);
        pen.setStyle(r.partial ? Qt::DashLine : Qt::SolidLine);
        p.setPen(pen);
        p.setBrush(Qt::NoBrush);
        p.drawRect(box);

        if (box.width() >= 28 && box.height() >= 18) {
            const QRectF tag(box.left() + 2, box.top() + 2, 30, 15);
            p.fillRect(tag, QColor(0, 0, 0, 170));
            p.setPen(Qt::white);
            p.drawText(tag, Qt::AlignCenter, QString("#%1").arg(r.index));
        }
    }
}

void SheetOverlayCanvas::move_panel_vertex(int panel_index, int vertex_index, const QPoint& img_pos) {
    if (panel_index < 0 || static_cast<size_t>(panel_index) >= panels_.size()) return;
    auto& poly = panels_[static_cast<size_t>(panel_index)].polygon;
    if (vertex_index < 0 || vertex_index >= poly.size()) return;
    const QPoint clamped(std::clamp(img_pos.x(), 0, std::max(0, image_.width() - 1)),
                         std::clamp(img_pos.y(), 0, std::max(0, image_.height() - 1)));
    poly[vertex_index] = clamped;
    update();
    emit panel_vertex_moved(panel_index, vertex_index, clamped);
}

void SheetOverlayCanvas::mousePressEvent(QMouseEvent* event) {
    if (event->button() != Qt::LeftButton || panels_.empty() || image_.isNull()) {
        QWidget::mousePressEvent(event);
        return;
    }
    const QPointF pos = event->position();
    double best_dist = 10.0;
    int hit_p = -1;
    int hit_v = -1;
    for (size_t pi = 0; pi < panels_.size(); ++pi) {
        const auto& poly = panels_[pi].polygon;
        for (int vi = 0; vi < poly.size(); ++vi) {
            const QPointF screen_pt(8.0 + poly[vi].x() * zoom_, 8.0 + poly[vi].y() * zoom_);
            const double d = std::hypot(pos.x() - screen_pt.x(), pos.y() - screen_pt.y());
            if (d <= best_dist) {
                best_dist = d;
                hit_p = static_cast<int>(pi);
                hit_v = vi;
            }
        }
    }
    if (hit_p >= 0) {
        drag_panel_ = hit_p;
        drag_vertex_ = hit_v;
        event->accept();
        return;
    }
    QWidget::mousePressEvent(event);
}

void SheetOverlayCanvas::mouseMoveEvent(QMouseEvent* event) {
    if (drag_panel_ < 0 || drag_vertex_ < 0 || image_.isNull() || zoom_ <= 0.0) {
        QWidget::mouseMoveEvent(event);
        return;
    }
    const QPointF pos = event->position();
    const QPoint img_pt(static_cast<int>(std::lround((pos.x() - 8.0) / zoom_)),
                        static_cast<int>(std::lround((pos.y() - 8.0) / zoom_)));
    move_panel_vertex(drag_panel_, drag_vertex_, img_pt);
    event->accept();
}

void SheetOverlayCanvas::mouseReleaseEvent(QMouseEvent* event) {
    if (drag_panel_ >= 0) {
        drag_panel_ = -1;
        drag_vertex_ = -1;
        event->accept();
        return;
    }
    QWidget::mouseReleaseEvent(event);
}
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
    QFile f(path);
    if (f.open(QIODevice::WriteOnly | QIODevice::Truncate))
        f.write(QJsonDocument(obj).toJson(QJsonDocument::Compact));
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

bool page_from_json(const QJsonObject& obj, const QDir& out_root, PageExportRecord* out) {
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
        if (compute_source_sha256_hex(out_root.filePath(rel).toStdString()) != crop_sha) return false;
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

BatchPanelExportResult export_batch_panel_folder_impl(const std::string& folder_path,
                                                      const std::string& out_dir,
                                                      const AutoPanelParams& params,
                                                      const QString& edited_source,
                                                      const std::vector<DetectedPanel>* edited_panels) {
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

    const QStringList entries = in_dir.entryList(QDir::Files | QDir::Readable, QDir::Name);
    QMap<QString, int> stem_counts;
    for (const QString& entry : entries) {
        if (is_panel_image_file(entry))
            stem_counts[QString::fromStdString(stem_from_path(in_dir.filePath(entry).toStdString()))] += 1;
    }

    QMap<QString, PageExportRecord> prior;
    for (const auto& item : load_json(out_root.filePath(kProvenanceName)).value("pages").toArray()) {
        PageExportRecord page;
        if (page_from_json(item.toObject(), out_root, &page)) prior.insert(page.entry, page);
    }
    QSet<QString> completed;
    for (const auto& item : load_json(out_root.filePath(kProgressName)).value("completed").toArray())
        completed.insert(item.toString());

    const QString edited_canon = edited_source.isEmpty() ? QString() : canon_path(edited_source);
    std::vector<PageExportRecord> pages;
    QJsonArray completed_json;
    for (const QString& entry : entries) {
        if (!is_panel_image_file(entry)) continue;
        const QString src_path = in_dir.filePath(entry);
        const QByteArray src_sha = compute_source_sha256_hex(src_path.toStdString());
        if (src_sha.isEmpty()) continue;
        const bool edited_page = edited_panels && !edited_panels->empty() && !edited_canon.isEmpty() &&
                                 canon_path(src_path) == edited_canon;
        if (!edited_page && completed.contains(entry) && prior.contains(entry) &&
            prior[entry].source_sha == src_sha) {
            pages.push_back(prior[entry]);
            res.panels_exported += static_cast<int>(prior[entry].panels.size());
            ++res.pages_processed;
            completed_json.append(entry);
            continue;
        }

        const QImage img(src_path);
        if (img.isNull()) continue;
        const std::string stem = stem_from_path(src_path.toStdString());
        const QString stem_q = QString::fromStdString(stem);
        QString page_dir = stem_q;
        if (stem_counts[stem_q] > 1) {
            page_dir = entry;
            page_dir.replace('.', '_');
        }
        const auto panels =
            edited_page ? *edited_panels : detect_comic_panels(img, stem, params);
        PageExportRecord page{entry, src_path, page_dir, src_sha, {}};
        out_root.mkpath(page_dir);
        for (const auto& panel : panels) {
            const QImage crop = crop_panel_polygon(img, panel.polygon);
            const QString rel = page_dir + "/" + QString::fromStdString(panel.filename);
            const QString abs = out_root.filePath(rel);
            if (crop.isNull() || !crop.save(abs, "PNG")) continue;
            const QByteArray crop_sha = compute_source_sha256_hex(abs.toStdString());
            if (crop_sha.isEmpty()) continue;
            page.panels.emplace_back(src_path.toStdString(), rel.toStdString(), crop_sha, panel);
            ++res.panels_exported;
        }
        if (page.panels.empty()) continue;
        pages.push_back(std::move(page));
        ++res.pages_processed;
        completed_json.append(entry);
        write_json(out_root.filePath(kProgressName), QJsonObject{{"completed", completed_json}});
    }

    std::vector<PanelRecord> records;
    QJsonArray provenance_pages;
    for (const auto& page : pages) {
        records.insert(records.end(), page.panels.begin(), page.panels.end());
        provenance_pages.append(page_to_json(page));
    }
    try {
        const auto sel = build_panel_selection_manifest("auto-panels-batch", records);
        const QString mp = out_root.filePath("selection_manifest.json");
        sel.write_file(mp);
        write_json(out_root.filePath(kProvenanceName),
                   QJsonObject{{"schema", "rp.auto_panels_provenance.v1"}, {"pages", provenance_pages}});
        write_json(out_root.filePath(kProgressName), QJsonObject{{"completed", completed_json}});
        res.manifest_path = mp.toStdString();
        res.ok = true;
    } catch (const std::exception& ex) {
        res.error = ex.what();
    }
    return res;
}

}  // namespace

BatchPanelExportResult export_batch_panel_folder(const std::string& folder_path, const std::string& out_dir,
                                                 const AutoPanelParams& params) {
    return export_batch_panel_folder_impl(folder_path, out_dir, params, {}, nullptr);
}

void ImageCutterPanel::apply_panel_vertex_edit(int panel_index, int vertex_index, const QPoint& img_pos) {
    // Only mutate the edited panel; untouched siblings never re-run detection (#594).
    if (panel_index < 0 || static_cast<size_t>(panel_index) >= detected_panels_.size()) return;
    auto& poly = detected_panels_[static_cast<size_t>(panel_index)].polygon;
    if (vertex_index < 0 || vertex_index >= poly.size()) return;
    poly[vertex_index] = img_pos;
    emit config_changed();
}

BatchPanelExportResult ImageCutterPanel::export_batch_folder(const QString& folder_path,
                                                             const QString& out_dir) {
    AutoPanelParams params;
    params.order = parse_reading_order(config_.reading_order);
    const std::vector<DetectedPanel>* edited = detected_panels_.empty() ? nullptr : &detected_panels_;
    const auto res = export_batch_panel_folder_impl(folder_path.toStdString(), out_dir.toStdString(), params,
                                                    QString::fromStdString(config_.source_path), edited);
    if (res.ok) {
        summary_label_->setText(
            QStringLiteral("Batch Auto Panels: %1 page(s), %2 panel(s) → %3")
                .arg(res.pages_processed)
                .arg(res.panels_exported)
                .arg(QString::fromStdString(res.manifest_path)));
        emit status_message(summary_label_->text());
    } else {
        summary_label_->setText(QStringLiteral("Batch export failed: %1").arg(QString::fromStdString(res.error)));
        emit status_message(summary_label_->text());
    }
    return res;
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
