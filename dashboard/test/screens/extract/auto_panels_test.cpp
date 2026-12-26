#include "core/selection_manifest.hpp"
#include "screens/extract/image_cutter/auto_panels.hpp"
#include "screens/extract/image_cutter/image_cutter_panel.hpp"
#include "support/isolated_settings.hpp"
#include "support/stall_meter.hpp"

#include <QApplication>
#include <QCheckBox>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QImage>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QPainter>
#include <QTemporaryDir>

#include <unistd.h>

#include <cassert>
#include <iostream>

using namespace rp::dashboard::extract;

static QImage make_grid_page() {
    QImage img(320, 320, QImage::Format_ARGB32);
    img.fill(Qt::white);
    QPainter p(&img);
    p.fillRect(QRect(20, 20, 120, 120), QColor(30, 60, 120));
    p.fillRect(QRect(180, 20, 120, 120), QColor(120, 30, 60));
    p.fillRect(QRect(20, 180, 120, 120), QColor(30, 120, 60));
    p.fillRect(QRect(180, 180, 120, 120), QColor(90, 90, 30));
    return img;
}

static QImage make_slanted_page() {
    QImage img(320, 320, QImage::Format_ARGB32);
    img.fill(Qt::white);
    QPainter p(&img);
    p.setRenderHint(QPainter::Antialiasing, false);
    p.fillRect(QRect(20, 20, 280, 280), QColor(20, 25, 35));
    QPen gutter(Qt::white, 16);
    p.setPen(gutter);
    p.drawLine(QPoint(0, 190), QPoint(320, 122));
    return img;
}

static QImage make_rtl_spread() {
    QImage img(640, 320, QImage::Format_ARGB32);
    img.fill(Qt::white);
    QPainter p(&img);
    p.fillRect(QRect(20, 20, 120, 120), QColor(30, 60, 120));
    p.fillRect(QRect(180, 20, 120, 120), QColor(120, 30, 60));
    p.fillRect(QRect(20, 180, 120, 120), QColor(30, 120, 60));
    p.fillRect(QRect(180, 180, 120, 120), QColor(90, 90, 30));
    p.fillRect(QRect(340, 20, 120, 120), QColor(40, 40, 140));
    p.fillRect(QRect(500, 20, 120, 120), QColor(140, 40, 40));
    p.fillRect(QRect(340, 180, 120, 120), QColor(40, 140, 40));
    p.fillRect(QRect(500, 180, 120, 120), QColor(80, 80, 40));
    return img;
}

static QImage make_balloon_page() {
    QImage img(320, 320, QImage::Format_ARGB32);
    img.fill(Qt::white);
    QPainter p(&img);
    p.fillRect(QRect(40, 40, 240, 240), QColor(25, 30, 45));
    p.setBrush(Qt::white);
    p.setPen(Qt::NoPen);
    p.drawEllipse(QRect(170, 70, 90, 60));
    return img;
}

static QJsonObject read_json(const QString& path) {
    QFile f(path);
    assert(f.open(QIODevice::ReadOnly));
    return QJsonDocument::fromJson(f.readAll()).object();
}

static bool polygon_has_point(const QList<QPoint>& poly, const QPoint& pt) {
    for (const QPoint& p : poly) {
        if (p == pt) return true;
    }
    return false;
}

int main(int argc, char* argv[]) {
    rp::dashboard::test::IsolatedSettings isolated_settings;
    QApplication app(argc, argv);

    const QImage grid = make_grid_page();
    AutoPanelParams ltr_params;
    ltr_params.order = ReadingOrder::Ltr;
    const auto ltr = detect_comic_panels(grid, "page1", ltr_params);
    assert(ltr.size() == 4);
    assert(ltr[0].polygon.boundingRect().center().x() < ltr[1].polygon.boundingRect().center().x());
    assert(ltr[0].polygon.boundingRect().center().y() < ltr[2].polygon.boundingRect().center().y());

    AutoPanelParams rtl_params;
    rtl_params.order = ReadingOrder::Rtl;
    const auto rtl = detect_comic_panels(grid, "page1", rtl_params);
    assert(rtl.size() == 4);
    assert(rtl[0].polygon.boundingRect().center().x() > rtl[1].polygon.boundingRect().center().x());
    assert(rtl[0].filename == "page1_p001.png");

    const QImage slanted = make_slanted_page();
    const auto sp = detect_comic_panels(slanted, "slant", ltr_params);
    assert(sp.size() >= 2);
    bool found_slant_edge = false;
    for (const auto& panel : sp) {
        const auto& poly = panel.polygon;
        for (int i = 0; i < poly.size(); ++i) {
            const QPoint a = poly[i];
            const QPoint b = poly[(i + 1) % poly.size()];
            if (std::abs(a.x() - b.x()) > 10 && std::abs(a.y() - b.y()) > 10) found_slant_edge = true;
        }
    }
    assert(found_slant_edge);

    QTemporaryDir tmp;
    assert(tmp.isValid());
    const QString in_dir = tmp.filePath("pages");
    const QString out_dir = tmp.filePath("panels_out");
    QDir().mkpath(in_dir);
    const QString page_path = in_dir + "/001_grid.png";
    assert(grid.save(page_path, "PNG"));
    const QByteArray orig_sha = compute_source_sha256_hex(page_path.toStdString());

    ImageCutterPanel panel;
    ImageCutterConfig cfg;
    cfg.arrangement = SheetArrangement::AutoPanels;
    cfg.reading_order = "rtl";
    cfg.source_path = page_path.toStdString();
    cfg.out_dir = out_dir.toStdString();
    panel.set_config(cfg);
    rp::dashboard::test::StallMeter meter;
    assert(meter.pump_until([&] { return !panel.detected_panels().empty(); }));
    assert(panel.detected_panels().size() == 4);
    const QPolygon sibling_before = panel.detected_panels()[1].polygon;
    const QPoint edited_pt(12, 14);
    panel.overlay_canvas()->move_panel_vertex(0, 0, edited_pt);
    assert(panel.detected_panels()[0].polygon[0] == edited_pt);
    assert(panel.detected_panels()[1].polygon == sibling_before);

    // A setting that has nothing to do with the panels keeps the edit.
    panel.findChild<QCheckBox*>()->toggle();
    assert(panel.detected_panels()[0].polygon[0] == edited_pt);

    BatchPanelExportResult res;
    bool exported = false;
    QObject::connect(&panel, &ImageCutterPanel::batch_finished, [&](const BatchPanelExportResult& result) {
        res = result;
        exported = true;
    });
    panel.export_batch_folder(in_dir, out_dir);
    assert(panel.is_running());
    assert(meter.pump_until([&] { return exported; }));
    assert(!panel.is_running());
    assert(res.ok);
    assert(res.pages_processed == 1);
    assert(res.panels_exported == 4);
    assert(compute_source_sha256_hex(page_path.toStdString()) == orig_sha);

    const auto manifest = selection::Selection::read_file(QString::fromStdString(res.manifest_path));
    assert(manifest.members().size() == 4);
    manifest.verify(QDir(out_dir));
    bool saw_edit = false;
    const QDir out_root(out_dir);
    for (const auto& m : manifest.members()) {
        const QByteArray crop_sha = compute_source_sha256_hex(out_root.filePath(m.path).toStdString());
        assert(!crop_sha.isEmpty());
        assert(m.sha256 == crop_sha);
        assert(m.sha256 != orig_sha);
        assert(m.polygon.size() >= 3);
        if (polygon_has_point(m.polygon, edited_pt)) saw_edit = true;
    }
    assert(saw_edit);

    const QJsonObject provenance = read_json(out_root.filePath("panel_provenance.json"));
    assert(provenance.value("schema").toString() == "rp.auto_panels_provenance.v1");
    const QJsonArray pages = provenance.value("pages").toArray();
    assert(pages.size() == 1);
    assert(pages[0].toObject().value("source_sha256").toString().toLatin1() == orig_sha);
    const QJsonObject first_panel = pages[0].toObject().value("panels").toArray()[0].toObject();
    assert(first_panel.value("transform").toObject().contains("bbox_x"));
    assert(first_panel.value("crop_sha256").toString().toLatin1() != orig_sha);

    // Page replay fixture: same-stem files, RTL spread, diagonal panel, overlapping balloon.
    QTemporaryDir replay;
    assert(replay.isValid());
    const QString replay_in = replay.filePath("pages");
    const QString replay_out = replay.filePath("out");
    QDir().mkpath(replay_in);
    assert(grid.save(replay_in + "/page.png", "PNG"));
    QImage other = make_grid_page();
    QPainter op(&other);
    op.fillRect(QRect(20, 20, 120, 120), QColor(200, 40, 40));
    op.end();
    assert(other.save(replay_in + "/page.bmp", "BMP"));
    assert(make_rtl_spread().save(replay_in + "/spread.png", "PNG"));
    assert(slanted.save(replay_in + "/diag.png", "PNG"));
    assert(make_balloon_page().save(replay_in + "/balloon.png", "PNG"));

    const auto replay_res = export_batch_panel_folder(replay_in.toStdString(), replay_out.toStdString(), rtl_params);
    assert(replay_res.ok);
    assert(replay_res.pages_processed == 5);
    const QDir replay_root(replay_out);
    assert(replay_root.exists("page_png"));
    assert(replay_root.exists("page_bmp"));
    const auto replay_manifest = selection::Selection::read_file(QString::fromStdString(replay_res.manifest_path));
    replay_manifest.verify(replay_root);
    for (const auto& m : replay_manifest.members()) {
        assert(m.sha256 == compute_source_sha256_hex(replay_root.filePath(m.path).toStdString()));
    }

    const auto spread_panels = detect_comic_panels(make_rtl_spread(), "spread", rtl_params);
    assert(spread_panels.size() >= 4);
    assert(spread_panels[0].polygon.boundingRect().center().x() > 320);

    const auto balloon_panels = detect_comic_panels(make_balloon_page(), "balloon", ltr_params);
    assert(balloon_panels.size() == 1);
    const QImage balloon_crop = crop_panel_polygon(make_balloon_page(), balloon_panels[0].polygon);
    bool saw_balloon = false;
    for (int y = 0; y < balloon_crop.height() && !saw_balloon; ++y) {
        for (int x = 0; x < balloon_crop.width(); ++x) {
            const QRgb px = balloon_crop.pixel(x, y);
            if (qAlpha(px) > 0 && qRed(px) > 240 && qGreen(px) > 240 && qBlue(px) > 240) {
                saw_balloon = true;
                break;
            }
        }
    }
    assert(saw_balloon);

    // Interrupt/resume: keep page.png, drop the rest of a completed run, then export again.
    const QByteArray kept_sha =
        compute_source_sha256_hex(replay_root.filePath("page_png/page_p001.png").toStdString());
    assert(!kept_sha.isEmpty());
    QFile::remove(replay_root.filePath("selection_manifest.json"));
    QDir(replay_root.filePath("spread")).removeRecursively();
    QJsonObject progress = read_json(replay_root.filePath("auto_panels_progress.json"));
    progress.insert("completed", QJsonArray{QStringLiteral("page.png")});
    QFile pf(replay_root.filePath("auto_panels_progress.json"));
    assert(pf.open(QIODevice::WriteOnly | QIODevice::Truncate));
    pf.write(QJsonDocument(progress).toJson(QJsonDocument::Compact));
    pf.close();
    QJsonObject prov = read_json(replay_root.filePath("panel_provenance.json"));
    QJsonArray kept_pages;
    for (const auto& item : prov.value("pages").toArray()) {
        if (item.toObject().value("entry").toString() == "page.png") kept_pages.append(item);
    }
    prov.insert("pages", kept_pages);
    QFile vf(replay_root.filePath("panel_provenance.json"));
    assert(vf.open(QIODevice::WriteOnly | QIODevice::Truncate));
    vf.write(QJsonDocument(prov).toJson(QJsonDocument::Compact));
    vf.close();

    const auto resume_res = export_batch_panel_folder(replay_in.toStdString(), replay_out.toStdString(), rtl_params);
    assert(resume_res.ok);
    assert(resume_res.pages_processed == 5);
    assert(compute_source_sha256_hex(replay_root.filePath("page_png/page_p001.png").toStdString()) == kept_sha);
    assert(replay_root.exists("spread"));
    selection::Selection::read_file(QString::fromStdString(resume_res.manifest_path)).verify(replay_root);

    // Stopping early records the finished pages and writes no manifest; the next run continues.
    const QString stop_out = replay.filePath("stopped");
    const QDir stop_root(stop_out);
    const auto stop_after = [&](int pages) {
        return export_batch_panel_folder(replay_in.toStdString(), stop_out.toStdString(), rtl_params, {},
                                         [pages](int done, int total) {
                                             assert(total == 5);
                                             return done < pages;
                                         });
    };
    const auto recorded = [&](const char* file, const char* key) {
        return read_json(stop_root.filePath(file)).value(key).toArray().size();
    };
    const auto stopped = stop_after(2);
    assert(stopped.cancelled && !stopped.ok && stopped.error.empty());
    assert(stopped.pages_processed == 2);
    assert(!stop_root.exists("selection_manifest.json"));
    assert(recorded("panel_provenance.json", "pages") == 2);
    assert(recorded("auto_panels_progress.json", "completed") == 2);
    // Stopping again, before those two pages or between them, does not forget them.
    assert(stop_after(0).cancelled);
    assert(stop_after(1).cancelled);
    assert(recorded("panel_provenance.json", "pages") == 2);
    assert(recorded("auto_panels_progress.json", "completed") == 2);
    const QFileInfo first_crop(stop_root.filePath("balloon/balloon_p001.png"));
    assert(first_crop.exists());
    const auto written = first_crop.lastModified();
    const auto continued = stop_after(5);
    assert(continued.ok && !continued.cancelled && continued.pages_processed == 5);
    assert(QFileInfo(first_crop.filePath()).lastModified() == written);  // not cut again
    selection::Selection::read_file(QString::fromStdString(continued.manifest_path)).verify(stop_root);

    // Stopping while a page is cut again leaves no manifest that still describes the old crops.
    EditedPage edited;
    edited.source_path = QDir(replay_in).filePath("balloon.png").toStdString();
    edited.panels = {DetectedPanel{1, QPolygon(QRect(30, 30, 90, 90), true), "balloon_p001.png"}};
    const auto recut = export_batch_panel_folder(replay_in.toStdString(), stop_out.toStdString(), rtl_params, {edited},
                                                 [](int done, int) { return done < 1; });
    assert(recut.cancelled && recut.pages_processed == 1);
    assert(!stop_root.exists("selection_manifest.json"));
    assert(stop_after(5).ok);

    // A page finished in one reading order is cut again for the other, so one export never mixes them.
    const auto first_x = [&] {
        for (const auto& page : read_json(stop_root.filePath("panel_provenance.json")).value("pages").toArray())
            if (page.toObject().value("entry").toString() == "page.png")
                return page.toObject().value("panels").toArray().at(0).toObject()
                    .value("transform").toObject().value("bbox_x").toInt();
        return -1;
    };
    const int rtl_x = first_x();
    assert(export_batch_panel_folder(replay_in.toStdString(), stop_out.toStdString(), ltr_params).ok);
    assert(first_x() >= 0 && first_x() < rtl_x);

    // Corners the user moved survive that when the page is no longer the open one.
    const auto panels_in = [&](const QDir& root) {
        std::vector<QPolygon> polygons;
        for (const auto& page : read_json(root.filePath("panel_provenance.json")).value("pages").toArray()) {
            if (page.toObject().value("entry").toString() != "page.png") continue;
            for (const auto& panel : page.toObject().value("panels").toArray()) {
                QPolygon polygon;
                for (const auto& point : panel.toObject().value("polygon").toArray())
                    polygon << QPoint(point.toArray().at(0).toInt(), point.toArray().at(1).toInt());
                polygons.push_back(polygon);
            }
        }
        return polygons;
    };
    const auto page_panels = [&] { return panels_in(stop_root); };
    EditedPage moved;
    moved.source_path = QDir(replay_in).filePath("page.png").toStdString();
    moved.panels = detect_comic_panels(make_grid_page(), "page", ltr_params);
    moved.panels[0].polygon[0] += QPoint(7, 5);
    const QPolygon moved_panel = moved.panels[0].polygon;
    assert(export_batch_panel_folder(replay_in.toStdString(), stop_out.toStdString(), ltr_params, {moved}).ok);
    assert(page_panels().size() == 4 && page_panels()[0] == moved_panel);
    const auto reordered =
        export_batch_panel_folder(replay_in.toStdString(), stop_out.toStdString(), rtl_params);
    assert(reordered.ok);
    assert(page_panels().size() == 4 && page_panels()[1] == moved_panel);
    selection::Selection::read_file(QString::fromStdString(reordered.manifest_path)).verify(stop_root);

    // A crop that cannot be written stops the export, and nothing that was finished is lost.
    const QFileInfo locked(stop_root.filePath("page_png"));
    const auto writable = locked.permissions();
    assert(QFile::setPermissions(locked.filePath(), QFile::ReadOwner | QFile::ExeOwner));
    const auto refused = export_batch_panel_folder(replay_in.toStdString(), stop_out.toStdString(), ltr_params);
    assert(QFile::setPermissions(locked.filePath(), writable));
    if (::geteuid() != 0) {  // root can write anywhere
        assert(!refused.ok && !refused.cancelled && !refused.error.empty());
        assert(recorded("auto_panels_progress.json", "completed") == 5);
    }
    // The same goes for a run that is killed: what is on disk after each page is enough to continue.
    const auto all_recorded = [&](int done, int) {
        for (const char* name : {"panel_provenance.json", "auto_panels_progress.json"}) {
            const auto seen = read_json(stop_root.filePath(name));
            assert(seen.value(QLatin1String(name[0] == 'p' ? "pages" : "completed")).toArray().size() == 5);
        }
        return done < 5;
    };
    assert(export_batch_panel_folder(replay_in.toStdString(), stop_out.toStdString(), rtl_params, {}, all_recorded).ok);
    assert(export_batch_panel_folder(replay_in.toStdString(), stop_out.toStdString(), ltr_params, {}, all_recorded).ok);
    assert(page_panels().size() == 4 && page_panels()[0] == moved_panel);

    // An empty folder chosen by mistake is refused and leaves the earlier export alone.
    const QString empty_in = replay.filePath("empty");
    assert(QDir().mkpath(empty_in));
    const auto empty = export_batch_panel_folder(empty_in.toStdString(), stop_out.toStdString(), ltr_params, {},
                                                 [](int, int) { return true; });
    assert(!empty.ok && !empty.error.empty());
    assert(recorded("panel_provenance.json", "pages") == 5 && stop_root.exists("selection_manifest.json"));

    // A crop that was deleted is cut again from the recorded corners, not from a new search.
    const QString first_crop_of_page = stop_root.filePath("page_png/page_p001.png");
    assert(QFile::remove(first_crop_of_page));
    const auto repaired = export_batch_panel_folder(replay_in.toStdString(), stop_out.toStdString(), ltr_params);
    assert(repaired.ok && QFile::exists(first_crop_of_page));
    assert(page_panels().size() == 4 && page_panels()[0] == moved_panel);
    selection::Selection::read_file(QString::fromStdString(repaired.manifest_path)).verify(stop_root);

    // The panels a page was exported with can be asked for, in either reading order.
    const std::string grid_page = QDir(replay_in).filePath("page.png").toStdString();
    const auto as_ltr = recorded_panels(stop_out.toStdString(), grid_page, ReadingOrder::Ltr);
    assert(as_ltr.size() == 4 && as_ltr[0].polygon == moved_panel && as_ltr[0].index == 1);
    const auto as_rtl = recorded_panels(stop_out.toStdString(), grid_page, ReadingOrder::Rtl);
    assert(as_rtl.size() == 4 && as_rtl[1].polygon == moved_panel && as_rtl[1].index == 2);
    assert(recorded_panels(stop_out.toStdString(), QDir(replay_in).filePath("nowhere.png").toStdString(),
                           ReadingOrder::Ltr)
               .empty());
    assert(recorded_panels(replay.filePath("no_export").toStdString(), grid_page, ReadingOrder::Ltr).empty());
    // Nor for another image of the same name.
    const QString changed_in = replay.filePath("changed");
    assert(QDir().mkpath(changed_in) && make_slanted_page().save(QDir(changed_in).filePath("page.png")));
    assert(recorded_panels(stop_out.toStdString(), QDir(changed_in).filePath("page.png").toStdString(),
                           ReadingOrder::Ltr)
               .empty());

    // Pages of another folder exported to the same place are added, and the earlier records stay.
    const QString other_in = replay.filePath("other");
    assert(QDir().mkpath(other_in) && make_grid_page().save(QDir(other_in).filePath("extra.png")));
    const auto added = export_batch_panel_folder(other_in.toStdString(), stop_out.toStdString(), ltr_params);
    assert(added.ok && added.pages_processed == 1);
    assert(recorded("panel_provenance.json", "pages") == 6);
    assert(recorded("auto_panels_progress.json", "completed") == 6);
    assert(page_panels().size() == 4 && page_panels()[0] == moved_panel);
    const auto first_again = export_batch_panel_folder(replay_in.toStdString(), stop_out.toStdString(), ltr_params);
    assert(first_again.ok && first_again.pages_processed == 5);
    assert(recorded("panel_provenance.json", "pages") == 6 && page_panels()[0] == moved_panel);

    // A page cut on its own is recorded too, and the next batch export cuts it with those corners.
    const QString single_out = replay.filePath("single");
    assert(QDir().mkpath(single_out));
    EditedPage cut = moved;
    cut.modified = QFileInfo(QString::fromStdString(grid_page)).lastModified();
    const QImage page_image(QString::fromStdString(grid_page));
    for (const auto& panel : cut.panels)
        assert(crop_panel_polygon(page_image, panel.polygon)
                   .save(QDir(single_out).filePath(QString::fromStdString(panel.filename))));
    assert(record_cut_page(single_out.toStdString(), cut).empty());
    const auto cut_recorded = recorded_panels(single_out.toStdString(), grid_page, ReadingOrder::Ltr);
    assert(cut_recorded.size() == 4 && cut_recorded[0].polygon == moved_panel);
    assert(export_batch_panel_folder(replay_in.toStdString(), single_out.toStdString(), ltr_params).ok);
    assert(panels_in(QDir(single_out)).size() == 4 && panels_in(QDir(single_out))[0] == moved_panel);
    assert(QFile::exists(QDir(single_out).filePath("page_png/page_p001.png")));
    // Not when the image has changed since it was loaded.
    const QString stale_out = replay.filePath("stale");
    assert(QDir().mkpath(stale_out));
    for (const auto& panel : cut.panels)
        assert(QFile::copy(QDir(single_out).filePath(QString::fromStdString(panel.filename)),
                           QDir(stale_out).filePath(QString::fromStdString(panel.filename))));
    cut.modified = cut.modified.addSecs(-60);
    assert(!record_cut_page(stale_out.toStdString(), cut).empty());
    assert(recorded_panels(stale_out.toStdString(), grid_page, ReadingOrder::Ltr).empty());

    // A page cut on its own does not take the place of another folder's page of the same name.
    const QString twin_in = replay.filePath("twin");
    assert(QDir().mkpath(twin_in) && make_balloon_page().save(QDir(twin_in).filePath("page.png")));
    EditedPage twin;
    twin.source_path = QDir(twin_in).filePath("page.png").toStdString();
    twin.modified = QFileInfo(QString::fromStdString(twin.source_path)).lastModified();
    const QImage twin_image(QString::fromStdString(twin.source_path));
    twin.panels = detect_comic_panels(twin_image, "page", ltr_params);
    assert(!twin.panels.empty());
    for (const auto& panel : twin.panels)
        assert(crop_panel_polygon(twin_image, panel.polygon)
                   .save(stop_root.filePath(QString::fromStdString(panel.filename))));
    assert(!record_cut_page(stop_out.toStdString(), twin).empty());
    assert(recorded("auto_panels_progress.json", "completed") == 6);
    assert(page_panels().size() == 4 && page_panels()[0] == moved_panel);
    assert(recorded_panels(stop_out.toStdString(), twin.source_path, ReadingOrder::Ltr).empty());

    // A search nobody wants any more stops.
    int asked = 0;
    assert(detect_comic_panels(make_grid_page(), "page", {}, [&] { return ++asked > 1; }).empty());

    std::cout << "auto_panels_test: ALL PASSED\n";
    return 0;
}
