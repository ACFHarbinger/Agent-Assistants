#include "screens/stitch/workspace_screen.hpp"
#include "support/isolated_settings.hpp"

#include <QApplication>
#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QFileInfo>
#include <QImage>
#include <QKeyEvent>
#include <QLineEdit>
#include <QPushButton>
#include <QTabWidget>
#include <QTemporaryDir>
#include <QTimer>
#include <QWidget>
#include <cassert>
#include <clocale>
#include <filesystem>

using namespace rp::dashboard::stitch;

int main(int argc, char** argv) {
    rp::dashboard::test::IsolatedSettings isolated_settings;
    qputenv("QT_QPA_PLATFORM", "offscreen");
    QApplication app(argc, argv);
    std::setlocale(LC_NUMERIC, "C");

    QTemporaryDir tmp;
    assert(tmp.isValid());
    const QString folder = tmp.filePath("anon_aabbccdd");
    assert(QDir().mkpath(folder));
    for (int i = 0; i < 6; ++i) {
        QImage img(24, 16, QImage::Format_RGB32);
        img.fill(qRgb(20 * i, 40, 80));
        const QString name = QString("s01_frame_%1.png").arg(i, 6, 10, QChar('0'));
        assert(img.save(folder + "/" + name));
    }

    StitchWorkspaceWidget ws;
    assert(ws.feature_tabs()->count() == 6);
    ws.feature_tabs()->setCurrentIndex(5);
    auto* labeler = ws.pan_labeler();
    assert(labeler);
    assert(labeler->load_folder_path(folder, 0, 5));
    assert(labeler->session().frames.size() == 6);
    assert(labeler->session().folder_hash == "aabbccdd");

    labeler->setFocus();
    QKeyEvent right(QEvent::KeyPress, Qt::Key_Right, Qt::NoModifier);
    QApplication::sendEvent(labeler, &right);
    assert(labeler->session().current_idx == 1);
    QKeyEvent cut(QEvent::KeyPress, Qt::Key_C, Qt::NoModifier);
    QApplication::sendEvent(labeler, &cut);
    assert(labeler->session().cuts.size() == 1 && labeler->session().cuts[0].after_idx == 1);

    QKeyEvent left(QEvent::KeyPress, Qt::Key_A, Qt::NoModifier);
    QApplication::sendEvent(labeler, &left);
    QKeyEvent span_a(QEvent::KeyPress, Qt::Key_BracketLeft, Qt::NoModifier);
    QApplication::sendEvent(labeler, &span_a);
    QKeyEvent d1(QEvent::KeyPress, Qt::Key_D, Qt::NoModifier);
    QApplication::sendEvent(labeler, &d1);
    QApplication::sendEvent(labeler, &d1);
    QKeyEvent span_b(QEvent::KeyPress, Qt::Key_BracketRight, Qt::NoModifier);
    QApplication::sendEvent(labeler, &span_b);
    QKeyEvent vert(QEvent::KeyPress, Qt::Key_V, Qt::NoModifier);
    QApplication::sendEvent(labeler, &vert);
    assert(labeler->session().pans.empty());
    assert(labeler->session().last_warning.find("crosses") != std::string::npos);

    QKeyEvent uncut(QEvent::KeyPress, Qt::Key_C, Qt::NoModifier);
    labeler->jump_to(1);
    QApplication::sendEvent(labeler, &uncut);
    QApplication::sendEvent(labeler, &vert);
    assert(labeler->session().pans.size() == 1);
    assert(labeler->session().pans[0].axis == "vertical");
    labeler->jump_to(3);
    QApplication::sendEvent(labeler, &cut);
    assert(labeler->session().cuts.size() == 1 && labeler->session().cuts[0].after_idx == 3);

    const QString export_dir = tmp.filePath("labels");
    assert(labeler->save_to_dir(export_dir));
    const QString json_path = export_dir + "/aabbccdd.json";
    assert(QFileInfo::exists(json_path));
    QFile in(json_path);
    assert(in.open(QIODevice::ReadOnly));
    const QByteArray saved = in.readAll();
    assert(!saved.contains(tmp.path().toUtf8()));
    assert(!saved.contains("anon_aabbccdd"));
    assert(saved.contains("aabbccdd"));
    assert(saved.contains("s01_frame_000003.png"));
    assert(saved.contains("s01_frame_000004.png"));
    assert(labeler->side_by_side());
    assert(ws.findChild<QWidget*>("stitchPanoramaBar") != nullptr);

    ws.show();
    ws.feature_tabs()->setCurrentIndex(0);
    QApplication::processEvents();
    assert(!ws.findChild<QWidget*>("stitchPanoramaBar")->isHidden());
    // The labeler is wide; while another tab is open it must not push that tab's buttons out.
    const int beside_it = ws.minimumSizeHint().width();
    assert(beside_it < labeler->minimumSizeHint().width());
    ws.feature_tabs()->setCurrentIndex(5);
    QApplication::processEvents();
    assert(ws.findChild<QWidget*>("stitchPanoramaBar")->isHidden());
    assert(ws.minimumSizeHint().width() >= labeler->minimumSizeHint().width());

    const QString frames_parent = tmp.filePath("clip_512b5105");
    const QString frames_dir = frames_parent + "/frames";
    assert(QDir().mkpath(frames_dir));
    for (int i = 0; i < 3; ++i) {
        QImage img(16, 12, QImage::Format_RGB32);
        img.fill(qRgb(10 * i, 20, 30));
        assert(img.save(frames_dir + QString("/s01_frame_%1.png").arg(i, 6, 10, QChar('0'))));
    }
    assert(labeler->load_folder_path(frames_dir, 0, 2));
    assert(labeler->session().folder_hash == "512b5105");
    assert(labeler->session().frames.front().sha256.empty());

    const QString large = tmp.filePath("anon_deadbeef");
    assert(QDir().mkpath(large));
    for (int i = 0; i < 2000; ++i) {
        QImage img(8, 8, QImage::Format_RGB32);
        img.fill(qRgb(i % 255, 40, 80));
        assert(img.save(large + QString("/s01_frame_%1.png").arg(i, 6, 10, QChar('0'))));
    }
    bool ticked = false;
    QTimer::singleShot(0, [&] { ticked = true; });
    QElapsedTimer clock;
    clock.start();
    labeler->load_folder_path(large, 0, 1999);
    assert(labeler->session().frames.size() == 2000);
    assert(clock.elapsed() < 15000);
    QApplication::processEvents();
    assert(ticked);

    labeler->resize(640, 480);
    labeler->show();
    QApplication::processEvents();
    auto* film = labeler->findChild<QWidget*>("panLabelerFilmstrip");
    assert(film);
    film->resize(320, 132);
    film->repaint();
    QApplication::processEvents();
    const auto painted = labeler->filmstrip_painted_indices();
    assert(!painted.empty());
    assert(static_cast<int>(painted.size()) < 40);
    assert(painted.front() >= 0);
    assert(painted.back() < 2000);
    assert(labeler->filmstrip_decode_requests() < 80);
    assert(!labeler->filmstrip_paged());
    assert(labeler->filmstrip_page_size() == 64);

    labeler->set_filmstrip_page_size(16);
    labeler->set_filmstrip_paged(true);
    labeler->jump_to(0);
    film->repaint();
    QApplication::processEvents();
    const auto paged = labeler->filmstrip_painted_indices();
    assert(!paged.empty());
    assert(static_cast<int>(paged.size()) <= 16);
    assert(paged.front() >= 0);
    assert(paged.back() < 16);
    labeler->jump_to(20);
    film->repaint();
    QApplication::processEvents();
    const auto next_page = labeler->filmstrip_painted_indices();
    assert(!next_page.empty());
    assert(next_page.front() >= 16);
    assert(next_page.back() < 32);

    labeler->set_filmstrip_paged(false);
    assert(!labeler->filmstrip_paged());
    assert(labeler->filmstrip_page_size() == 16);

    // Multi-folder eligibility.csv triage workflow, view modes, cut gutter, undo, and typing guard.
    assert(labeler->load_folder_path(folder, 0, 5));
    const QString elig_path = tmp.filePath("eligibility.csv");
    {
        QFile f(elig_path);
        assert(f.open(QIODevice::WriteOnly));
        f.write("cut_id,folder_hash,kept_first,kept_last\r\n"
                "w4_s1,aabbccdd,0,2\r\n"
                "w4_s2,aabbccdd,3,5\r\n"
                "w4_other,ca45610c,1,4\r\n");
    }
    assert(labeler->load_suggestions_path(elig_path));
    assert(labeler->last_suggestion_report().loaded == 2);
    assert(labeler->last_suggestion_report().skipped_other_folder == 1);
    assert(labeler->feedback_text().contains("aabbccdd"));
    assert(labeler->session().suggestions.size() == 2);

    // Accept first suggestion as vertical via Shift+V, then reject second via X, then undo via Z.
    labeler->setFocus();
    QKeyEvent acc_v(QEvent::KeyPress, Qt::Key_V, Qt::ShiftModifier);
    QApplication::sendEvent(labeler, &acc_v);
    assert(labeler->session().pans.size() == 1 && labeler->session().pans[0].axis == "vertical");
    assert(labeler->session().suggestions.size() == 1);

    QKeyEvent rej_x(QEvent::KeyPress, Qt::Key_X, Qt::NoModifier);
    QApplication::sendEvent(labeler, &rej_x);
    assert(labeler->session().suggestions.empty());
    assert(labeler->can_undo());

    QKeyEvent undo_z(QEvent::KeyPress, Qt::Key_Z, Qt::NoModifier);
    QApplication::sendEvent(labeler, &undo_z);
    assert(labeler->session().suggestions.size() == 1);

    // Trim remaining suggestion with T, adjust end, commit H -> replaces suggestion.
    QKeyEvent trim_t(QEvent::KeyPress, Qt::Key_T, Qt::NoModifier);
    QApplication::sendEvent(labeler, &trim_t);
    assert(labeler->session().pan_start == 3 && labeler->session().pan_end == 5);
    QKeyEvent commit_h(QEvent::KeyPress, Qt::Key_H, Qt::NoModifier);
    QApplication::sendEvent(labeler, &commit_h);
    assert(labeler->session().suggestions.empty());
    assert(labeler->session().pans.size() == 2);

    // View modes and interactive cut gutter.
    labeler->set_view_mode(PanLabelerWidget::ViewMode::OnionSkin);
    assert(labeler->view_mode() == PanLabelerWidget::ViewMode::OnionSkin);
    assert(!labeler->side_by_side());
    labeler->set_view_mode(PanLabelerWidget::ViewMode::MotionDiff);
    assert(labeler->view_mode() == PanLabelerWidget::ViewMode::MotionDiff);
    labeler->set_view_mode(PanLabelerWidget::ViewMode::SideBySide);
    assert(labeler->side_by_side());
    auto* gutter = labeler->findChild<QPushButton*>("panLabelerCutGutter");
    assert(gutter);
    labeler->jump_to(2);
    gutter->click();
    assert(labeler->session().cuts.size() == 1 && labeler->session().cuts[0].after_idx == 2);

    // Typing inside a QLineEdit must not trigger labeler hotkeys.
    auto* folder_edit = labeler->findChild<QLineEdit*>("panLabelerFolder");
    assert(folder_edit);
    folder_edit->setFocus();
    const int idx_before = labeler->session().current_idx;
    QKeyEvent typed_d(QEvent::KeyPress, Qt::Key_D, Qt::NoModifier, "d");
    QApplication::sendEvent(labeler, &typed_d);
    assert(labeler->session().current_idx == idx_before);

    return 0;
}
