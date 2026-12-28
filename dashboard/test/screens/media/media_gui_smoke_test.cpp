#include "screens/media/media_screen.hpp"
#include "screens/ca_tasks/fake_control.hpp"
#include "ui/frame/screen_status_strip.hpp"

#include <QApplication>
#include <QComboBox>
#include <QElapsedTimer>
#include <QKeySequence>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QShortcut>
#include <cassert>
#include <clocale>
#include "support/isolated_settings.hpp"

using namespace rp::dashboard::media;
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

rp::dashboard::common::ScreenStatusStrip* status_strip_of(MediaWidget& w) {
    return w.findChild<rp::dashboard::common::ScreenStatusStrip*>();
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
    MediaWidget w;
    w.set_api_client(&api);
    w.apply_roots_json(R"({"roots":[{"id":"concepts","present":true},{"id":"clips","present":true}]})");
    w.apply_unreviewed_json(R"({"total":2,"by_root":{"concepts":2,"clips":0},"truncated":false})");
    bool concepts_badge = false;
    for (auto* combo : w.findChildren<QComboBox*>()) {
        for (int i = 0; i < combo->count(); ++i) {
            if (combo->itemText(i).contains("concepts (2 new)")) concepts_badge = true;
        }
    }
    assert(concepts_badge);
    w.apply_listing_json(R"({
      "root":"concepts",
      "path":"hero",
      "dirs":["v2"],
      "files":[
        {"name":"pose_1.png","kind":"image","size":1024,"mtime":10,"seen":false,"reviewed":false},
        {"name":"pose_2.png","kind":"image","size":2048,"mtime":20,"seen":true,"reviewed":true}
      ],
      "truncated":false
    })");
    assert(w.listing().dirs.size() == 1);
    assert(w.visible_files().size() == 2);
    assert(w.showing_count_text() == "Showing 2 of 2 files");
    assert(w.empty_state_text().isEmpty());

    QLineEdit* search = nullptr;
    for (auto* edit : w.findChildren<QLineEdit*>()) {
        if (edit->placeholderText().contains("Filter media", Qt::CaseInsensitive)) search = edit;
    }
    assert(search != nullptr && search->isClearButtonEnabled());

    w.set_filters_and_sort("", false, "pose_1", "name_asc");
    assert(w.showing_count_text() == "Showing 1 of 2 files");
    assert(w.empty_state_text().isEmpty());
    search->clear();
    assert(w.current_search_filter().isEmpty());
    assert(w.showing_count_text() == "Showing 2 of 2 files");

    w.set_filters_and_sort("video", false, "", "name_asc");
    assert(w.showing_count_text() == "Showing 0 of 2 files");
    assert(w.empty_state_text().contains("filter"));
    w.set_filters_and_sort("", false, "", "name_asc");

    w.apply_listing_json(R"({
      "root":"concepts",
      "path":"empty",
      "dirs":["later"],
      "files":[],
      "truncated":false
    })");
    assert(w.listing().dirs.size() == 1);
    assert(w.showing_count_text() == "Showing 0 of 0 files");
    assert(w.empty_state_text().contains("no files"));
    assert(w.empty_state_text().contains("Refresh"));

    w.apply_listing_json(R"({
      "root":"concepts",
      "path":"hero/pose_folder_with_a_very_long_name/turnaround/final_export/batch_twelve/delivery_candidate_folder",
      "dirs":[],
      "files":[{"name":"pose_1.png","kind":"image","size":1,"mtime":1,"seen":false,"reviewed":false}],
      "truncated":false
    })");
    assert(w.showing_count_text() == "Showing 1 of 1 files");
    assert(w.path_full_text().contains("delivery_candidate_folder"));
    assert(w.path_text().size() < w.path_full_text().size());
    assert(w.minimumSizeHint().width() < 1100);

    w.apply_listing_json(R"({
      "root":"concepts",
      "path":"hero",
      "dirs":[],
      "files":[{"name":"pose_1.png","kind":"image","size":1,"mtime":1,"seen":false,"reviewed":false}],
      "truncated":true
    })");
    assert(w.showing_count_text().contains("listing truncated"));
    w.apply_unreviewed_json(R"({"total":9,"by_root":{"concepts":9},"truncated":true})");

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

    MediaScreen screen;
    bool hinted = false;
    for (const auto& hint : screen.shortcuts()) {
        if (hint.keys == "F5") hinted = true;
    }
    assert(hinted);

    // A refused path must not leave in_flight_ stuck, or a later listing never settles.
    {
        FakeControl control;
        control.reply("GET /media/list?root=concepts&dir=hero", 200,
                      R"({"root":"concepts","path":"hero","dirs":[],"files":[{"name":"pose_1.png","kind":"image","size":1,"mtime":1,"seen":false,"reviewed":false}],"truncated":false})");
        MediaWidget refused;
        refused.set_api_client(control.make_client(&refused));
        refused.load_dir("concepts", "../secret");
        auto* strip = status_strip_of(refused);
        assert(strip != nullptr);
        refused.load_dir("concepts", "hero");
        assert(until([&] { return refused.listing().path == "hero"; }));
        assert(strip->state() != rp::dashboard::common::ScreenStatusStrip::State::Loading);
    }

    // A slow listing of the previous folder must not paint over a newer folder.
    {
        FakeControl control;
        control.reply("GET /media/list?root=concepts&dir=slow", 200,
                      R"({"root":"concepts","path":"slow","dirs":[],"files":[{"name":"old.png","kind":"image","size":1,"mtime":1,"seen":false,"reviewed":false}],"truncated":false})");
        control.reply("GET /media/list?root=concepts&dir=fast", 200,
                      R"({"root":"concepts","path":"fast","dirs":[],"files":[{"name":"new.png","kind":"image","size":1,"mtime":1,"seen":false,"reviewed":false}],"truncated":false})");
        control.delay("GET /media/list?root=concepts&dir=slow", 400);
        MediaWidget raced;
        raced.set_api_client(control.make_client(&raced));
        raced.load_dir("concepts", "slow");
        raced.load_dir("concepts", "fast");
        assert(until([&] { return raced.listing().path == "fast"; }));
        QElapsedTimer wait;
        wait.start();
        while (wait.elapsed() < 600)
            QCoreApplication::processEvents(QEventLoop::AllEvents, 20);
        assert(raced.listing().path == "fast");
        assert(raced.visible_files().size() == 1);
        assert(raced.visible_files()[0].name == "new.png");
    }
    return 0;
}
