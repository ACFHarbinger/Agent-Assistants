#include "screens/extract/export/export_panel.hpp"
#include "screens/extract/export/frame_picker_dialog.hpp"
#include "screens/extract/folder/folder_media_grid.hpp"
#include "screens/extract/gallery/gallery_panel.hpp"
#include "screens/extract/gallery/gallery_thumb_loader.hpp"
#include "screens/extract/gallery/lightbox_dialog.hpp"
#include "screens/extract/image_cutter/image_cutter_panel.hpp"
#include "screens/extract/options/options_panel.hpp"
#include "screens/extract/queue/queue_panel.hpp"
#include "screens/extract/recents/recents_panel.hpp"

#include <QApplication>
#include <QCoreApplication>
#include <QElapsedTimer>
#include <QEventLoop>
#include <QImage>
#include <QKeyEvent>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QPixmap>
#include <cassert>
#include <filesystem>
#include <fstream>
#include "support/isolated_settings.hpp"
#include "support/stall_meter.hpp"

using namespace rp::dashboard::extract;

int main(int argc, char** argv) {
  rp::dashboard::test::IsolatedSettings isolated_settings;
    qputenv("QT_QPA_PLATFORM", "offscreen");
    QApplication app(argc, argv);

    ExtractOptionsPanel options_panel;
    ExtractExportPanel export_panel;
    ExtractQueuePanel queue_panel;
    ExtractRecentsPanel recents_panel;
    ExtractGalleryPanel gallery_panel;
    LightboxDialog lightbox;
    FolderMediaGridWidget folder_grid;
    ImageCutterPanel image_cutter;

    ExtractSettings settings;
    settings.gif_colors = 64;
    settings.thumb_size = 192;
    options_panel.set_settings(settings);
    export_panel.set_settings(settings);
    gallery_panel.set_thumbnail_size(settings.thumb_size);
    assert(gallery_panel.thumbnail_size() == 192);

    // Frame filename prefix/suffix live update and preview smoke
    {
        auto* prefix_edit = options_panel.findChild<QLineEdit*>("extractFramePrefixEdit");
        auto* suffix_edit = options_panel.findChild<QLineEdit*>("extractFrameSuffixEdit");
        auto* preview_label = options_panel.findChild<QLabel*>("extractFrameNamePreviewLabel");
        assert(prefix_edit && suffix_edit && preview_label);
        assert(preview_label->text() == "frame_000001.png");

        ExtractSettings applied;
        int applied_count = 0;
        QObject::connect(&options_panel, &ExtractOptionsPanel::settings_applied,
                         [&](const ExtractSettings& s) {
                             applied = s;
                             ++applied_count;
                         });
        prefix_edit->setText("s01");
        assert(applied_count == 1);
        assert(applied.frame_prefix == "s01");
        assert(options_panel.settings().frame_prefix == "s01");
        assert(preview_label->text() == "s01_frame_000001.png");

        suffix_edit->setText("clean");
        assert(applied_count == 2);
        assert(applied.frame_suffix == "clean");
        assert(preview_label->text() == "s01_frame_000001_clean.png");
    }

    // Queue execution mode smoke (row 85)
    queue_panel.set_execution_mode(QueueExecutionMode::Parallel, 3);
    assert(queue_panel.model().execution_mode() == QueueExecutionMode::Parallel);
    assert(queue_panel.model().parallel_workers() == 3);

    // Gallery compare signal smoke (row 108)
    std::vector<GalleryItem> items = {
        {"0", 0, "frame_01.png", "/tmp/frame_01.png", "", "", 1000, "v0", "image", 123, 1.0, ""},
        {"1", 1, "frame_02.png", "/tmp/frame_02.png", "", "", 2000, "v0", "image", 456, 2.0, ""},
    };
    gallery_panel.set_items(items, "run-smoke");
    assert(gallery_panel.visible_items().size() == 2);
    QString cmp_a, cmp_b;
    QObject::connect(&gallery_panel, &ExtractGalleryPanel::compare_selected_requested,
                     [&](const QString& a, const QString& b) { cmp_a = a; cmp_b = b; });
    gallery_panel.select_indices({0, 1});
    gallery_panel.trigger_compare_selected();
    assert(cmp_a == "/tmp/frame_01.png" && cmp_b == "/tmp/frame_02.png");
    gallery_panel.select_indices({0});
    gallery_panel.setFocus();
    QKeyEvent keep(QEvent::KeyPress, Qt::Key_K, Qt::NoModifier);
    gallery_panel.apply_triage_key(&keep);
    assert(gallery_panel.triage().mark_of("0") == rp::dashboard::TriageMark::Keep);
    QKeyEvent hide(QEvent::KeyPress, Qt::Key_H, Qt::NoModifier);
    gallery_panel.apply_triage_key(&hide);
    assert(gallery_panel.visible_items().size() == 1);
    assert(gallery_panel.triage().hidden_ledger().size() == 1);
    QKeyEvent undo(QEvent::KeyPress, Qt::Key_Z, Qt::NoModifier);
    gallery_panel.apply_triage_key(&undo);
    assert(gallery_panel.visible_items().size() == 2);
    items[0].shot_id = "shot-a";
    items[1].shot_id = "shot-b";
    gallery_panel.set_items(items, "run-smoke");
    assert(gallery_panel.triage().focused_id() == "0");
    QKeyEvent next_shot(QEvent::KeyPress, Qt::Key_BracketRight, Qt::NoModifier);
    gallery_panel.apply_triage_key(&next_shot);
    assert(gallery_panel.triage().focused_id() == "1");
    QKeyEvent prev_shot(QEvent::KeyPress, Qt::Key_BracketLeft, Qt::NoModifier);
    gallery_panel.apply_triage_key(&prev_shot);
    assert(gallery_panel.triage().focused_id() == "0");

    lightbox.open_items(items, 0);
    assert(lightbox.state().total_count == 2);
    // Image-Toolkit preview is a non-modal Window; Esc exits fullscreen first.
    assert(lightbox.is_independent_window());
    {
      QKeyEvent f_press(QEvent::KeyPress, Qt::Key_F, Qt::NoModifier);
      QCoreApplication::sendEvent(&lightbox, &f_press);
      assert(lightbox.state().fullscreen);
      QKeyEvent esc_press(QEvent::KeyPress, Qt::Key_Escape, Qt::NoModifier);
      QCoreApplication::sendEvent(&lightbox, &esc_press);
      assert(!lightbox.state().fullscreen);
    }

    // Gallery thumbs and the lightbox decode off the GUI thread. A 1920x1080
    // PNG must not be fully decoded while set_items / open_items returns.
    {
        namespace fs = std::filesystem;
        const fs::path thumb_tmp = fs::temp_directory_path() /
            ("rp_extract_gallery_thumb_smoke_" + std::to_string(QCoreApplication::applicationPid()));
        std::error_code thumb_ec;
        fs::remove_all(thumb_tmp, thumb_ec);
        fs::create_directories(thumb_tmp);
        std::vector<GalleryItem> framed;
        for (int i = 0; i < 4; ++i) {
            const fs::path png = thumb_tmp / ("frame_0" + std::to_string(i) + ".png");
            QImage frame(1920, 1080, QImage::Format_RGB32);
            frame.fill(qRgb(20 * i, 80, 160));
            assert(frame.save(QString::fromStdString(png.string()), "PNG"));
            framed.push_back({std::to_string(i), i, png.filename().string(), png.string(), "", "",
                              1000 * i, "v0", "image", 123, 1.0, ""});
        }
        gallery_panel.set_items(framed, "run-thumb-smoke");
        auto* grid = gallery_panel.findChild<QListWidget*>();
        assert(grid && grid->count() == 4);
        const QList<QSize> placeholder_sizes = grid->item(0)->icon().availableSizes();
        assert(!placeholder_sizes.isEmpty());
        assert(placeholder_sizes.front().width() == placeholder_sizes.front().height());

        QElapsedTimer wait;
        wait.start();
        bool thumb_ready = false;
        while (wait.elapsed() < 5000) {
            QCoreApplication::processEvents(QEventLoop::AllEvents, 20);
            const QList<QSize> sizes = grid->item(0)->icon().availableSizes();
            if (!sizes.isEmpty() && sizes.front().width() != sizes.front().height()) {
                thumb_ready = true;
                break;
            }
        }
        assert(thumb_ready);

        LightboxDialog decoded;
        decoded.open_items(framed, 0);
        wait.restart();
        bool lightbox_ready = false;
        while (wait.elapsed() < 5000) {
            QCoreApplication::processEvents(QEventLoop::AllEvents, 20);
            for (auto* label : decoded.findChildren<QLabel*>()) {
                const QPixmap pm = label->pixmap();
                if (!pm.isNull() && pm.width() > 0) {
                    lightbox_ready = true;
                    break;
                }
            }
            if (lightbox_ready) break;
        }
        assert(lightbox_ready);

        // Destroying a loader or lightbox while a decode is in flight must not
        // crash when the queued delivery later runs.
        {
            auto* loader = new GalleryThumbLoader;
            loader->set_size(160);
            loader->request(QString::fromStdString(framed.front().path));
            delete loader;
            QElapsedTimer drain;
            drain.start();
            while (drain.elapsed() < 250) {
                QCoreApplication::processEvents(QEventLoop::AllEvents, 20);
            }
        }
        {
            auto* dying = new LightboxDialog;
            dying->open_items(framed, 0);
            delete dying;
            QElapsedTimer drain;
            drain.start();
            while (drain.elapsed() < 250) {
                QCoreApplication::processEvents(QEventLoop::AllEvents, 20);
            }
        }
        fs::remove_all(thumb_tmp, thumb_ec);
    }

    // Frame picker dialog smoke (row 60)
    FramePickerDialog picker("", 10000, 24.0, 2000);
    assert(picker.selected_frame_index() == 48);
    picker.set_frame_index(72);
    assert(picker.selected_time_ms() == 3000);

    // FolderMediaGridWidget filter, extracted-only toggle, and thumbnail size smoke (Lane 31)
    {
        namespace fs = std::filesystem;
        const fs::path ftmp = fs::temp_directory_path() /
            ("rp_extract_folder_grid_smoke_" + std::to_string(QCoreApplication::applicationPid()));
        fs::remove_all(ftmp);
        fs::create_directories(ftmp / "videos");
        fs::create_directories(ftmp / "out" / "ep02");
        fs::create_directories(ftmp / "thumbs");
        {
            std::ofstream(ftmp / "videos" / "ep01.mp4") << "v1";
            std::ofstream(ftmp / "videos" / "ep02.mp4") << "v2";
            std::ofstream(ftmp / "videos" / "bonus_clip.mp4") << "v3";
            std::ofstream(ftmp / "out" / "ep02" / "f001.png") << "img";
        }
        folder_grid.set_folder((ftmp / "videos").string(), (ftmp / "out").string(),
                               (ftmp / "thumbs").string());
        assert(folder_grid.video_count() == 3);
        assert(folder_grid.visible_video_count() == 3);
        folder_grid.set_filter_text("ep");
        assert(folder_grid.visible_video_count() == 2);
        folder_grid.set_extracted_only(true);
        assert(folder_grid.visible_video_count() == 1);
        folder_grid.set_extracted_only(false);
        folder_grid.set_filter_text("");
        assert(folder_grid.visible_video_count() == 3);
        folder_grid.set_thumbnail_width(160);
        assert(folder_grid.thumbnail_width() == 160);
        folder_grid.set_active_video_path(
            QString::fromStdString((ftmp / "videos" / "ep01.mp4").string()));
        folder_grid.clear_folder();
        QCoreApplication::processEvents();
        std::error_code ec;
        fs::remove_all(ftmp, ec);
        if (ec) {
            QCoreApplication::processEvents();
            fs::remove_all(ftmp, ec);
        }
    }

    // Image sheet cutter smoke (row 115)
    namespace fs = std::filesystem;
    const fs::path tmp = fs::temp_directory_path() /
        ("rp_extract_gui_smoke_sheet_" + std::to_string(QCoreApplication::applicationPid()));
    std::error_code sheet_ec;
    fs::remove_all(tmp, sheet_ec);
    fs::create_directories(tmp);
    const fs::path sheet_png = tmp / "sprite_sheet.png";
    QImage sheet(200, 100, QImage::Format_RGBA8888);
    sheet.fill(Qt::blue);
    assert(sheet.save(QString::fromStdString(sheet_png.string()), "PNG"));
    ImageCutterConfig ic;
    ic.source_path = sheet_png.string();
    ic.out_dir = (tmp / "out").string();
    ic.arrangement = SheetArrangement::Horizontal;
    ic.frame_w = 100;
    ic.frame_h = 100;
    image_cutter.set_config(ic);
    rp::dashboard::test::StallMeter meter;
    assert(meter.pump_until([&] { return image_cutter.planned_rect_count() == 2; }));
    fs::remove_all(tmp, sheet_ec);

    return 0;
}
