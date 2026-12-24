#include "core/selection_manifest.hpp"
#include "screens/extract/image_cutter/auto_panels.hpp"
#include "screens/extract/image_cutter/image_cutter_panel.hpp"
#include "support/isolated_settings.hpp"

#include <QApplication>
#include <QDir>
#include <QImage>
#include <QPainter>
#include <QTemporaryDir>

#include <cassert>
#include <iostream>

using namespace rp::dashboard::extract;

static QImage make_grid_page() {
    QImage img(320, 320, QImage::Format_ARGB32);
    img.fill(Qt::white);
    QPainter p(&img);
    p.fillRect(QRect(20, 20, 120, 120), QColor(30, 60, 120));   // top-left
    p.fillRect(QRect(180, 20, 120, 120), QColor(120, 30, 60));  // top-right
    p.fillRect(QRect(20, 180, 120, 120), QColor(30, 120, 60));  // bottom-left
    p.fillRect(QRect(180, 180, 120, 120), QColor(90, 90, 30));  // bottom-right
    return img;
}

static QImage make_slanted_page() {
    QImage img(320, 320, QImage::Format_ARGB32);
    img.fill(Qt::white);
    QPainter p(&img);
    p.setRenderHint(QPainter::Antialiasing, false);
    // Dark comic region with a clean 12-degree diagonal white gutter across it.
    p.fillRect(QRect(20, 20, 280, 280), QColor(20, 25, 35));
    QPen gutter(Qt::white, 16);
    p.setPen(gutter);
    p.drawLine(QPoint(0, 190), QPoint(320, 122));
    return img;
}

int main(int argc, char* argv[]) {
    rp::dashboard::test::IsolatedSettings isolated_settings;
    QApplication app(argc, argv);

    // 1. Standard 2x2 page: LTR vs RTL reading order.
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

    // 2. Slanted-gutter page splits into >= 2 non-rectangular polygons.
    const QImage slanted = make_slanted_page();
    const auto sp = detect_comic_panels(slanted, "slant", ltr_params);
    assert(sp.size() >= 2);
    bool found_slant_edge = false;
    for (const auto& panel : sp) {
        const auto& poly = panel.polygon;
        for (int i = 0; i < poly.size(); ++i) {
            const QPoint a = poly[i];
            const QPoint b = poly[(i + 1) % poly.size()];
            if (std::abs(a.x() - b.x()) > 10 && std::abs(a.y() - b.y()) > 10) {
                found_slant_edge = true;
            }
        }
    }
    assert(found_slant_edge);

    // 3. Vertex-drag isolation: editing panel 0 NEVER mutates sibling panel 1.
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
    assert(panel.detected_panels().size() == 4);
    const QPolygon sibling_before = panel.detected_panels()[1].polygon;
    const QPoint edited_pt(12, 14);
    panel.overlay_canvas()->move_panel_vertex(0, 0, edited_pt);
    assert(panel.detected_panels()[0].polygon[0] == edited_pt);
    assert(panel.detected_panels()[1].polygon == sibling_before);

    // 4. Non-destructive Batch Folder export writes polygons + source SHA-256 into SelectionManifest.
    const auto res = panel.export_batch_folder(in_dir, out_dir);
    assert(res.ok);
    assert(res.pages_processed == 1);
    assert(res.panels_exported == 4);
    assert(compute_source_sha256_hex(page_path.toStdString()) == orig_sha);

    const auto manifest = selection::Selection::read_file(QString::fromStdString(res.manifest_path));
    assert(manifest.members().size() == 4);
    for (const auto& m : manifest.members()) {
        assert(m.sha256 == orig_sha);
        assert(m.polygon.size() >= 3);
    }

    std::cout << "auto_panels_test: ALL PASSED\n";
    return 0;
}
