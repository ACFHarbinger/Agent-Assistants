#include "screens/curate/curate_screen.hpp"

#include <QApplication>
#include <QBuffer>
#include <QComboBox>
#include <QElapsedTimer>
#include <QGroupBox>
#include <QImage>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QScrollBar>
#include <QSpinBox>
#include <QTemporaryDir>
#include <QTextCursor>
#include <QTextEdit>
#include <cassert>
#include <clocale>
#include <functional>
#include <iostream>
#include <map>
#include <memory>
#include <vector>
#include "screens/ca_tasks/fake_control.hpp"
#include "support/isolated_settings.hpp"

using namespace rp::dashboard::curate;
using rp::dashboard::test::FakeControl;
using Strip = rp::dashboard::common::ScreenStatusStrip;

namespace {

int g_failures = 0;
const char* g_case = "";

void check(bool ok, const char* what) {
    if (ok) return;
    std::cerr << "FAIL: " << g_case << ": " << what << "\n";
    ++g_failures;
}

void pump(int ms) {
    QElapsedTimer clock;
    clock.start();
    while (clock.elapsed() < ms) QCoreApplication::processEvents(QEventLoop::AllEvents, 5);
}

bool wait_for(const std::function<bool()>& done) {
    QElapsedTimer clock;
    clock.start();
    while (!done()) {
        if (clock.elapsed() > 3000) return false;
        QCoreApplication::processEvents(QEventLoop::AllEvents, 5);
    }
    return true;
}

struct Shot {
    QString name, bucket = "inbox", sha, caption;
    QStringList tags;
    int rating = 0;
};

QString shot_name(int n) { return QString("p%1.png").arg(n, 2, 10, QChar('0')); }

QByteArray small_png() {
    QImage image(8, 8, QImage::Format_RGB888);
    image.fill(Qt::darkCyan);
    QByteArray bytes;
    QBuffer buffer(&bytes);
    buffer.open(QIODevice::WriteOnly);
    image.save(&buffer, "PNG");
    return bytes;
}

// The Curate screen on a loopback server holding the sets below. The replies are canned:
// a test changes `sets` and calls publish() before the action that reloads them.
struct Desk {
    FakeControl server;
    std::unique_ptr<rp::dashboard::ApiClient> api{server.make_client(nullptr)};
    std::map<QString, std::vector<Shot>> sets;
    rp::dashboard::NavigationRequest route;
    CurateScreen screen;
    std::unique_ptr<CurateWidget> w;
    int stamp = 1000;  // sent as every image's width, so a test can tell which reply landed

    // Fifty inbox images, then three kept ones.
    Desk() {
        for (int n = 1; n <= 53; ++n) add("lantern", shot_name(n), n > 50 ? "kept" : "inbox");
        for (const char* action : {"caption", "tags", "rating", "move", "image"})
            for (const char* set : {"lantern", "harbour"})
                server.reply(QByteArray("POST /sets/") + set + "/" + action, 200, "{}");
        rp::dashboard::ScreenContext ctx;
        ctx.api = api.get();
        ctx.navigate = [this](const auto& to) { route = to; };
        screen.attach(ctx);
        w.reset(static_cast<CurateWidget*>(screen.widget()));
        w->resize(1000, 560);
        w->show();
    }

    void add(const QString& set, const QString& name, const QString& bucket) {
        sets[set].push_back({name, bucket, "sha-" + set + "-" + name, "server " + name, {"solo"}, 0});
    }
    Shot& shot(int n, const QString& set = "lantern") {
        for (Shot& s : sets[set]) if (s.name == shot_name(n)) return s;
        qFatal("no such shot");
    }
    static QByteArray png_key(const QString& set, const Shot& s) {
        return QByteArray::fromStdString(set_image_png_url(
            set.toStdString(), s.name.toStdString(), *parse_bucket(s.bucket.toStdString())));
    }
    int png_requests(int n) const {
        int total = 0;
        for (const char* bucket : {"inbox", "kept", "rejected"})
            total += server.count("GET", png_key("lantern", {shot_name(n), bucket, {}, {}, {}, 0}));
        return total;
    }
    void publish() {
        ++stamp;
        QJsonArray list;
        for (const auto& [id, shots] : sets) {
            list.append(QJsonObject{{"id", id}, {"name", id}, {"created", "2026-01-01"}});
            QJsonArray images;
            for (const char* bucket : {"inbox", "kept", "rejected"}) {  // the server's order
                for (const Shot& s : shots) {
                    if (s.bucket != bucket) continue;
                    images.append(QJsonObject{
                        {"name", s.name}, {"bucket", s.bucket}, {"sha256", s.sha}, {"caption", s.caption},
                        {"tags", QJsonArray::fromStringList(s.tags)}, {"width", stamp}, {"height", 8},
                        {"overseer_rating", s.rating ? QJsonValue(s.rating) : QJsonValue()}});
                    server.reply("GET " + png_key(id, s), 200, small_png());
                }
            }
            server.reply("GET /sets/" + id.toUtf8(), 200, QJsonDocument(QJsonObject{
                {"id", id}, {"name", id}, {"created", "2026-01-01"}, {"images", images}}).toJson());
        }
        server.reply("GET /sets", 200, QJsonDocument(QJsonObject{{"sets", list}}).toJson());
    }

    // The published sets have arrived, and any second reply to the same action too.
    void landed() {
        check(wait_for([this] {
            return w->current_set() && !w->current_set()->images.empty() &&
                   w->current_set()->images[0].width == stamp;
        }), "the reload arrives");
        pump(60);
    }
    void activate() { screen.on_activated({"curate", {}}); }  // what Back, the sidebar and F5 send
    void open() {
        publish();
        activate();
        landed();
    }
    void reload() { open(); }
    // As the shell does it: another page is raised, and later this one is raised and activated.
    void leave_for_editor() {
        w->findChild<QPushButton*>("editSetImage")->click();
        screen.on_deactivated();
        w->hide();
    }
    void come_back() {
        publish();
        w->show();
        activate();
        landed();
    }

    QListWidget* list_in(const char* box_title) {
        for (auto* box : w->findChildren<QGroupBox*>())
            if (box->title() == box_title) return box->findChild<QListWidget*>();
        qFatal("no such list");
    }
    QListWidget* set_list() { return list_in("Art Sets"); }
    QListWidget* list() { return list_in("Set Images"); }
    QComboBox* filter() {
        for (auto* box : w->findChildren<QComboBox*>())
            if (box->findData("all") >= 0 && box->findData("kept") >= 0) return box;
        qFatal("no bucket filter");
    }
    void show_bucket(const char* id) { filter()->setCurrentIndex(filter()->findData(id)); }
    QTextEdit* caption() { return w->findChild<QTextEdit*>(); }
    QLineEdit* tags() {
        for (auto* edit : w->findChildren<QLineEdit*>())
            if (edit->placeholderText().startsWith("comma")) return edit;
        qFatal("no tags field");
    }
    QSpinBox* rating() { return w->findChild<QSpinBox*>(); }
    void press(const QString& text) {
        for (auto* button : w->findChildren<QPushButton*>())
            if (button->text() == text) return button->click();
        check(false, ("no button " + text.toStdString()).c_str());
    }
    void type(const QString& text, const QString& tag_text, int stars) {
        caption()->setPlainText(text);
        tags()->setText(tag_text);
        rating()->setValue(stars);
    }
    bool fields_are(const QString& text, const QString& tag_text, int stars) {
        return caption()->toPlainText() == text && tags()->text() == tag_text && rating()->value() == stars;
    }
    // The fields hold what the server has for image `n`, and nothing typed for another one.
    bool fields_are_the_servers(int n, const QString& set = "lantern") {
        const Shot& s = shot(n, set);
        return fields_are(s.caption, s.tags.join(", "), s.rating ? s.rating : 3);
    }
    bool selected(int n) {
        return list()->currentItem() && list()->currentItem()->text().contains(shot_name(n));
    }
    void pick(int n) {
        for (int row = 0; row < list()->count(); ++row)
            if (list()->item(row)->text().contains(shot_name(n))) list()->setCurrentRow(row);
        check(selected(n), "the image to pick is listed");
        check(wait_for([&] { return png_requests(n) > 0; }), "its preview is requested");
        pump(30);
    }
    int scroll() { return list()->verticalScrollBar()->value(); }
    bool selection_in_view() {
        return list()->viewport()->rect().intersects(list()->visualItemRect(list()->currentItem()));
    }
    // Text of drafts whose image is gone or changed; empty when that panel is hidden.
    QString set_aside() {
        auto* text = w->findChild<QPlainTextEdit*>("curateSetAsideText");
        return text && text->isVisible() ? text->toPlainText() : QString();
    }
    bool says(const QString& text) {
        for (auto* label : w->findChildren<QLabel*>())
            if (label->isVisible() && label->text().contains(text)) return true;
        return false;
    }
    QJsonObject last_post(const QByteArray& target) {
        for (int i = server.seen().size() - 1; i >= 0; --i)
            if (server.seen()[i].method == "POST" && server.seen()[i].target == target)
                return QJsonDocument::fromJson(server.seen()[i].body).object();
        return {};
    }
};

void returning_from_the_editor() {
    Desk d;
    d.open();
    d.show_bucket("inbox");
    d.pick(5);
    d.type("half a caption", "lamp, rain", 5);
    d.list()->verticalScrollBar()->setValue(3);
    check(d.scroll() == 3 && d.list()->count() == 50, "the list is long enough to scroll");
    d.leave_for_editor();
    check(d.route.screen_id == "editor" && d.route.params["image"] == "p05.png", "Edit opens the fifth image");
    d.come_back();
    check(d.selected(5), "the fifth image is still selected");
    check(d.filter()->currentData() == "inbox" && d.list()->count() == 50, "the filter is kept");
    check(d.scroll() == 3, "the scroll position is kept");
    check(d.fields_are("half a caption", "lamp, rain", 5), "the draft is kept");
    check(d.png_requests(5) == 1, "the PNG is not requested a second time");
    check(d.set_aside().isEmpty(), "nothing is set aside");

    // F5 while looking at another part of the list, twice in a row.
    d.list()->verticalScrollBar()->setValue(8);
    check(d.scroll() == 8 && !d.selection_in_view(), "the selection is scrolled out of view");
    d.activate();
    d.reload();
    check(d.selected(5) && d.scroll() == 8, "F5 leaves a list scrolled away from the selection");
    check(d.fields_are("half a caption", "lamp, rain", 5), "F5 keeps the draft");
    check(d.png_requests(5) == 1, "F5 does not request the PNG again");
    check(d.w->findChild<Strip*>()->state() == Strip::State::Hidden, "the loading strip clears");
}

void a_reload_that_lands_while_away() {
    Desk d;
    d.open();
    d.pick(5);
    d.caption()->setPlainText("kept while away");
    d.list()->verticalScrollBar()->setValue(8);
    d.server.delay("POST /sets/lantern/rating", 80);
    d.press("Save Rating");
    d.publish();
    d.leave_for_editor();
    d.landed();
    d.w->show();
    pump(30);
    check(d.selected(5) && d.scroll() == 8, "place kept by a reload behind another screen");
    check(d.caption()->toPlainText() == "kept while away", "draft kept by a reload behind another screen");
}

void saving() {
    Desk d;
    d.open();
    d.pick(5);
    d.type("done", "lamp,rain", 4);
    d.list()->verticalScrollBar()->setValue(2);
    d.shot(5).caption = "done";
    d.publish();
    d.press("Save Caption");
    d.landed();
    check(d.last_post("/sets/lantern/caption")["image"] == "p05.png", "the caption is saved to the fifth image");
    check(d.selected(5) && d.scroll() == 2, "a save keeps the place");
    check(d.fields_are("done", "lamp,rain", 4), "a caption save keeps the unsaved tags and rating");
    d.shot(5).tags = QStringList{"lamp", "rain"};
    d.publish();
    d.press("Save Tags");
    d.landed();
    check(d.fields_are("done", "lamp,rain", 4), "a tags save keeps the unsaved rating");
    // Saved text is no longer a draft: the server's later value shows.
    d.shot(5).caption = "edited elsewhere";
    d.shot(5).tags = QStringList{"dusk"};
    d.reload();
    check(d.fields_are("edited elsewhere", "dusk", 4), "saved fields follow the server again");

    // Typing on while the save is under way.
    d.caption()->setPlainText("first");
    d.shot(5).caption = "first";
    d.publish();
    d.server.delay("POST /sets/lantern/caption", 60);
    d.press("Save Caption");
    d.caption()->setPlainText("first and second");
    d.tags()->setText("dusk, ");
    auto cursor = d.caption()->textCursor();
    cursor.setPosition(5);
    d.caption()->setTextCursor(cursor);
    d.landed();
    check(d.caption()->toPlainText() == "first and second", "text typed during a save is kept");
    check(d.caption()->textCursor().position() == 5 && d.tags()->text() == "dusk, ",
          "a reload does not disturb typing");
}

void drafts_stay_with_their_image() {
    Desk d;
    d.shot(5).caption = "same";
    d.shot(6).caption = "same words";
    d.shot(7).caption = "line\r\nbreak";
    d.open();
    d.pick(5);
    d.type("only for five", "five", 1);
    d.pick(6);
    check(d.fields_are_the_servers(6), "the next image shows its own text");
    // Text typed for one image that happens to match the next one's.
    d.pick(4);
    d.caption()->setPlainText("same");
    d.caption()->moveCursor(QTextCursor::End);
    d.caption()->insertPlainText(" words");
    d.pick(6);
    d.caption()->undo();
    d.tags()->undo();
    check(d.fields_are_the_servers(6), "undo does not bring back the other image's text");
    d.press("Save Caption");
    check(wait_for([&] { return !d.last_post("/sets/lantern/caption").isEmpty(); }), "the save is sent");
    check(d.last_post("/sets/lantern/caption") == QJsonObject{{"image", "p06.png"}, {"text", "same words"}},
          "a save sends the image's own text");
    d.pick(7);
    d.reload();
    d.pick(5);
    check(d.fields_are("only for five", "five", 1), "the draft is back with its image");
    // Text no one typed is not a draft, whatever its line endings.
    d.shot(7).caption = "new from the server";
    d.reload();
    d.pick(7);
    check(d.fields_are_the_servers(7), "an untouched image follows the server");
}

void moving() {
    Desk d;
    d.open();
    d.pick(5);
    d.type("moves along", "lamp", 2);
    d.shot(5).bucket = "rejected";
    d.publish();
    d.press("-> Rejected");
    d.landed();
    check(d.selected(5) && d.list()->currentRow() == 52, "All: the moved image stays selected");
    check(d.selection_in_view(), "the moved image is in view");
    check(d.fields_are("moves along", "lamp", 2), "its draft moves with it");
    check(d.png_requests(5) == 1, "a move does not request the PNG again");

    d.show_bucket("inbox");
    d.pick(8);
    d.type("eight", "eight", 1);
    d.shot(8).bucket = "kept";
    d.publish();
    d.press("-> Kept");
    d.landed();
    check(d.selected(9), "Inbox: the next image is selected");
    check(d.fields_are_the_servers(9), "the next image does not get the moved one's draft");
    check(d.says("p08.png"), "the status says the draft is kept");
    d.press("Save Caption");
    pump(60);
    check(d.last_post("/sets/lantern/caption")["image"] == "p09.png" &&
          d.last_post("/sets/lantern/caption")["text"] == "server p09.png", "a save there is the next image's own");
    d.show_bucket("kept");
    check(d.selected(8) && d.fields_are("eight", "eight", 1), "the draft is still on the moved image");

    d.show_bucket("inbox");
    d.pick(50);
    d.shot(50).bucket = "kept";
    d.publish();
    d.press("-> Kept");
    d.landed();
    check(d.selected(49), "the last image: the one before it is selected");
}

void image_gone_or_changed() {
    Desk d;
    d.open();
    d.pick(5);
    d.type("do not lose me", "lamp, rain", 5);
    auto& shots = d.sets["lantern"];
    shots.erase(shots.begin() + 4);
    d.reload();
    check(d.selected(6) && d.fields_are_the_servers(6), "gone: the next image, with its own text");
    check(d.says("p05.png") && d.says("no longer"), "gone: the screen says so");
    check(d.set_aside().contains("do not lose me") && d.set_aside().contains("lamp, rain") &&
          d.set_aside().contains("p05.png") && d.set_aside().contains("5"), "gone: the draft can be copied");
    d.reload();
    check(d.set_aside().count("do not lose me") == 1, "gone: still there once after another reload");
    d.press("Discard");
    check(d.set_aside().isEmpty(), "Discard closes the panel");

    d.caption()->setPlainText("for the old pixels");
    d.shot(6).sha = "sha-new";
    d.reload();
    check(d.selected(6) && d.fields_are_the_servers(6), "changed: the fields show the server's text");
    check(d.says("changed"), "changed: the screen says so");
    check(d.set_aside().contains("for the old pixels") && !d.set_aside().contains("lamp"),
          "changed: only the typed field is set aside");
    check(d.png_requests(6) == 2, "changed: the new PNG is requested");

    // A draft left on another image is looked after too.
    d.press("Discard");
    d.pick(10);
    d.caption()->setPlainText("for ten");
    d.pick(12);
    d.shot(10).sha = "sha-ten";
    d.reload();
    check(d.selected(12) && d.set_aside().contains("for ten"), "a draft on an unselected image is set aside");
    d.pick(10);
    check(d.fields_are_the_servers(10), "and not shown on the new version");
}

void set_gone() {
    Desk d;
    d.add("harbour", "p05.png", "inbox");
    d.open();
    d.set_list()->setCurrentRow(1);  // harbour comes first
    d.landed();
    check(d.w->current_set()->id == "lantern", "lantern is open");
    d.pick(5);
    d.caption()->setPlainText("lantern five");
    d.reload();
    check(d.w->current_set()->id == "lantern" && d.selected(5), "a reload keeps the open set");

    // Both sets have a p05.png. A draft on one is not shown on, or saved to, the other.
    d.set_list()->setCurrentRow(0);
    check(wait_for([&] { return d.w->current_set()->id == "harbour"; }), "harbour opens");
    check(d.selected(5) && d.fields_are_the_servers(5, "harbour"), "the other set's image shows its own text");
    d.press("Save Caption");
    check(wait_for([&] { return !d.last_post("/sets/harbour/caption").isEmpty(); }), "the save is sent");
    check(d.last_post("/sets/harbour/caption")["text"] == "server p05.png", "and saves its own text");
    pump(60);
    d.set_list()->setCurrentRow(1);
    check(wait_for([&] { return d.w->current_set()->id == "lantern"; }), "lantern opens again");
    d.pick(5);
    check(d.caption()->toPlainText() == "lantern five", "the draft is back in its own set");
    d.sets.erase("lantern");
    d.reload();
    check(d.w->current_set()->id == "harbour" && d.fields_are_the_servers(5, "harbour"),
          "an image of the same name in another set keeps its own text");
    check(d.set_aside().contains("lantern five"), "the draft of the deleted set can be copied");
    d.sets.clear();
    d.publish();
    d.activate();
    check(wait_for([&] { return d.list()->count() == 0; }), "no sets left: the images are cleared");
    check(d.caption()->toPlainText().isEmpty() && d.set_aside().count("lantern five") == 1, "and the fields");
}

void uploading() {
    Desk d;
    d.open();
    d.pick(5);
    d.type("half a caption", "lamp", 5);
    d.list()->verticalScrollBar()->setValue(3);
    QTemporaryDir folder;
    const QString file = folder.filePath("p99.png");
    QImage(8, 8, QImage::Format_RGB888).save(file);
    d.add("lantern", "p99.png", "inbox");
    d.publish();
    d.w->upload_png_file(file);
    d.landed();
    check(d.server.count("POST", "/sets/lantern/image") == 1 && d.list()->count() == 54, "the upload is listed");
    check(d.selected(5) && d.scroll() == 3, "an upload keeps the place");
    check(d.fields_are("half a caption", "lamp", 5), "an upload keeps the draft");
    check(d.png_requests(5) == 1, "an upload does not request the PNG again");
}

void late_replies() {
    Desk d;
    d.add("harbour", "p05.png", "inbox");
    d.add("harbour", "p06.png", "inbox");
    d.open();
    check(d.w->current_set()->id == "harbour", "harbour is open");
    d.caption()->setPlainText("harbour five");
    d.server.delay("POST /sets/harbour/caption", 120);
    d.press("Save Caption");
    d.set_list()->setCurrentRow(1);
    pump(250);
    check(d.w->current_set()->id == "lantern", "a late save reply does not reopen the set that was left");

    // The preview is still on its way when the list reloads.
    d.server.delay("GET " + Desk::png_key("lantern", d.shot(5)), 150);
    d.pick(5);
    d.reload();
    pump(200);
    check(d.png_requests(5) == 1, "a preview already on its way is not requested again");
    bool shown = false;
    for (auto* label : d.w->findChildren<QLabel*>()) shown |= !label->pixmap().isNull();
    check(shown, "and is shown when it arrives");

    // A set opened while a refresh is on its way stays open.
    d.server.delay("GET /sets", 60);
    d.server.delay("GET /sets/harbour", 150);
    d.activate();
    d.set_list()->setCurrentRow(0);
    pump(400);
    check(d.w->current_set()->id == "harbour", "a refresh does not reopen the set that was left");
}

void failed_replies() {
    Desk d;
    d.add("harbour", "p05.png", "inbox");
    d.open();
    d.set_list()->setCurrentRow(1);
    d.landed();
    d.pick(5);
    d.caption()->setPlainText("still here");
    // The other set does not open, so the one on screen is still the one that is worked on.
    d.shot(5).bucket = "kept";
    d.publish();
    d.server.reply("GET /sets/harbour", 500, "{}");
    d.set_list()->setCurrentRow(0);
    check(wait_for([&] { return d.says("Failed to load set detail"); }), "the failed set says so");
    check(d.w->current_set()->id == "lantern", "the set on screen stays");
    d.press("-> Kept");
    d.landed();
    check(d.list()->currentItem()->text().contains("[kept] p05.png"), "a move in it still shows");
    check(d.set_list()->currentRow() == 1, "the list of sets marks the set on screen");

    // A reply that is no set at all.
    d.server.reply("GET /sets/harbour", 200, "<html>proxy</html>");
    d.set_list()->setCurrentRow(0);
    check(wait_for([&] { return d.says("the reply is not this set"); }), "an unreadable set says so");
    d.landed();
    // The same again, but the image was moved and that did not show yet.
    d.shot(5).bucket = "rejected";
    d.publish();
    d.server.reply("GET /sets/harbour", 200, "<html>proxy</html>");
    d.press("-> Rejected");
    d.set_list()->setCurrentRow(0);
    d.landed();
    check(d.w->current_set()->id == "lantern" && d.caption()->toPlainText() == "still here", "nothing is cleared");
    check(d.list()->currentItem()->text().contains("[rejected] p05.png"), "the set on screen is up to date");
    const int asked = d.server.count("GET", "/sets/harbour");
    d.set_list()->setCurrentRow(0);
    check(wait_for([&] { return d.server.count("GET", "/sets/harbour") == asked + 1; }), "it can be tried again");
    pump(60);

    // Not a list of sets, so no reason to think that a set is gone.
    d.server.reply("GET /sets", 200, "<html>proxy</html>");
    d.activate();
    check(wait_for([&] { return d.w->findChild<Strip*>()->state() == Strip::State::Error; }), "the strip says so");
    check(d.list()->count() == 53 && d.caption()->toPlainText() == "still here" && d.set_aside().isEmpty(),
          "an unreadable list of sets leaves the screen alone");

    // The preview was asked for under the bucket the image has just left.
    d.publish();
    d.server.reply("GET " + Desk::png_key("lantern", d.shot(8)), 404, "{}");
    d.server.delay("GET " + Desk::png_key("lantern", d.shot(8)), 150);
    d.pick(8);
    d.shot(8).bucket = "kept";
    d.publish();
    d.press("-> Kept");
    d.landed();
    pump(250);
    check(d.png_requests(8) == 2 && !d.says("Preview unavailable"), "the preview is asked for where the image is now");
}

void text_without_an_image_is_no_draft() {
    Desk d;
    d.type("restored from the last session", "old", 1);
    d.open();
    check(d.fields_are_the_servers(1), "the first image shows its own text");
    d.pick(2);
    d.pick(1);
    check(d.fields_are_the_servers(1) && d.set_aside().isEmpty(), "and keeps it");
}

void back_from_an_edit() {
    Desk d;
    d.open();
    d.pick(5);
    d.caption()->setPlainText("cropped it myself");
    d.leave_for_editor();
    d.shot(5).sha = "sha-cropped";
    d.publish();
    d.route.screen_id = "curate";
    d.route.params["edited"] = "1";
    d.w->show();
    d.screen.on_activated(d.route);
    pump(60);
    check(d.caption()->toPlainText() == "cropped it myself", "Back to Curate keeps the draft");
    d.reload();
    check(d.selected(5) && d.caption()->toPlainText() == "cropped it myself" && d.set_aside().isEmpty(),
          "one's own edit is not reported as a change");

    // The shell sends the same route again for Back, and when the server returns. By then the
    // image may have been changed by someone else, and that is not the user's own edit.
    d.shot(5).sha = "sha-someone-else";
    d.publish();
    d.screen.on_activated(d.route);
    d.landed();
    check(d.fields_are_the_servers(5) && d.set_aside().contains("cropped it myself"),
          "a later change is reported though the route says edited");

    // Forward to the Editor and a second edit there: the route differs in the edit's number only.
    d.caption()->setPlainText("cropped it twice");
    d.shot(5).sha = "sha-cropped-twice";
    d.publish();
    d.route.params["edited"] = "2";
    d.screen.on_activated(d.route);
    d.landed();
    check(d.caption()->toPlainText() == "cropped it twice" && !d.set_aside().contains("cropped it twice"),
          "nor is one's own second edit");
}

void run(const char* name, void (*test)()) {
    g_case = name;
    test();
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
    CurateScreen screen;
    rp::dashboard::NavigationRequest route;
    rp::dashboard::ScreenContext ctx;
    ctx.api = &api;
    ctx.navigate = [&](const auto& to) { route = to; };
    screen.attach(ctx);
    auto& w = *static_cast<CurateWidget*>(screen.widget());
    w.set_api_client(&api);
    w.apply_sets_json(R"({"sets":[{"id":"s1","name":"Charlotte Set","created":"2026-11-25","counts":{"inbox":1,"kept":1}}]})");
    assert(w.sets().size() == 1);

    w.apply_art_set_json(R"({
      "id":"s1","name":"Charlotte Set","created":"2026-11-25",
      "counts":{"inbox":1,"kept":1},
      "images":[
        {"name":"a.png","bucket":"inbox","caption":"pose 1","tags":["solo"],"width":512,"height":512,"overseer_rating":4},
        {"name":"b.png","bucket":"kept","caption":"pose 2","tags":["sword"],"width":512,"height":512,"overseer_rating":5}
      ]
    })");
    assert(w.current_set().has_value() && w.current_set()->images.size() == 2);

    for (auto* box : w.findChildren<QComboBox*>())
        if (box->findData("kept") >= 0) box->setCurrentIndex(box->findData("kept"));
    auto* caption = w.findChild<QTextEdit*>();
    caption->setPlainText("unsaved");
    w.findChild<QPushButton*>("editSetImage")->click();
    assert(route.screen_id == "editor" && route.params["image"] == "b.png");
    route.screen_id = "curate";
    screen.on_activated(route);
    assert(caption->toPlainText() == "unsaved");
    w.apply_catalog_images_json(R"({"images":[{"id":"img1","sha256":"abc","review_state":"inbox","content_tier":"T1"}]})");
    assert(w.catalog_images().size() == 1);

    run("returning from the Editor", returning_from_the_editor);
    run("a reload that lands while away", a_reload_that_lands_while_away);
    run("saving", saving);
    run("drafts stay with their image", drafts_stay_with_their_image);
    run("moving", moving);
    run("image gone or changed", image_gone_or_changed);
    run("set gone", set_gone);
    run("uploading", uploading);
    run("late replies", late_replies);
    run("failed replies", failed_replies);
    run("text without an image", text_without_an_image_is_no_draft);
    run("back from an edit", back_from_an_edit);
    return g_failures == 0 ? 0 : 1;
}
