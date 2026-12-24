#include "core/selection_manifest.hpp"
#include "screens/deduplicator/screen.hpp"
#include "support/isolated_settings.hpp"

#include <QApplication>
#include <QImage>
#include <QTemporaryDir>

#include <cassert>
#include <iostream>
#include <string>

using namespace rp::dashboard::deduplicator;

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
    const QString keep_a = tmp.filePath("keeper_a.png");
    const QString dup_a = tmp.filePath("dup_a.png");
    write_png(keep_a, Qt::red);
    write_png(dup_a, Qt::red);

    DeduplicatorScreen screen(nullptr);
    rp::dashboard::NavigationRequest nav_out;
    rp::dashboard::ScreenContext ctx;
    ctx.navigate = [&](const rp::dashboard::NavigationRequest& req) { nav_out = req; };
    screen.attach(ctx);

    screen.on_activated({"deduplicator", {{"folder", tmp.path().toStdString()}, {"against", tmp.path().toStdString()}}});
    auto* w = static_cast<DeduplicatorWidget*>(screen.widget());
    assert(w->source_folder() == tmp.path());
    assert(w->compare_folder() == tmp.path());

    // Build a valid Review JSON payload matching model.cpp schema (groups + moved + summary).
    const std::string h64(64, 'a');
    const std::string report =
        std::string(R"({"summary":"1 duplicate","moved":[],"groups":[{"keep":{"path":")") +
        keep_a.toStdString() + R"(","sha256":")" + h64 +
        R"(","reason":"Keeper","width":16,"height":16,"edited":false},"duplicates":[{"path":")" +
        dup_a.toStdString() + R"(","sha256":")" + h64 +
        R"(","reason":"Exact duplicate","width":16,"height":16,"edited":false}]}]})";
    auto review = Review::parse(report);
    assert(review.has_value());
    w->set_review(std::move(*review));

    assert(w->send_keepers_to("stitch"));
    assert(nav_out.screen_id == "stitch");
    assert(nav_out.params.at("mode") == "panorama");
    const auto sel_stitch =
        selection::Selection::from_json_bytes(QByteArray::fromStdString(nav_out.params.at("manifest_json")));
    assert(sel_stitch.members().size() == 1);
    assert(sel_stitch.members()[0].path == keep_a);

    assert(w->send_keepers_to("dataset"));
    assert(nav_out.screen_id == "dataset");
    const auto sel_ds =
        selection::Selection::from_json_bytes(QByteArray::fromStdString(nav_out.params.at("manifest_json")));
    assert(sel_ds.members().size() == 1);

    std::cout << "deduplicator_handoff_test: ALL PASSED\n";
    return 0;
}
