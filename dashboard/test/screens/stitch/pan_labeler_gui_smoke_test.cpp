#include "screens/stitch/workspace_screen.hpp"
#include "support/isolated_settings.hpp"

#include <QApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QImage>
#include <QKeyEvent>
#include <QTabWidget>
#include <QTemporaryDir>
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

    return 0;
}
