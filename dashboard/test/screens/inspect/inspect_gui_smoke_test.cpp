#include "screens/inspect/inspect_screen.hpp"

#include <QApplication>
#include <QBuffer>
#include <QColor>
#include <QComboBox>
#include <QEventLoop>
#include <QFileDialog>
#include <QImage>
#include <QImageIOHandler>
#include <QImageIOPlugin>
#include <QImageReader>
#include <QLineEdit>
#include <QMouseEvent>
#include <QPushButton>
#include <QScopedValueRollback>
#include <QSlider>
#include <QTcpServer>
#include <QTcpSocket>
#include <QTemporaryDir>
#include <QTest>
#include <QThread>
#include <QTimer>
#include <QUrlQuery>
#include <QtPlugin>
#include <cassert>
#include <clocale>
#include <cmath>
#include <condition_variable>
#include <cstdio>
#include <functional>
#include <memory>
#include <mutex>
#include <thread>
#include <vector>
#include <QElapsedTimer>
#include "support/isolated_settings.hpp"
#include "ui/theme/theme_colors.hpp"

using namespace rp::dashboard::inspect;
using rp::dashboard::common::ScreenStatusStrip;

// Every PNG decode in this program, whichever call asked for it.
class DecodeLog {
  public:
    struct Entry {
        QSize size;
        bool on_ui_thread;
    };

    // Called by the decoding thread. A held decode waits here, except on the UI thread, which
    // could then never release it.
    void enter() {
        std::unique_lock lock(mutex_);
        ++started_;
        if (QThread::currentThread() != qApp->thread()) released_.wait(lock, [this] { return !held_; });
    }
    void leave(QSize size) {
        const std::lock_guard lock(mutex_);
        entries_.push_back({size, QThread::currentThread() == qApp->thread()});
    }

    void hold() {
        const std::lock_guard lock(mutex_);
        held_ = true;
    }
    void release() {
        const std::lock_guard lock(mutex_);
        held_ = false;
        released_.notify_all();
    }
    void clear() {
        const std::lock_guard lock(mutex_);
        started_ = 0;
        entries_.clear();
    }
    int started() const {
        const std::lock_guard lock(mutex_);
        return started_;
    }
    // How many images of this size were decoded, and how many of those on the UI thread.
    std::pair<int, int> count(QSize size) const {
        const std::lock_guard lock(mutex_);
        std::pair<int, int> out{0, 0};
        for (const Entry& e : entries_) {
            if (e.size != size) continue;
            ++out.first;
            out.second += e.on_ui_thread;
        }
        return out;
    }

  private:
    mutable std::mutex mutex_;
    std::condition_variable released_;
    std::vector<Entry> entries_;
    int started_ = 0;
    bool held_ = false;
};
DecodeLog decodes;
thread_local bool inside_spy = false;

// Stands in front of Qt's PNG reader, notes the thread and lets Qt decode.
class PngSpyHandler : public QImageIOHandler {
  public:
    bool canRead() const override { return true; }
    bool read(QImage* image) override {
        decodes.enter();
        const QScopedValueRollback nested(inside_spy, true);
        const bool ok = QImageReader(device()).read(image);
        decodes.leave(image->size());
        return ok;
    }
};

class PngSpyPlugin : public QImageIOPlugin {
    Q_OBJECT
    Q_PLUGIN_METADATA(IID QImageIOHandlerFactoryInterface_iid FILE "png_spy.json")

  public:
    Capabilities capabilities(QIODevice* device, const QByteArray&) const override {
        const bool png = !inside_spy && device && device->isReadable() && device->peek(8) == "\x89PNG\r\n\x1a\n";
        return png ? CanRead : Capabilities{};
    }
    QImageIOHandler* create(QIODevice* device, const QByteArray& format) const override {
        auto* handler = new PngSpyHandler;
        handler->setDevice(device);
        handler->setFormat(format);
        return handler;
    }
};
Q_IMPORT_PLUGIN(PngSpyPlugin)

namespace {

constexpr QSize k4k(3840, 2160);
const QColor kRed(210, 45, 40);
const QColor kBlue(40, 85, 220);
const QColor kGreen(40, 190, 70);
const QColor kYellow(225, 200, 40);

QImage grab_canvas(InspectCanvasWidget* canvas) {
    QApplication::processEvents();
    return canvas->grab().toImage().convertToFormat(QImage::Format_RGBA8888);
}

bool wait_until(const std::function<bool()>& done, int ms = 5000) {
    QElapsedTimer clock;
    clock.start();
    while (!done()) {
        if (clock.elapsed() > ms) return false;
        QApplication::processEvents(QEventLoop::AllEvents, 10);
    }
    return true;
}

QByteArray png(QSize size, const QColor& color, bool grain = false) {
    QImage image(size, QImage::Format_RGB32);
    image.fill(color);
    // Grain keeps the file from compressing to nothing, so decoding costs what art costs.
    unsigned seed = 1;
    for (int y = 0; grain && y < size.height(); ++y) {
        auto* line = reinterpret_cast<QRgb*>(image.scanLine(y));
        for (int x = 0; x < size.width(); ++x) {
            seed = seed * 1664525u + 1013904223u;
            line[x] ^= (seed >> 8) & 0x0f0f0f;
        }
    }
    QByteArray out;
    QBuffer buffer(&out);
    buffer.open(QIODevice::WriteOnly);
    const bool saved = image.save(&buffer, "PNG", 80);
    assert(saved);
    return out;
}

// Serves /media/file on a spare loopback port. A path in `held` is answered by release().
class MediaServer : public QObject {
  public:
    QHash<QString, QByteArray> files;
    QStringList held;
    QList<QByteArray> verdicts;  // the requests that saved one

    MediaServer() {
        const bool listening = server_.listen(QHostAddress::LocalHost, 0);
        assert(listening);
        connect(&server_, &QTcpServer::newConnection, this, [this] {
            while (auto* socket = server_.nextPendingConnection()) {
                connect(socket, &QTcpSocket::readyRead, this, [this, socket] {
                    QByteArray request = socket->property("request").toByteArray() + socket->readAll();
                    socket->setProperty("request", request);
                    if (request.startsWith("POST /media/verdict")) {
                        if (!request.endsWith("}")) return;
                        verdicts << request;
                        socket->write("HTTP/1.1 200 OK\r\nContent-Length: 2\r\nConnection: close\r\n\r\n{}");
                        socket->disconnectFromHost();
                        return;
                    }
                    if (!request.endsWith("\r\n\r\n")) return;
                    const QUrl url(QString::fromLatin1(request.split(' ').value(1)));
                    assert(url.path() == "/media/file");
                    const QString path = QUrlQuery(url).queryItemValue("path");
                    if (held.contains(path)) waiting_.insert(path, socket);
                    else answer(socket, path);
                });
            }
        });
    }
    rp::dashboard::ApiTarget target() const {
        const auto url = QString("http://127.0.0.1:%1").arg(server_.serverPort());
        return {rp::dashboard::validate_control_url(url.toStdString()).url, {}};
    }
    bool is_waiting(const QString& path) const { return waiting_.contains(path); }
    // Answers a held request and returns once the client has the whole reply.
    void release(const QString& path) {
        auto* socket = waiting_.take(path);
        assert(socket);
        bool closed = false;
        const auto link = connect(socket, &QTcpSocket::disconnected, this, [&closed] { closed = true; });
        answer(socket, path);
        const bool sent = wait_until([&] { return closed; });
        assert(sent);
        disconnect(link);
        QTest::qWait(50);
    }

  private:
    void answer(QTcpSocket* socket, const QString& path) {
        const bool found = files.contains(path);
        const QByteArray body = files.value(path, "{\"error\":\"no such file\"}");
        socket->write(QByteArray(found ? "HTTP/1.1 200 OK" : "HTTP/1.1 404 Not Found") +
                      "\r\nContent-Type: " + (found ? "image/png" : "application/json") +
                      "\r\nContent-Length: " + QByteArray::number(body.size()) + "\r\nConnection: close\r\n\r\n" +
                      body);
        socket->disconnectFromHost();
    }

    QTcpServer server_;
    QHash<QString, QTcpSocket*> waiting_;
};

// The longest time a 1 ms timer had to wait for its turn.
class LoopGap {
  public:
    LoopGap() {
        timer_.setTimerType(Qt::PreciseTimer);
        QObject::connect(&timer_, &QTimer::timeout, &timer_, [this] {
            longest_ = std::max(longest_, clock_.nsecsElapsed());
            clock_.start();
        });
        clock_.start();
        timer_.start(1);
    }
    double longest_ms() const { return static_cast<double>(longest_) / 1e6; }

  private:
    QTimer timer_;
    QElapsedTimer clock_;
    qint64 longest_ = 0;
};

bool looks_like(const QColor& seen, const QColor& wanted, int slack = 24) {
    return std::abs(seen.red() - wanted.red()) <= slack && std::abs(seen.green() - wanted.green()) <= slack &&
           std::abs(seen.blue() - wanted.blue()) <= slack;
}

// What the two halves of Side by side show, away from the badges.
bool shows_pair(InspectWidget& w, const QColor& a, const QColor& b) {
    const Mode before = w.canvas()->mode();
    w.set_mode(Mode::Side);
    const QImage snap = grab_canvas(w.canvas());
    w.set_mode(before);
    return looks_like(snap.pixelColor(snap.width() / 4, snap.height() / 2), a) &&
           looks_like(snap.pixelColor(snap.width() * 3 / 4, snap.height() / 2), b);
}

QPushButton* button(InspectWidget& w, const QString& text) {
    for (auto* b : w.findChildren<QPushButton*>())
        if (b->text() == text) return b;
    assert(false);
    return nullptr;
}

QLineEdit* path_field(InspectWidget& w, const QString& image) {
    for (auto* e : w.findChildren<QLineEdit*>())
        if (e->placeholderText().startsWith(image)) return e;
    assert(false);
    return nullptr;
}

QString write_file(const QTemporaryDir& dir, const QString& name, const QByteArray& bytes) {
    QFile file(dir.filePath(name));
    const bool written = file.open(QIODevice::WriteOnly) && file.write(bytes) == bytes.size();
    assert(written);
    return file.fileName();
}

// A 4K pair in each mode, from the control server and from local files. What passes or fails is
// the thread that decoded; the gap has a loose bound because the machine may be busy.
void test_4k_pair_never_decodes_on_the_ui_thread() {
    MediaServer server;
    server.files = {{"a.png", png(k4k, kRed, true)}, {"b.png", png(k4k, kBlue, true)}};
    QTemporaryDir dir;
    const QString local_a = write_file(dir, "a.png", server.files["a.png"]);
    const QString local_b = write_file(dir, "b.png", server.files["b.png"]);
    rp::dashboard::ApiClient api(server.target());
    InspectWidget w;
    w.set_api_client(&api);
    w.set_blink_auto(false);
    w.resize(1600, 1000);
    w.show();
    QApplication::processEvents();
    bool compared = false;
    QObject::connect(w.canvas(), &InspectCanvasWidget::metrics_updated, &w,
                     [&](const QString& text) { compared = text.contains("MAE"); });

    const auto measure = [&](const char* name, const std::function<void()>& load) {
        decodes.clear();
        compared = false;
        LoopGap gap;
        QElapsedTimer total;
        total.start();
        load();
        const bool done = wait_until([&] { return compared && decodes.count(k4k).first >= 2; }, 120000);
        assert(done);
        QElapsedTimer repaint;  // not qWait(), whose 10 ms sleeps would count as a gap
        repaint.start();
        wait_until([&] { return repaint.elapsed() > 50; });
        const auto [decoded, on_ui_thread] = decodes.count(k4k);
        std::printf("4K pair, %s: %d decodes, %d on the UI thread, longest gap %.1f ms, %lld ms in all\n", name,
                    decoded, on_ui_thread, gap.longest_ms(), static_cast<long long>(total.elapsed()));
        std::fflush(stdout);
        assert(decoded == 2);
        assert(on_ui_thread == 0);
        assert(gap.longest_ms() < 2000);
    };
    for (const auto& [mode, label] : all_modes()) {
        w.set_mode(mode);
        measure(("fetched, " + label).c_str(), [&] {
            w.apply_navigation_params(InspectRef{"concepts", "a.png"}, InspectRef{"concepts", "b.png"}, "");
        });
        assert(w.canvas()->mode() == mode);
    }
    assert(shows_pair(w, kRed, kBlue));
    measure("local files", [&] { w.load_local_pair(local_b, local_a); });
    assert(shows_pair(w, kBlue, kRed));
}

// Load and Browse, with files small enough not to wait for.
void test_local_buttons_decode_on_a_worker() {
    constexpr QSize size(320, 180);
    QTemporaryDir dir;
    const QString red = write_file(dir, "red.png", png(size, kRed));
    const QString blue = write_file(dir, "blue.png", png(size, kBlue));
    const QString green = write_file(dir, "green.png", png(size, kGreen));
    const QString yellow = write_file(dir, "yellow.png", png(size, kYellow));
    InspectWidget w;
    w.resize(900, 600);
    w.show();
    decodes.clear();

    path_field(w, "Image A")->setText(red);
    path_field(w, "Image B")->setText(blue);
    button(w, "Load")->click();
    assert(wait_until([&] { return shows_pair(w, kRed, kBlue); }));

    const auto browse = [&](const QString& which, const QString& file) {
        QTimer::singleShot(0, &w, [file] {
            auto* dialog = qobject_cast<QFileDialog*>(QApplication::activeModalWidget());
            assert(dialog);
            dialog->selectFile(file);
            static_cast<QDialog*>(dialog)->accept();
        });
        button(w, which)->click();
    };
    browse(QStringLiteral("A…"), green);
    assert(wait_until([&] { return shows_pair(w, kGreen, kBlue); }));
    browse(QStringLiteral("B…"), yellow);
    assert(wait_until([&] { return shows_pair(w, kGreen, kYellow); }));
    assert(decodes.count(size) == std::pair(4, 0));

    // A file that is not there clears its side and says so; Retry reads the fields again.
    auto* strip = w.findChild<ScreenStatusStrip*>();
    path_field(w, "Image B")->setText(dir.filePath("later.png"));
    button(w, "Load")->click();
    assert(wait_until([&] { return strip->state() == ScreenStatusStrip::State::Error; }));
    assert(!shows_pair(w, kGreen, kYellow));
    write_file(dir, "later.png", png(size, kRed));
    emit strip->retry_clicked();
    assert(wait_until([&] { return shows_pair(w, kGreen, kRed); }));
    assert(strip->state() == ScreenStatusStrip::State::Hidden);
}

// Replies for a pair the user has left arrive after the next pair is on screen.
void test_late_replies_are_dropped() {
    constexpr QSize size(320, 180);
    MediaServer server;
    server.files = {{"old_a.png", png(size, kRed)}, {"old_b.png", png(size, kBlue)},
                    {"new_a.png", png(size, kGreen)}, {"new_b.png", png(size, kYellow)}};
    server.held = {"old_a.png", "old_b.png", "gone.png"};
    rp::dashboard::ApiClient api(server.target());
    InspectWidget w;
    w.set_api_client(&api);
    w.resize(900, 600);
    w.show();
    auto* strip = w.findChild<ScreenStatusStrip*>();
    const auto open = [&](const char* a, const char* b) {
        w.apply_navigation_params(InspectRef{"concepts", a}, InspectRef{"concepts", b}, "");
    };

    open("old_a.png", "old_b.png");
    assert(wait_until([&] { return server.is_waiting("old_a.png") && server.is_waiting("old_b.png"); }));
    open("new_a.png", "new_b.png");
    assert(wait_until([&] { return shows_pair(w, kGreen, kYellow); }));
    decodes.clear();
    server.release("old_a.png");
    server.release("old_b.png");
    assert(shows_pair(w, kGreen, kYellow));
    assert(decodes.started() == 0);
    assert(strip->state() == ScreenStatusStrip::State::Hidden);

    // One stale reply must not end the wait for the current pair.
    open("old_a.png", "old_b.png");
    assert(wait_until([&] { return server.is_waiting("old_a.png") && server.is_waiting("old_b.png"); }));
    server.held << "new_b.png";
    open("new_a.png", "new_b.png");
    assert(wait_until([&] { return server.is_waiting("new_b.png"); }));
    server.release("old_a.png");
    server.release("old_b.png");
    assert(strip->state() == ScreenStatusStrip::State::Loading);
    server.release("new_b.png");
    assert(wait_until([&] { return strip->state() == ScreenStatusStrip::State::Hidden; }));
    assert(shows_pair(w, kGreen, kYellow));

    // Nor may a stale failure put an error over it.
    server.held.removeAll("new_b.png");
    open("gone.png", "old_b.png");
    assert(wait_until([&] { return server.is_waiting("gone.png") && server.is_waiting("old_b.png"); }));
    open("new_b.png", "new_a.png");
    assert(wait_until([&] { return shows_pair(w, kYellow, kGreen); }));
    server.release("gone.png");
    assert(strip->state() == ScreenStatusStrip::State::Hidden);

    // A current reply that is no image is reported.
    server.files["text.png"] = "not an image";
    open("new_a.png", "text.png");
    assert(wait_until([&] { return strip->state() == ScreenStatusStrip::State::Error; }));
}

// What the status and the verdict buttons say is about the picture on screen.
void test_one_side_late_or_missing() {
    constexpr QSize size(320, 180);
    MediaServer server;
    server.files = {{"old_a.png", png(size, kRed)}, {"old_b.png", png(size, kBlue)},
                    {"new_a.png", png(size, kGreen)}, {"new_b.png", png(size, kYellow)}};
    server.held = {"new_a.png", "new_b.png"};
    rp::dashboard::ApiClient api(server.target());
    InspectWidget w;
    w.set_api_client(&api);
    w.resize(900, 600);
    w.show();
    auto* strip = w.findChild<ScreenStatusStrip*>();
    QString said;
    QObject::connect(&w, &InspectWidget::status_message, &w, [&](const QString& text) { said = text; });
    const auto open = [&](const char* a, const char* b) {
        w.apply_navigation_params(InspectRef{"concepts", a}, InspectRef{"concepts", b}, "");
    };
    const auto keep_b = [&] {
        for (auto* b : w.findChildren<QPushButton*>())
            if (b->text().contains("Keep")) return b->click();
        assert(false);
    };
    open("old_a.png", "old_b.png");
    assert(wait_until([&] { return shows_pair(w, kRed, kBlue); }));

    // Neither is here: the old B is on screen under the new one's name.
    open("new_a.png", "new_b.png");
    assert(wait_until([&] { return server.is_waiting("new_a.png") && server.is_waiting("new_b.png"); }));
    keep_b();
    assert(said.contains("still loading") && server.verdicts.isEmpty());
    // B is here and A is not: B is shown, and only then named and rated.
    bool named_early = false;
    QObject::connect(&w, &InspectWidget::status_message, &w, [&](const QString& text) {
        named_early |= text == "Loaded Image B." && !shows_pair(w, kRed, kYellow);
    });
    server.release("new_b.png");
    assert(wait_until([&] { return shows_pair(w, kRed, kYellow); }));
    assert(!named_early && said == "Loaded Image B.");
    assert(strip->state() == ScreenStatusStrip::State::Loading);
    keep_b();
    assert(wait_until([&] { return server.verdicts.size() == 1; }));
    assert(server.verdicts[0].contains("new_b.png"));
    assert(!server.verdicts[0].contains("new_a.png"));  // it was not what B was compared with
    server.release("new_a.png");
    assert(wait_until([&] { return shows_pair(w, kGreen, kYellow); }));
    assert(strip->state() == ScreenStatusStrip::State::Hidden);

    // B fails and keeps the old picture. Loading A alone does not hide that, or make B ratable.
    open("old_a.png", "missing.png");
    assert(wait_until([&] { return strip->state() == ScreenStatusStrip::State::Error; }));
    QTemporaryDir dir;
    path_field(w, "Image B")->clear();
    path_field(w, "Image A")->setText(write_file(dir, "blue.png", png(size, kBlue)));
    button(w, "Load")->click();
    assert(wait_until([&] { return shows_pair(w, kBlue, kYellow); }));
    assert(strip->state() == ScreenStatusStrip::State::Error);
    keep_b();
    assert(said.contains("did not load") && server.verdicts.size() == 1);
    open("old_a.png", "old_b.png");
    assert(wait_until([&] { return shows_pair(w, kRed, kBlue); }));
    assert(strip->state() == ScreenStatusStrip::State::Hidden);

    // new_b is decoded and waits for A when the user opens another pair, whose B is missing.
    // Whatever the canvas shows then, it is not that B.
    decodes.clear();
    open("new_a.png", "new_b.png");
    assert(wait_until([&] { return server.is_waiting("new_a.png") && server.is_waiting("new_b.png"); }));
    server.release("new_b.png");
    assert(wait_until([&] { return decodes.count(size).first == 1; }));
    QTest::qWait(20);
    open("old_a.png", "missing.png");
    assert(wait_until([&] { return strip->state() == ScreenStatusStrip::State::Error; }));
    keep_b();
    assert(said.contains("did not load") && server.verdicts.size() == 1);
    server.held.clear();

    // A verdict goes to the worktree B came from, also when only A was opened since, and after F5.
    w.apply_navigation_params(InspectRef{"concepts", "old_a.png"}, InspectRef{"concepts", "old_b.png"}, "one");
    assert(wait_until([&] { return shows_pair(w, kRed, kBlue); }));
    w.apply_navigation_params(InspectRef{"concepts", "new_a.png"}, std::nullopt, "two");
    assert(wait_until([&] { return shows_pair(w, kGreen, kBlue); }));
    for (int saved = 2; saved < 4; ++saved) {
        keep_b();
        assert(wait_until([&] { return server.verdicts.size() == saved; }));
        assert(server.verdicts.last().contains(R"("worktree":"one")") && server.verdicts.last().contains("new_a.png"));
        w.reload_current();
        assert(wait_until([&] { return strip->state() == ScreenStatusStrip::State::Hidden; }));
    }

    // Local files have no ref. Coming back to the screen keeps what it says about them.
    w.load_local_pair(write_file(dir, "red.png", png(size, kRed)), dir.filePath("none.png"));
    assert(wait_until([&] { return strip->state() == ScreenStatusStrip::State::Error; }));
    w.reload_current();
    assert(strip->state() == ScreenStatusStrip::State::Error);
}

// The user moves on, or closes the screen, while a worker is still decoding.
void test_leaving_during_a_decode() {
    constexpr QSize old_size(640, 360);
    constexpr QSize new_size(320, 180);
    QTemporaryDir dir;
    const QString red = write_file(dir, "red.png", png(old_size, kRed));
    const QString blue = write_file(dir, "blue.png", png(old_size, kBlue));
    const QString green = write_file(dir, "green.png", png(new_size, kGreen));
    const QString yellow = write_file(dir, "yellow.png", png(new_size, kYellow));
    {
        InspectWidget w;
        w.resize(900, 600);
        w.show();
        decodes.clear();
        decodes.hold();
        w.load_local_pair(red, blue);
        assert(wait_until([] { return decodes.started() == 2; }));
        w.load_local_pair(green, yellow);
        decodes.release();
        assert(wait_until([&] { return decodes.count(new_size).first == 2 && shows_pair(w, kGreen, kYellow); }));
        QTest::qWait(50);
        assert(shows_pair(w, kGreen, kYellow));

        // An image set directly also replaces whatever was loading.
        decodes.clear();
        decodes.hold();
        w.load_local_pair(red, blue);
        assert(wait_until([] { return decodes.started() == 2; }));
        QImage a(new_size, QImage::Format_RGB32);
        QImage b(new_size, QImage::Format_RGB32);
        a.fill(kYellow);
        b.fill(kGreen);
        w.load_images_direct(a, b);
        decodes.release();
        assert(wait_until([&] { return decodes.count(old_size).first == 2; }));
        QTest::qWait(50);
        assert(shows_pair(w, kYellow, kGreen));
        assert(w.findChild<ScreenStatusStrip*>()->state() == ScreenStatusStrip::State::Hidden);
    }
    auto closing = std::make_unique<InspectWidget>();
    closing->show();
    decodes.clear();
    decodes.hold();
    closing->load_local_pair(red, blue);
    assert(wait_until([] { return decodes.started() == 2; }));
    std::thread later([] {
        std::this_thread::sleep_for(std::chrono::milliseconds(50));
        decodes.release();
    });
    closing.reset();
    later.join();
    QTest::qWait(50);
}

// Every mode, the flip and both sliders without the mouse. Keys go to whatever has the focus.
void test_every_mode_by_keyboard() {
    InspectWidget w;
    w.resize(900, 600);
    w.show();
    w.activateWindow();
    assert(QTest::qWaitForWindowActive(&w));
    w.set_blink_auto(false);
    QImage a(320, 180, QImage::Format_RGB32);
    QImage b(320, 180, QImage::Format_RGB32);
    a.fill(kRed);
    b.fill(kBlue);
    w.load_images_direct(a, b);
    auto* canvas = w.canvas();
    assert(wait_until([&] { return canvas->metrics().has_value(); }));
    auto* combo = w.findChild<QComboBox*>();
    auto* slider = w.findChild<QSlider*>();
    const auto press = [](Qt::Key key, Qt::KeyboardModifiers mods = Qt::NoModifier) {
        QWidget* target = QApplication::focusWidget();
        assert(target);
        QTest::keyClick(target, key, mods);
    };
    const auto pixel = [&](double across) {
        const QImage snap = grab_canvas(canvas);
        return snap.pixelColor(static_cast<int>(snap.width() * across), snap.height() * 3 / 5);
    };
    // Shift+Tab from the canvas is the way to the slider. Leaves it at its right-hand end.
    const auto move_slider = [&] {
        press(Qt::Key_Backtab, Qt::ShiftModifier);
        assert(QApplication::focusWidget() == slider);
        press(Qt::Key_Home);
        assert(canvas->swipe_ratio() == 0.0);
        press(Qt::Key_Right);
        assert(std::fabs(canvas->swipe_ratio() - 0.01) < 1e-9);
        press(Qt::Key_PageUp);
        assert(std::fabs(canvas->swipe_ratio() - 0.11) < 1e-9);
        press(Qt::Key_Left);
        assert(std::fabs(canvas->swipe_ratio() - 0.10) < 1e-9);
        press(Qt::Key_End);
        assert(canvas->swipe_ratio() == 1.0);
    };

    canvas->setFocus(Qt::TabFocusReason);
    std::vector<Mode> walked;
    for (size_t i = 0; i < all_modes().size(); ++i) {
        const Mode mode = canvas->mode();
        walked.push_back(mode);
        assert(mode == all_modes()[i].first);
        assert(combo->currentData().toString().toStdString() == mode_id(mode));
        switch (mode) {
            case Mode::Side:
                assert(looks_like(pixel(0.25), kRed) && looks_like(pixel(0.75), kBlue));
                break;
            case Mode::Swipe:
                assert(looks_like(pixel(0.25), kRed) && looks_like(pixel(0.75), kBlue));
                move_slider();
                assert(looks_like(pixel(0.75), kRed));
                break;
            case Mode::Blink:
                assert(looks_like(pixel(0.5), kRed));
                press(Qt::Key_Space);
                assert(canvas->blink_show_b() && looks_like(pixel(0.5), kBlue));
                press(Qt::Key_Space);
                assert(!canvas->blink_show_b() && looks_like(pixel(0.5), kRed));
                break;
            case Mode::Diff:
                assert(!looks_like(pixel(0.5), kRed) && !looks_like(pixel(0.5), kBlue));
                break;
            case Mode::Edges:
                assert(!looks_like(pixel(0.5), kRed) && !looks_like(pixel(0.5), kBlue));  // no edges here
                break;
            case Mode::Blend:
                assert(looks_like(pixel(0.5), kBlue));  // the slider is where Swipe left it
                move_slider();
                press(Qt::Key_Home);
                assert(looks_like(pixel(0.5), kRed));
                break;
            case Mode::AOnly: assert(looks_like(pixel(0.5), kRed)); break;
            case Mode::BOnly: assert(looks_like(pixel(0.5), kBlue)); break;
        }
        press(Qt::Key_BracketRight);
    }
    assert(walked.size() == 8);
    assert(canvas->mode() == Mode::Side);
    press(Qt::Key_BracketLeft);
    assert(canvas->mode() == Mode::BOnly);
}

// Canvas background follows theme_colors (velvet dark / parchment light) and updates dynamically on switch.
void test_canvas_follows_theme_polarity() {
    InspectWidget w;
    w.resize(800, 500);
    w.show();

    auto apply_theme = [&](const std::string& theme_id) {
        rp::dashboard::ThemeOptions opts;
        opts.theme_id = theme_id;
        w.setProperty("theme_id", QString::fromStdString(theme_id));
        w.setProperty(rp::dashboard::ui::kThemeColorsProperty, rp::dashboard::ui::theme_colors_map(opts));
        QEvent style_evt(QEvent::StyleChange);
        QApplication::sendEvent(w.canvas(), &style_evt);
        QApplication::processEvents();
    };

    auto sample_bg = [&]() {
        const QImage snap = grab_canvas(w.canvas());
        // Sample inside the left panel away from the top-left badge and center notice pill.
        return snap.pixelColor(snap.width() / 4, snap.height() - 24);
    };

    // 1. Velvet (dark): canvas uses dark surface_alt, not hardcoded white.
    apply_theme("velvet");
    const QColor velvet_expected = rp::dashboard::ui::theme_color(w.canvas(), QStringLiteral("surface_alt"));
    const QColor velvet_seen = sample_bg();
    assert(looks_like(velvet_seen, velvet_expected, 4));
    assert(qGray(velvet_seen.rgb()) < 64);

    // 2. Dynamic switch to Parchment (light): canvas updates immediately to light surface_alt.
    apply_theme("parchment");
    const QColor parchment_expected = rp::dashboard::ui::theme_color(w.canvas(), QStringLiteral("surface_alt"));
    const QColor parchment_seen = sample_bg();
    assert(looks_like(parchment_seen, parchment_expected, 4));
    assert(qGray(parchment_seen.rgb()) > 220);

    // 3. Dynamic switch back to Velvet (dark): returns to dark surface_alt.
    apply_theme("velvet");
    assert(looks_like(sample_bg(), velvet_expected, 4));
}

}  // namespace

int main(int argc, char** argv) {
  rp::dashboard::test::IsolatedSettings isolated_settings;
    if (qEnvironmentVariableIsEmpty("QT_QPA_PLATFORM")) {
        qputenv("QT_QPA_PLATFORM", "offscreen");
    }
    QApplication::setAttribute(Qt::AA_DontUseNativeDialogs);
    QApplication app(argc, argv);
    std::setlocale(LC_NUMERIC, "C");
    const std::pair<const char*, void (*)()> loading_tests[] = {
        {"4k", test_4k_pair_never_decodes_on_the_ui_thread},
        {"buttons", test_local_buttons_decode_on_a_worker},
        {"late", test_late_replies_are_dropped},
        {"one-side", test_one_side_late_or_missing},
        {"leaving", test_leaving_during_a_decode},
        {"keyboard", test_every_mode_by_keyboard},
        {"theme", test_canvas_follows_theme_polarity},
    };
    // An argument picks one of these; ctest gives none and runs everything.
    for (const auto& [name, test] : loading_tests)
        if (argc < 2 || qstrcmp(argv[1], name) == 0) test();
    if (argc > 1) return 0;

    rp::dashboard::ApiClient api(rp::dashboard::ApiTarget{
        rp::dashboard::validate_control_url("http://127.0.0.1:1").url, {}});
    InspectWidget w;
    w.set_api_client(&api);
    w.resize(640, 480);
    w.show();
    QApplication::processEvents();

    // Differing synthetic pair:
    // Image A: rich warm red background + white square in upper-left (y=12..36, x=15..45).
    // Image B: rich cool blue background + white square in upper-right (y=12..36, x=75..105).
    // The lower band (y=48..72) is pure solid red in A and pure solid blue in B.
    QImage a(120, 80, QImage::Format_RGBA8888);
    QImage b(120, 80, QImage::Format_RGBA8888);
    a.fill(QColor(210, 45, 40));
    b.fill(QColor(40, 85, 220));
    for (int y = 12; y < 36; ++y) {
        for (int x = 15; x < 45; ++x) a.setPixelColor(x, y, QColor(245, 245, 245));
        for (int x = 75; x < 105; ++x) b.setPixelColor(x, y, QColor(245, 245, 245));
    }

    bool ready = false;
    QObject::connect(w.canvas(), &InspectCanvasWidget::metrics_updated, &w, [&](const QString& text) {
        ready = text.contains("MAE");
    });
    auto wait_for_metrics = [&] {
        QElapsedTimer clock;
        clock.start();
        while (!ready && clock.elapsed() < 5000) QApplication::processEvents();
        assert(ready);
    };
    w.load_images_direct(a, b, InspectRef{"concepts", "a.png"}, InspectRef{"concepts", "b.png"});
    wait_for_metrics();
    assert(w.metrics().has_value());
    const auto initial_mae = w.metrics()->mae;
    assert(w.metrics()->mae > 50.0);

    auto* canvas = w.canvas();
    const int cw = canvas->width();
    const int ch = canvas->height();
    assert(cw >= 320 && ch >= 200);
    // Sample Y in the pure solid lower band (avoids badges at top and white squares in upper half).
    const int sample_y = static_cast<int>(ch * 0.72);

    // 1. Side-by-side: left panel shows warm red (A), right panel shows cool blue (B).
    w.set_mode(Mode::Side);
    {
        const QImage snap = grab_canvas(canvas);
        const QColor left_px = snap.pixelColor(cw / 4, sample_y);
        const QColor right_px = snap.pixelColor((cw * 3) / 4, sample_y);
        assert(left_px.red() > left_px.blue() + 100);
        assert(right_px.blue() > right_px.red() + 100);
    }

    // 2. Swipe: left of divider shows A (red), right of divider shows B (blue),
    //    and dragging the divider on the canvas actually moves split_x & updates pixels!
    w.set_mode(Mode::Swipe);
    canvas->set_swipe_ratio(0.5);
    {
        const QImage snap = grab_canvas(canvas);
        const QColor left_px = snap.pixelColor(cw / 4, sample_y);
        const QColor right_px = snap.pixelColor((cw * 3) / 4, sample_y);
        assert(left_px.red() > left_px.blue() + 100);
        assert(right_px.blue() > right_px.red() + 100);
    }
    {
        // Drag divider from 50% to 75% using real QMouseEvent press/move/release.
        const QPointF start(canvas->swipe_split_x(), ch / 2.0);
        const QPointF end(cw * 0.75, ch / 2.0);
        QMouseEvent press(QEvent::MouseButtonPress, start, start, Qt::LeftButton, Qt::LeftButton, Qt::NoModifier);
        QMouseEvent move(QEvent::MouseMove, end, end, Qt::NoButton, Qt::LeftButton, Qt::NoModifier);
        QMouseEvent release(QEvent::MouseButtonRelease, end, end, Qt::LeftButton, Qt::NoButton, Qt::NoModifier);
        QApplication::sendEvent(canvas, &press);
        QApplication::sendEvent(canvas, &move);
        QApplication::sendEvent(canvas, &release);
        assert(std::fabs(canvas->swipe_ratio() - 0.75) < 0.03);
        const QImage snap = grab_canvas(canvas);
        // At 62% width (between old 50% and new 75%), pixel must now be A (red), not B (blue)!
        const QColor mid_right = snap.pixelColor(static_cast<int>(cw * 0.62), sample_y);
        assert(mid_right.red() > mid_right.blue() + 100);
    }

    // 3. Blink: set_mode(Mode::Blink) starts the interval timer and automatically flips pixels between A and B.
    w.set_blink_interval_ms(100);
    w.set_mode(Mode::Blink);
    assert(w.blink_timer_active());
    canvas->set_blink_show_b(false);
    const QColor blink_a = grab_canvas(canvas).pixelColor(cw / 2, sample_y);
    assert(blink_a.red() > blink_a.blue() + 100);
    {
        // Wait for the real QTimer interval to fire and flip Blink from A -> B.
        QEventLoop loop;
        QObject::connect(canvas, &InspectCanvasWidget::blink_toggled, &loop, &QEventLoop::quit);
        QTimer::singleShot(1000, &loop, &QEventLoop::quit);
        loop.exec();
    }
    assert(canvas->blink_show_b());
    const QColor blink_b = grab_canvas(canvas).pixelColor(cw / 2, sample_y);
    assert(blink_b.blue() > blink_b.red() + 100);
    w.pause_for_deactivation();
    assert(!w.blink_timer_active());
    w.resume_for_activation();
    assert(w.blink_timer_active());

    // 4. Difference: both Heatmap and Amplified Abs Diff produce hot non-background diff pixels.
    w.set_mode(Mode::Diff);
    assert(!w.blink_timer_active());
    w.set_diff_style(DiffStyle::Heatmap);
    w.set_diff_gain(4);
    wait_for_metrics();
    {
        const QImage snap = grab_canvas(canvas);
        const QColor center = snap.pixelColor(cw / 2, sample_y);
        // Large RGB diff (|210-40|=170, |40-220|=180) at 4x gain saturates red!
        assert(center.red() > 220 && center.blue() < 30);
    }
    w.set_diff_style(DiffStyle::AbsDiff);
    w.set_diff_gain(1);
    wait_for_metrics();
    assert(initial_mae == w.metrics()->mae);
    {
        const QImage snap = grab_canvas(canvas);
        const QColor center = snap.pixelColor(cw / 2, sample_y);
        // |210-40|=170 R, |45-85|=40 G, |40-220|=180 B at 1x gain.
        assert(center.red() > 140 && center.blue() > 150 && center.green() < 80);
    }

    // 5. Edges: Overlay shows cyan on A's square edge and coral on B's square edge.
    w.set_mode(Mode::Edges);
    w.set_edge_style(EdgeStyle::Overlay);
    wait_for_metrics();
    {
        const QImage snap = grab_canvas(canvas);
        int cyan_hits = 0;
        int coral_hits = 0;
        for (int y = 40; y < ch - 20; y += 2) {
            for (int x = 10; x < cw - 10; x += 2) {
                const QColor c = snap.pixelColor(x, y);
                if (c.blue() > c.red() + 80 && c.green() > c.red() + 80) ++cyan_hits;
                if (c.red() > c.green() + 80 && c.red() > c.blue() + 60) ++coral_hits;
            }
        }
        assert(cyan_hits > 10 && coral_hits > 10);
    }

    w.set_mode(Mode::Blend);
    for (double ratio : {0., .25, .5, .75, 1.}) {
        canvas->set_swipe_ratio(ratio);
        const auto color = grab_canvas(canvas).pixelColor(cw / 2, sample_y);
        assert(color.alpha() == 255 && std::abs(color.red() - (210 - ratio * 170)) < 3);
    }
    w.set_mode(Mode::Side);
    return 0;
}

#include "inspect_gui_smoke_test.moc"
