#include "core/selection_manifest.hpp"
#include "screens/stitch/stitch_screen.hpp"
#include "screens/stitch/workspace_screen.hpp"
#include "support/isolated_settings.hpp"

#include <QApplication>
#include <QDir>
#include <QFile>
#include <QImage>
#include <QJsonDocument>
#include <QJsonObject>
#include <QTemporaryDir>

#include <cassert>
#include <iostream>

using namespace rp::dashboard::stitch;

static void write_png(const QString& path, const QColor& color) {
    QImage img(16, 16, QImage::Format_ARGB32);
    img.fill(color);
    assert(img.save(path, "PNG"));
}

int main(int argc, char* argv[]) {
    rp::dashboard::test::IsolatedSettings isolated_settings;
    QApplication app(argc, argv);

    QTemporaryDir tmp;
    assert(tmp.isValid());

    StitchScreen screen;
    auto* w = qobject_cast<StitchWidget*>(screen.widget());
    assert(w != nullptr);

    // 1. JSON array with ',', '?', spaces, and Unicode survives intact; default is Replace.
    const QString weird_a = tmp.filePath(QString::fromUtf8("pan, a?1 café.png"));
    const QString weird_b = tmp.filePath(QString::fromUtf8("pan, b?2 東京.png"));
    write_png(weird_a, Qt::red);
    write_png(weird_b, Qt::blue);

    // Pre-existing input that MUST be replaced by default.
    w->apply_inputs_param(tmp.filePath("existing.png").toStdString());
    assert(w->form_state().inputs.size() == 1);

    const std::string json_arr =
        "[\"" + weird_a.toStdString() + "\",\"" + weird_b.toStdString() + "\"]";
    rp::dashboard::NavigationRequest nav_json{"stitch", {{"inputs", json_arr}}};
    screen.on_activated(nav_json);
    assert(w->form_state().inputs.size() == 2);
    assert(w->form_state().inputs[0].path == weird_a.toStdString());
    assert(w->form_state().inputs[1].path == weird_b.toStdString());
    assert(w->member_preview_banner_text().contains("Replace"));

    // 2. Explicit Append keeps pre-existing inputs and filters non-image sidecars.
    const QString sidecar_txt = tmp.filePath("notes.txt");
    const QString img_c = tmp.filePath("frame_c.png");
    write_png(img_c, Qt::green);
    rp::dashboard::NavigationRequest nav_append{
        "stitch",
        {{"inputs", img_c.toStdString() + "," + sidecar_txt.toStdString()},
         {"mode", "append"}}};
    screen.on_activated(nav_append);
    assert(w->form_state().inputs.size() == 3);
    assert(w->form_state().inputs[2].path == img_c.toStdString());
    assert(w->member_preview_banner_text().contains("Append"));

    // 3. SelectionManifest auto-selects Panorama, excludes active exclusions, preserves shot_id & roles.
    const QDir root(tmp.path());
    const QString rel_a = QStringLiteral("shot1_a.png");
    const QString rel_b = QStringLiteral("shot1_b.png");
    const QString rel_x = QStringLiteral("shot1_drop.png");
    write_png(root.filePath(rel_a), Qt::cyan);
    write_png(root.filePath(rel_b), Qt::magenta);
    write_png(root.filePath(rel_x), Qt::yellow);
    selection::Selection sel(
        {
            selection::Member{"m1", rel_a, selection::digest(root, rel_a, "m1"),
                              "src", "r1", "f1", QStringLiteral("shot-07"), std::nullopt, false,
                              selection::Roles{true, true, false, false}, 100, {}},
            selection::Member{"m2", rel_b, selection::digest(root, rel_b, "m2"),
                              "src", "r1", "f2", QStringLiteral("shot-07"), std::nullopt, false,
                              selection::Roles{true, true, true, false}, 200, {}},
            selection::Member{"m3", rel_x, selection::digest(root, rel_x, "m3"),
                              "src", "r1", "f3", QStringLiteral("shot-07"), std::nullopt, false,
                              selection::Roles{true, true, true, false}, 300, {}},
        },
        {selection::Exclusion{"m3", "blur", false}},
        QStringLiteral("pan-manifest-1"));
    const QString manifest_file = root.filePath("sel.json");
    sel.write_file(manifest_file);

    rp::dashboard::NavigationRequest nav_manifest{
        "stitch", {{"manifest_path", manifest_file.toStdString()}}};
    screen.on_activated(nav_manifest);
    assert(w->form_state().mode == StitchMode::Panorama);
    assert(w->form_state().inputs.size() == 2);
    assert(w->form_state().inputs[0].shot_id == "shot-07");
    assert(w->form_state().inputs[0].role_registration && !w->form_state().inputs[0].role_composite);
    assert(w->form_state().inputs[1].role_registration && w->form_state().inputs[1].role_composite);
    assert(w->member_preview_banner_text().contains("panorama"));
    assert(w->member_preview_banner_text().contains("shot=shot-07"));

    // 4. StitchWorkspace blind pack ID preservation & frozen A/B Inspect side order (#599).
    const QString pack_dir = tmp.filePath("pack_demo_42");
    QDir(pack_dir).mkpath("pairs");
    const QString pa = pack_dir + "/pairs/case1_A.png";
    const QString pb = pack_dir + "/pairs/case1_B.png";
    write_png(pa, Qt::red);
    write_png(pb, Qt::blue);

    QJsonObject key_obj;
    key_obj["session_id"] = "blind-session-42";
    key_obj["candidate_method"] = "asp";
    key_obj["revision"] = "rev1";
    QJsonObject row;
    row["A"] = "opencv";
    row["B"] = "asp";
    row["A_sha256"] = QString::fromLatin1(selection::digest(QDir(pack_dir + "/pairs"), "case1_A.png", "a"));
    row["B_sha256"] = QString::fromLatin1(selection::digest(QDir(pack_dir + "/pairs"), "case1_B.png", "b"));
    QJsonObject mapping;
    mapping["case1"] = row;
    key_obj["mapping"] = mapping;
    QFile key_file(pack_dir + "/ab_key.json");
    assert(key_file.open(QIODevice::WriteOnly));
    key_file.write(QJsonDocument(key_obj).toJson());
    key_file.close();

    StitchWorkspaceWidget ws;
    // Start with (pb, pa): exported pack rule un-swaps _B.png so displayed Option A is case1_A.png
    // and Option B is case1_B.png. current_blind_inspect_uri() MUST follow displayed A/B order,
    // NOT raw textbox order (pb, pa).
    ws.start_blind_ab(pb, pa, true);
    assert(ws.current_blind_pack_id() == "blind-session-42");
    const QString inspect_uri = ws.current_blind_inspect_uri();
    assert(inspect_uri.startsWith("inspect?a="));
    assert(inspect_uri.indexOf("case1_A.png") < inspect_uri.indexOf("case1_B.png"));

    std::cout << "stitch_handoff_regression_test: ALL PASSED\n";
    return 0;
}
