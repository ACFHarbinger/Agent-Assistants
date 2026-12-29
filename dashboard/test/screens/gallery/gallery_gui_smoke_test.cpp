#include "screens/gallery/gallery_screen.hpp"
#include "screens/ca_tasks/fake_control.hpp"

#include <QApplication>
#include <QElapsedTimer>
#include <QKeySequence>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QShortcut>
#include <cassert>
#include <clocale>
#include "support/isolated_settings.hpp"

using namespace rp::dashboard::gallery;
using rp::dashboard::test::FakeControl;

namespace {

template <typename Predicate>
bool until(Predicate done) {
    QElapsedTimer clock;
    clock.start();
    while (!done() && clock.elapsed() < 5000)
        QCoreApplication::processEvents(QEventLoop::AllEvents, 20);
    return done();
}

}  // namespace

int main(int argc, char** argv) {
  rp::dashboard::test::IsolatedSettings isolated_settings;
    if (qEnvironmentVariableIsEmpty("QT_QPA_PLATFORM")) {
        qputenv("QT_QPA_PLATFORM", "offscreen");
    }
    QApplication app(argc, argv);
    std::setlocale(LC_NUMERIC, "C");

    rp::dashboard::ApiClient api(rp::dashboard::ApiTarget{
        rp::dashboard::validate_control_url("http://127.0.0.1:1").url, {}});
    GalleryWidget w;
    w.set_api_client(&api);
    w.apply_listing_json(R"({
      "path": "pack_01",
      "dirs": ["sub", "PRIVATE"],
      "images": [{"name": "img_10.png"}, {"name": "img_2.png"}],
      "truncated": false
    })");
    assert(w.browser().dirs().size() == 1);
    assert(w.browser().visible_images().size() == 2);
    assert(w.browser().visible_images()[0].name == "img_2.png");
    assert(w.showing_count_text() == "Showing 2 of 2 images");
    assert(w.empty_state_text().isEmpty());
    assert(!w.browser().truncated());

    w.apply_listing_json(R"({
      "path": "pack_01",
      "dirs": ["sub"],
      "images": [{"name": "img_2.png"}],
      "truncated": true
    })");
    assert(w.browser().truncated());
    assert(w.showing_count_text().contains("list truncated"));
    w.apply_listing_json(R"({
      "path": "pack_01",
      "dirs": ["sub", "PRIVATE"],
      "images": [{"name": "img_10.png"}, {"name": "img_2.png"}],
      "truncated": false
    })");

    QLineEdit* search = nullptr;
    for (auto* edit : w.findChildren<QLineEdit*>()) {
        if (edit->placeholderText().contains("Filter pack", Qt::CaseInsensitive)) search = edit;
    }
    assert(search != nullptr && search->isClearButtonEnabled());

    w.set_filter_and_sort("img_2", "name_asc");
    assert(w.showing_count_text() == "Showing 1 of 2 images");
    assert(w.empty_state_text().isEmpty());
    search->clear();
    assert(w.current_search_filter().isEmpty());
    assert(w.showing_count_text() == "Showing 2 of 2 images");

    w.set_filter_and_sort("no-such-image", "name_asc");
    assert(w.showing_count_text() == "Showing 0 of 2 images");
    assert(w.empty_state_text().contains("filter"));
    w.set_filter_and_sort("", "name_asc");

    w.apply_listing_json(R"({
      "path": "empty_pack",
      "dirs": ["sub"],
      "images": [],
      "truncated": false
    })");
    assert(w.browser().dirs().size() == 1);
    assert(w.showing_count_text() == "Showing 0 of 0 images");
    assert(w.empty_state_text().contains("no images"));
    assert(w.empty_state_text().contains("Refresh"));

    w.apply_listing_json(R"({
      "path": "pack_01/sheet_02/sheet_03/sheet_04/sheet_05/sheet_06/final_art_delivery_folder",
      "dirs": [],
      "images": [{"name": "img_2.png"}],
      "truncated": false
    })");
    assert(w.showing_count_text() == "Showing 1 of 1 images");
    assert(w.breadcrumb_full_text().contains("final_art_delivery_folder"));
    assert(w.breadcrumb_text().contains("Packs"));
    assert(w.breadcrumb_text().size() < w.breadcrumb_full_text().size());
    assert(w.minimumSizeHint().width() < 1100);

    bool found_muted = false;
    for (auto* label : w.findChildren<QLabel*>()) {
        const QString style = label->styleSheet();
        assert(!style.contains("#8f9bb3", Qt::CaseInsensitive));
        assert(!style.contains("#9aa7bd", Qt::CaseInsensitive));
        assert(!style.contains("#7d8aa3", Qt::CaseInsensitive));
        if (label->objectName() == "mutedLabel") found_muted = true;
    }
    assert(found_muted);

    bool has_f5 = false;
    for (auto* shortcut : w.findChildren<QShortcut*>()) {
        if (shortcut->key() == QKeySequence(Qt::Key_F5)) has_f5 = true;
    }
    assert(has_f5);
    bool refresh_tip = false;
    for (auto* button : w.findChildren<QPushButton*>()) {
        if (button->text() == "Refresh" && button->toolTip().contains("F5")) refresh_tip = true;
    }
    assert(refresh_tip);

    GalleryScreen screen;
    bool hinted = false;
    for (const auto& hint : screen.shortcuts()) {
        if (hint.keys == "F5") hinted = true;
    }
    assert(hinted);

    // A slow listing of the previous pack folder must not paint over a newer folder.
    {
        FakeControl control;
        control.reply("GET /gallery?dir=slow", 200,
                      R"({"path":"slow","dirs":[],"images":[{"name":"old.png"}],"truncated":false})");
        control.reply("GET /gallery?dir=fast", 200,
                      R"({"path":"fast","dirs":[],"images":[{"name":"new.png"}],"truncated":false})");
        control.delay("GET /gallery?dir=slow", 400);
        GalleryWidget raced;
        raced.set_api_client(control.make_client(&raced));
        raced.load_dir("slow");
        raced.load_dir("fast");
        assert(until([&] { return raced.browser().current_path() == "fast"; }));
        QElapsedTimer wait;
        wait.start();
        while (wait.elapsed() < 600)
            QCoreApplication::processEvents(QEventLoop::AllEvents, 20);
        assert(raced.browser().current_path() == "fast");
        assert(raced.browser().visible_images().size() == 1);
        assert(raced.browser().visible_images()[0].name == "new.png");
    }
    return 0;
}
