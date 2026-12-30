#include <QComboBox>
#include "screens/stitch/stitch_screen.hpp"
#include "screens/stitch/workspace_screen.hpp"
#include "screens/stitch/repair_compare.hpp"
#include "screens/ca_tasks/fake_control.hpp"

#include <QApplication>
#include <QElapsedTimer>
#include <QKeyEvent>
#include <QMetaObject>
#include <QTabWidget>
#include <QCryptographicHash>
#include <QFile>
#include <QImage>
#include <QJsonArray>
#include <QJsonDocument>
#include <QLabel>
#include <QListWidget>
#include <QPushButton>
#include <QSlider>
#include <QTemporaryDir>
#include <algorithm>
#include <cassert>
#include <clocale>
#include "support/isolated_settings.hpp"

using namespace rp::dashboard::stitch;

int main(int argc, char** argv) {
  rp::dashboard::test::IsolatedSettings isolated_settings;
    qputenv("QT_QPA_PLATFORM", "offscreen");
    QApplication app(argc, argv);
    std::setlocale(LC_NUMERIC, "C");

    rp::dashboard::ApiClient api(rp::dashboard::ApiTarget{
        rp::dashboard::validate_control_url("http://127.0.0.1:1").url, {}});
    StitchScreen stitch_screen;
    const auto hints = stitch_screen.shortcuts();
    const auto has_hint = [&](const char* key) {
        return std::any_of(hints.begin(), hints.end(),
                           [&](const rp::dashboard::ShortcutHint& hint) { return hint.keys == key; });
    };
    assert(has_hint("K") && has_hint("H") && has_hint("U") && has_hint("B"));
    assert(has_hint("Z / Ctrl+Z") && has_hint("[ / ]"));
    StitchWidget stitch;
    stitch.set_api_client(&api);
    stitch.apply_inputs_param("#/stitch?inputs=/tmp/a.png,/tmp/b.png&mode=panorama");
    assert(stitch.form_state().inputs.size() == 2);
    assert(stitch.form_state().mode == StitchMode::Panorama);
    stitch.setFocus();
    QKeyEvent bridge(QEvent::KeyPress, Qt::Key_B, Qt::NoModifier);
    QApplication::sendEvent(&stitch, &bridge);
    assert(stitch.triage().mark_of("/tmp/a.png") == rp::dashboard::TriageMark::Bridge ||
           stitch.triage().mark_of(stitch.form_state().inputs.front().member_id) ==
               rp::dashboard::TriageMark::Bridge);
    assert(!stitch.form_state().inputs.front().role_composite);
    assert(stitch.form_state().inputs.front().role_registration);
    QKeyEvent hide(QEvent::KeyPress, Qt::Key_H, Qt::NoModifier);
    QApplication::sendEvent(&stitch, &hide);
    assert(!stitch.form_state().inputs.front().role_registration);
    assert(!stitch.form_state().inputs.front().role_composite);
    QKeyEvent undo_hide(QEvent::KeyPress, Qt::Key_Z, Qt::NoModifier);
    QApplication::sendEvent(&stitch, &undo_hide);
    assert(stitch.triage().mark_of("/tmp/a.png") == rp::dashboard::TriageMark::Bridge ||
           stitch.triage().mark_of(stitch.form_state().inputs.front().member_id) ==
               rp::dashboard::TriageMark::Bridge);
    assert(!stitch.form_state().inputs.front().role_composite);
    assert(stitch.form_state().inputs.front().role_registration);

    // A finished job that could not use every frame says which, under the output line.
    stitch.apply_job_json(R"({"id":"job-1","kind":"stitch","state":"succeeded",
      "status_text":"Wrote pan.png \u00b7 left out 1 of 27 frames with no features: fade.png",
      "result":{"output_path":"/tmp/pan.png","width":10,"height":10,"engine_used":"opencv"}})");
    bool said = false;
    for (auto* label : stitch.findChildren<QLabel*>())
        said |= label->text().contains("Output: /tmp/pan.png") &&
                label->text().contains("left out 1 of 27 frames");
    assert(said);

    stitch.apply_job_json(R"json({"id":"job-triage","kind":"stitch","state":"succeeded","progress":0.8,"status_text":"Registered pair 47/47","result":{"output_path":null,"graph_path":"/tmp/triage_graph.json","image_written":false,"triage_strip":{"graph_path":"/tmp/triage_graph.json","image_written":false,"components":[[0,1,2],[3,4,5]],"high_residual":[{"src_index":2,"dst_index":3,"valid":false}]}}})json");
    auto* strip = stitch.findChild<QListWidget*>("stitchTriageStrip");
    assert(strip);
    bool saw_a = false, saw_b = false;
    for (int i = 0; i < strip->count(); ++i) {
        saw_a |= strip->item(i)->text().contains("Component 1");
        saw_b |= strip->item(i)->text().contains("Component 2");
    }
    assert(saw_a && saw_b);
    QPushButton* pin = nullptr;
    for (auto* btn : stitch.findChildren<QPushButton*>())
        if (btn->text() == "Pin Region") pin = btn;
    assert(pin);
    pin->click();
    auto* label = stitch.findChild<QLabel*>("stitchTriageLabel");
    assert(label && label->text().contains("Pin Region"));

    StitchWorkspaceWidget ws;
    ws.set_api_client(&api);
    assert(ws.feature_tabs()->count() == 6);
    assert(ws.feature_tabs()->tabText(5) == "6. Pan & Cut Labeler");
    assert(ws.pan_labeler() != nullptr);
    ws.apply_workspace_json(R"({
      "output_path": "/tmp/pan_stitch1.png",
      "adjustments": {
        "frames": [
          {"index": 0, "path": "/tmp/f0.png", "enabled": true, "base_tx": 0, "base_ty": 0, "base_scale": 1, "dtx": 0, "dty": 0, "dscale": 0},
          {"index": 1, "path": "/tmp/f1.png", "enabled": true, "base_tx": 100, "base_ty": 0, "base_scale": 1, "dtx": 0, "dty": 0, "dscale": 0}
        ]
      },
      "match_graph": {
        "edges": [
          {"src_index": 0, "dst_index": 1, "span": 1, "ncc_peak": 0.91, "valid": true, "inlier": true}
        ]
      }
    })");
    assert(ws.data().frames.size() == 2);
    assert(ws.current_validation().ok());
    ws.apply_saved_adjustments_json(R"({"disabled_edges":[[0,1]],"edge_disables_applied":false})");
    const auto* warning = ws.findChild<QLabel*>("stitchUnappliedEdges");
    assert(warning && !warning->isHidden());
    for (int tab = 0; tab < ws.feature_tabs()->count(); ++tab) {
        ws.feature_tabs()->setCurrentIndex(tab);
        assert(warning->isVisibleTo(&ws));
    }
    ws.feature_tabs()->setCurrentIndex(0);
    ws.apply_saved_adjustments_json(R"({"disabled_edges":[[0,1]],"edge_disables_applied":true})");
    assert(warning->isHidden());
    ws.apply_saved_adjustments_json(R"({"disabled_edges":[],"edge_disables_applied":false})");
    assert(warning->isHidden());

    QTemporaryDir tmp;
    assert(tmp.isValid());
    rp::dashboard::common::LayoutStore::set_backing_file(tmp.filePath("layout.ini"));
    const QString a = tmp.filePath("pan_stitch1.png");
    const QString b = tmp.filePath("pan_stitch2.png");
    QImage im(16, 16, QImage::Format_RGB32);
    im.fill(Qt::black);
    assert(im.save(a));
    im.fill(Qt::white);
    assert(im.save(b));
    QImage fault(im);
    for (int y = 0; y < 16; ++y) fault.setPixel(8, y, qRgb(0, 0, 0));
    assert(repair::edge_change(im, fault).pixel(7, 7) == qRgb(0, 255, 255));
    assert(repair::edge_change(fault, im).pixel(9, 7) == qRgb(255, 0, 255));
    assert(repair::edge_change(im, im).pixel(8, 7) == qRgb(0, 0, 0));
    repair::EdgeStats normal, bright;
    QImage diagonal(3, 3, QImage::Format_ARGB32);
    diagonal.fill(Qt::white);
    diagonal.setPixel(0, 0, qRgb(215, 215, 215));
    const auto low = repair::edge_change(im, diagonal, &normal, 1);
    const auto high = repair::edge_change(im, diagonal, &bright, 4);
    assert(normal.valid == 1 && normal.added == 1 && normal.lost == 0);
    assert(std::abs(normal.absolute - std::sqrt(200.0)) < 1e-6);
    assert(normal.summary() == bright.summary() && low != high);
    diagonal.setPixel(0, 0, 0);
    assert(!qAlpha(repair::edge_change(im, diagonal).pixel(1, 1)));
    QImage mark(16, 16, QImage::Format_ARGB32);
    mark.fill(qRgb(10, 20, 30));
    mark.setPixel(5, 6, qRgb(200, 10, 10));
    const QImage loupe = repair::native_loupe(mark, QPoint(5, 6));
    assert(loupe.size() == QSize(repair::kLoupeSpan, repair::kLoupeSpan));
    assert(loupe.pixel(repair::kLoupeSpan / 2, repair::kLoupeSpan / 2) == qRgb(200, 10, 10));
    const QImage zoomed = repair::magnify_nearest(loupe);
    assert(zoomed.size() == QSize(repair::kLoupeSpan * repair::kLoupeScale,
                                  repair::kLoupeSpan * repair::kLoupeScale));
    assert(zoomed.pixel(repair::kLoupeScale * (repair::kLoupeSpan / 2),
                        repair::kLoupeScale * (repair::kLoupeSpan / 2)) == qRgb(200, 10, 10));
    QImage source(8, 8, QImage::Format_ARGB32);
    source.fill(qRgb(0, 0, 0));
    source.setPixel(2, 3, qRgb(255, 0, 0));
    const QImage warped = repair::warp_source_frame(source, {1, 0, 1}, QPoint(0, 0), QSize(10, 8));
    assert(warped.pixel(3, 3) == qRgb(255, 0, 0));
    assert(!qAlpha(warped.pixel(0, 0)));
    QImage torn = warped;
    for (int y = 0; y < torn.height(); ++y) torn.setPixel(6, y, qRgb(255, 255, 255));
    repair::EdgeStats source_stats;
    const QImage vs_source = repair::edge_change(warped, torn, &source_stats, 1);
    assert(source_stats.added > 0);
    assert(vs_source.pixel(6, 4) == qRgb(0, 255, 255) || vs_source.pixel(5, 4) == qRgb(0, 255, 255));
    QFile meta(tmp.filePath("poses.json"));
    assert(meta.open(QIODevice::WriteOnly));
    meta.write(R"({"method":"stitcher_v0_resolved","panorama_origin":[-8,0]})");
    meta.close();
    auto response = [&](const QString& path) {
        return QJsonDocument(QJsonObject{{"output_path", path}, {"poses_path", meta.fileName()}})
            .toJson().toStdString();
    };
    ws.apply_workspace_json(response(a));
    ws.apply_saved_adjustments_json(R"({"disabled_edges":[[0,1]],"edge_disables_applied":false})");
    assert(!warning->isHidden());
    ws.apply_saved_adjustments_json(R"({"adjustments_path":"edits_v3.json","disabled_edges":[[0,1]],"edge_disables_applied":false})");
    ws.apply_rerun_json(response(b));
    assert(warning->isVisibleTo(&ws)); // Missing source metadata cannot confirm this edit.
    auto rerun = [&](const QString& method, const QString& source) {
        assert(meta.open(QIODevice::WriteOnly | QIODevice::Truncate));
        meta.write(QJsonDocument(QJsonObject{{"method", method}, {"source_adjustments_path", source},
                                            {"panorama_origin", QJsonArray{-8, 0}}}).toJson());
        meta.close();
        ws.apply_rerun_json(response(b));
    };
    rerun("stitcher_v0_resolved", "edits_v2.json");
    assert(warning->isVisibleTo(&ws));
    rerun("stitcher_v0_adjusted", "edits_v3.json");
    assert(warning->isVisibleTo(&ws));
    rerun("stitcher_v0_resolved", "edits_v3.json");
    assert(warning->isHidden());
    auto* compare = ws.findChild<QPushButton*>("stitchComparePixels");
    assert(compare && compare->isEnabled());
    compare->click();
    assert(ws.findChildren<QSlider*>().size() >= 2);
    assert(ws.findChild<QLabel*>("stitchRepairLoupe0"));
    assert(ws.findChild<QLabel*>("stitchRepairLoupe1"));
    assert(ws.findChild<QLabel*>("stitchRepairLoupe2"));
    assert(ws.findChild<QComboBox*>("stitchRepairMode"));
    auto* repair_x = ws.findChild<QSlider*>("stitchRepairX");
    auto* loupe0 = ws.findChild<QLabel*>("stitchRepairLoupe0");
    assert(repair_x && loupe0 && !loupe0->pixmap().isNull());
    const int before = repair_x->value();
    repair_x->setValue(before + 1);
    assert(repair_x->value() == before + 1);
    assert(!loupe0->pixmap().isNull());
    ws.start_blind_ab(a, b, false);
    assert(ws.blind_ab().active && !ws.blind_ab().revealed);
    ws.record_blind_ab_rating("A", 4, 2, false, false, false, false, "crisp");
    ws.reveal_blind_ab();
    assert(ws.blind_ab().revealed && ws.blind_ab().winner_identity() == "pan_stitch1.png");

    ws.start_blind_ab(a, b, true);
    ws.findChild<QComboBox*>("stitchBlindView")->setCurrentIndex(4);
    ws.findChild<QComboBox*>("stitchSeverityB")->setCurrentIndex(2);
    bool foundStats = false;
    for (auto* label : ws.findChildren<QLabel*>())
        foundStats |= label->text().contains("Gain 1 · 196 px");
    assert(foundStats);
    ws.record_blind_ab_rating("tie", 0, 0, true, false, false, true, "mixed");
    QFile ledger(ws.blind_ratings_path());
    assert(ledger.open(QIODevice::ReadOnly));
    const auto log = ledger.readAll().trimmed().split('\n');
    assert(log.size() == 4);
    QFile backup(ledger.fileName() + ".bak");
    assert(backup.open(QIODevice::ReadOnly));
    assert(backup.readAll() == log[0] + "\n" + log[1] + "\n");
    const auto first = QJsonDocument::fromJson(log[2]).object();
    const auto second = QJsonDocument::fromJson(log[3]).object();
    const auto defect = second["defects"].toArray().first().toObject();
    assert(defect["severity"] == "major" && defect["display_side"] == "B");
    assert(defect["output_sha256"] == second["output_sha256"]);
    assert(first["pair_id"] == second["pair_id"] && first["score"].toInt(-1) == 0);
    assert(first["display_side"] == "A" && first["side"] == "baseline");
    assert(first["structural_flags"].toObject()["torn_face"].toBool());
    assert(second["structural_flags"].toObject()["duplicated_body"].toBool());
    assert(first["output_sha256"].toString().size() == 64);
    assert(!log[2].contains(tmp.path().toUtf8()));
    ws.start_blind_ab(a, b, false);
    assert(im.save(a));  // On-disk image no longer matches the displayed bytes.
    ws.record_blind_ab_rating("B", 2, 4, false, false, false, false, "stale");
    assert(!ws.blind_ab().rating);
    assert(ledger.readAll().isEmpty());

    assert(QDir().mkpath(tmp.filePath("pairs")));
    const QString pa = tmp.filePath("pairs/cut_0001_A.png");
    const QString pb = tmp.filePath("pairs/cut_0001_B.png");
    assert(im.save(pa));
    im.fill(Qt::green);
    assert(im.save(pb));
    auto digest = [](const QString& name) {
        QFile f(name);
        assert(f.open(QIODevice::ReadOnly));
        return QString::fromLatin1(QCryptographicHash::hash(f.readAll(), QCryptographicHash::Sha256).toHex());
    };
    QFile key(tmp.filePath("ab_key.json"));
    assert(key.open(QIODevice::WriteOnly));
    key.write(QString(R"({"session_id":"pilot","revision":"rev1","candidate_method":"current",
        "mapping":{"cut_0001":{"A":"scans","B":"current","A_sha256":"%1","B_sha256":"%2"}}})")
        .arg(digest(pa), digest(pb)).toUtf8());
    key.close();
    ws.start_blind_ab(pb, pa);
    assert(ws.blind_ab().active && ws.blind_ab().option_a_path() == pa.toStdString());
    ws.record_blind_ab_rating("A", 4, 1, false, false, false, false, "pack");
    // Atomic saves replace the file. Reopen at the first unread row.
    const auto offset = ledger.pos();
    ledger.close();
    assert(ledger.open(QIODevice::ReadOnly) && ledger.seek(offset));
    const auto pack = QJsonDocument::fromJson(ledger.readLine()).object();
    assert(pack["case_id"] == "cut_0001" && pack["revision"] == "rev1");
    assert(pack["method"] == "scans" && pack["side"] == "baseline");
    assert(pack["output_sha256"].toString() == digest(pa));

    // A late poll for the previously active job must not overwrite a newer selection.
    {
        rp::dashboard::test::FakeControl fake;
        fake.reply("GET /jobs/pipeline/job-a", 200,
                   R"({"id":"job-a","kind":"stitch","state":"succeeded",
                       "result":{"output_path":"/tmp/a.png","width":4,"height":4,"engine_used":"opencv"}})");
        fake.delay("GET /jobs/pipeline/job-a", 250);
        StitchWidget poll;
        poll.set_api_client(fake.make_client(&poll));
        poll.apply_recent_jobs_json(R"({"jobs":[
          {"id":"job-a","kind":"stitch","state":"running"},
          {"id":"job-b","kind":"stitch","state":"succeeded",
           "result":{"output_path":"/tmp/b.png","width":2,"height":2,"engine_used":"opencv"}}
        ]})");
        poll.apply_job_json(R"({"id":"job-a","kind":"stitch","state":"running"})");
        assert(poll.active_job().has_value() && poll.active_job()->id == "job-a");
        assert(QMetaObject::invokeMethod(&poll, "on_poll_active_job", Qt::DirectConnection));
        QElapsedTimer clock;
        clock.start();
        while (fake.count("GET", "/jobs/pipeline/job-a") < 1 && clock.elapsed() < 2000)
            QCoreApplication::processEvents(QEventLoop::AllEvents, 20);
        QListWidget* recent = nullptr;
        for (auto* list : poll.findChildren<QListWidget*>()) {
            if (list->count() == 2 && list->item(0)->text().contains("job-a")) recent = list;
        }
        assert(recent);
        recent->setCurrentRow(1);
        assert(poll.active_job().has_value() && poll.active_job()->id == "job-b");
        clock.restart();
        while (clock.elapsed() < 400) QCoreApplication::processEvents(QEventLoop::AllEvents, 20);
        assert(poll.active_job().has_value() && poll.active_job()->id == "job-b");
        assert(poll.active_job()->result.has_value() &&
               poll.active_job()->result->output_path == "/tmp/b.png");
    }

    // A late /stitch/workspace reply must not replace a newer load.
    {
        rp::dashboard::test::FakeControl fake;
        fake.reply("GET /stitch/workspace?path=ws-old", 200,
                   R"({"output_path":"ws-old","adjustments":{"frames":[
                     {"index":0,"path":"/tmp/old.png","enabled":true,"base_tx":0,"base_ty":0,
                      "base_scale":1,"dtx":0,"dty":0,"dscale":0}]}})");
        fake.delay("GET /stitch/workspace?path=ws-old", 250);
        StitchWorkspaceWidget late;
        late.set_api_client(fake.make_client(&late));
        late.load_workspace("ws-old");
        QElapsedTimer clock;
        clock.start();
        while (fake.count("GET", "/stitch/workspace?path=ws-old") < 1 && clock.elapsed() < 2000)
            QCoreApplication::processEvents(QEventLoop::AllEvents, 20);
        fake.reply("GET /stitch/workspace?path=ws-new", 200,
                   R"({"output_path":"ws-new","adjustments":{"frames":[
                     {"index":0,"path":"/tmp/new.png","enabled":true,"base_tx":0,"base_ty":0,
                      "base_scale":1,"dtx":0,"dty":0,"dscale":0},
                     {"index":1,"path":"/tmp/new2.png","enabled":true,"base_tx":10,"base_ty":0,
                      "base_scale":1,"dtx":0,"dty":0,"dscale":0}]}})");
        late.load_workspace("ws-new");
        clock.restart();
        while (fake.count("GET", "/stitch/workspace?path=ws-new") < 1 && clock.elapsed() < 2000)
            QCoreApplication::processEvents(QEventLoop::AllEvents, 20);
        clock.restart();
        while (clock.elapsed() < 400) QCoreApplication::processEvents(QEventLoop::AllEvents, 20);
        assert(late.data().output_path == "ws-new");
        assert(late.data().frames.size() == 2);
    }

    return 0;
}
