// Offscreen GUI smoke for the native Blind screen (#230).

#include <QApplication>
#include <QColor>
#include <QComboBox>
#include <QGroupBox>
#include <QImage>
#include <QLineEdit>
#include <QListWidget>
#include <QMouseEvent>
#include <QPixmap>
#include <QPushButton>
#include <QShortcut>
#include <QTabWidget>
#include <QTextEdit>
#include <QVBoxLayout>
#include <QWheelEvent>
#include <iostream>
#include <string>

#include "support/isolated_settings.hpp"
#include "screens/blind/register.hpp"
#include "screens/blind/blind_screen.hpp"

#if defined(QT_NETWORK_LIB) && defined(RP_DASHBOARD_HAS_API_CLIENT) && RP_DASHBOARD_HAS_API_CLIENT
#include <QBuffer>
#include <QCryptographicHash>
#include <QElapsedTimer>
#include <QGraphicsPixmapItem>
#include <QImage>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLineF>
#include <QThread>
#include <memory>

#include "screens/ca_tasks/fake_control.hpp"

namespace {
using rp::dashboard::blind::BlindWidget;
using rp::dashboard::blind::Choice;

template <class Predicate>
bool until(Predicate done, int limit = 4000) {
  QElapsedTimer timer;
  timer.start();
  while (!done() && timer.elapsed() < limit) {
    QApplication::processEvents(QEventLoop::AllEvents, 10);
    QThread::msleep(1);
  }
  return done();
}

QString number(int n) { return QString::number(n).rightJustified(2, '0'); }

QByteArray composite(int id) {
  QImage png(32, 12, QImage::Format_RGB32);
  png.fill(QColor(id, 0, 0));
  for (int x = 16; x < png.width(); ++x)
    for (int y = 0; y < png.height(); ++y) png.setPixelColor(x, y, QColor(0, id, 0));
  QByteArray data;
  QBuffer buffer(&data);
  buffer.open(QIODevice::WriteOnly);
  png.save(&buffer, "PNG");
  return data;
}

bool showing(QGraphicsView* view, int id) {
  const auto items = view->scene()->items();
  if (items.size() != 1) return false;
  auto* pix = qgraphicsitem_cast<QGraphicsPixmapItem*>(items.first());
  if (!pix) return false;
  const auto image = pix->pixmap().toImage();
  return image.size() == QSize(32, 12) && image.pixelColor(4, 4) == QColor(id, 0, 0) &&
         image.pixelColor(20, 4) == QColor(0, id, 0);
}

bool inspect_pair_session() {
  rp::dashboard::test::FakeControl control;
  if (!control.port()) return false;
  QImage large(3656, 1600, QImage::Format_RGB32);
  large.fill(Qt::darkBlue);
  QByteArray png;
  QBuffer buffer(&png);
  if (!buffer.open(QIODevice::WriteOnly) || !large.save(&buffer, "PNG")) return false;
  control.reply("GET /blind/detail", 200, R"({"pack":"detail","pairs":["01","02"]})");
  control.reply("GET /blind/detail/review?reviewer=Test", 200, R"({"exists":false,"picks":{}})");
  control.reply("GET /blind/detail/pair?n=01", 200, png);
  control.reply("GET /blind/detail/pair?n=02", 200, composite(32));
  BlindWidget widget;
  widget.set_api(control.make_client(&control));
  for (auto* editor : widget.findChildren<QLineEdit*>())
    if (editor->placeholderText() == "reviewer name") editor->setText("Test");
  widget.resize(900, 700);
  widget.show();
  widget.set_packs({"detail"}, "detail");
  auto* view = widget.findChild<QGraphicsView*>("blindPair");
  if (!view || !until([&] { return view->sceneRect().width() == large.width(); })) return false;
  auto* port = view->viewport();
  const auto point = port->rect().center() + QPoint(48, 0);
  auto mouse = [&](QEvent::Type type, QPoint pos) {
    QMouseEvent event(type, QPointF(pos), QPointF(port->mapToGlobal(pos)),
                      type == QEvent::MouseMove ? Qt::NoButton : Qt::LeftButton,
                      type == QEvent::MouseButtonRelease ? Qt::NoButton : Qt::LeftButton,
                      Qt::NoModifier);
    QApplication::sendEvent(port, &event);
  };
  auto scroll = [&](int delta) {
    QWheelEvent event(QPointF(point), QPointF(port->mapToGlobal(point)), {}, QPoint(0, delta),
                      Qt::NoButton, Qt::NoModifier, Qt::NoScrollPhase, false);
    QApplication::sendEvent(port, &event);
  };
  const auto fit = view->transform().m11();
  const auto native = 1.0 / view->devicePixelRatioF();
  const auto detail = view->mapToScene(point);
  mouse(QEvent::MouseButtonDblClick, point);
  if (fit >= native || !qFuzzyCompare(view->transform().m11(), native) ||
      QLineF(detail, view->mapToScene(point)).length() > 2 / native) return false;
  scroll(120);
  if (view->transform().m11() <= native ||
      QLineF(detail, view->mapToScene(point)).length() > 4 / native) return false;
  mouse(QEvent::MouseButtonPress, point);
  mouse(QEvent::MouseMove, point + QPoint(40, 0));
  mouse(QEvent::MouseButtonRelease, point + QPoint(40, 0));
  if (view->mapToScene(point).x() >= detail.x() - 10) return false;
  scroll(12000);
  if (!qFuzzyCompare(view->transform().m11(), native * 16)) return false;
  mouse(QEvent::MouseButtonDblClick, point);
  if (!qFuzzyCompare(view->transform().m11(), fit)) return false;
  scroll(120);
  scroll(-12000);
  if (!qFuzzyCompare(view->transform().m11(), fit)) return false;
  mouse(QEvent::MouseButtonDblClick, point);
  widget.select_next_pair();
  return until([&] { return showing(view, 32); }) && view->dragMode() == QGraphicsView::NoDrag &&
         view->transform().m11() > native && widget.picks().empty();
}

bool confluence_session() {
  rp::dashboard::test::FakeControl control;
  if (!control.port()) return false;
  auto* api = control.make_client(&control);
  const QByteArray base = "/blind/confluence-left-01";
  const QByteArray draft = "GET " + base + "/review?reviewer=Test";
  control.reply("GET " + base, 200, R"({"pack":"confluence-left-01","pairs":["01","02"]})");
  control.reply(draft, 200, R"({"exists":false,"criteria":["legacy"],"picks":{}})");
  control.reply("GET " + base + "/pair?n=01", 200, composite(31));
  control.reply("GET " + base + "/pair?n=02", 200, composite(32));
  control.reply("POST " + base + "/review", 200, R"({"submitted":false})");
  std::unique_ptr<BlindWidget> widget;
  QComboBox *overall = nullptr, *identity = nullptr, *wardrobe = nullptr, *placement = nullptr;
  QGraphicsView* canvas = nullptr;
  auto start = [&] {
    widget = std::make_unique<BlindWidget>();
    widget->set_api(api);
    for (auto* editor : widget->findChildren<QLineEdit*>())
      if (editor->placeholderText() == "reviewer name") editor->setText("Test");
    widget->set_packs({"confluence-left-01"}, "confluence-left-01");
    widget->resize(900, 700);
    widget->show();
    canvas = widget->findChild<QGraphicsView*>("blindPair");
    if (!canvas || !until([&] { return showing(canvas, 31); })) return false;
    overall = widget->findChild<QComboBox*>("blindChoice");
    identity = widget->findChild<QComboBox*>("identity");
    wardrobe = widget->findChild<QComboBox*>("wardrobe");
    placement = widget->findChild<QComboBox*>("side_placement");
    auto* hint = widget->findChild<QLabel*>("blindTarget");
    return overall && identity && wardrobe && placement && hint && hint->isVisible() &&
           hint->text().contains("indigo should be on your left") &&
           widget->minimumSizeHint().width() < 900;
  };
  if (!start() || identity->isEnabled() || !widget->picks().empty()) return false;
  overall->setCurrentIndex(static_cast<int>(Choice::Right));
  if (!identity->isEnabled() || !widget->picks().at("01").criteria.empty()) return false;
  identity->setCurrentText("Left");
  wardrobe->setCurrentText("Neither");
  wardrobe->setCurrentIndex(0);
  placement->setCurrentText("Cannot tell");
  widget->select_next_pair();
  if (!until([&] { return showing(canvas, 32); }) ||
      identity->currentIndex() != 0 || placement->isEnabled()) return false;
  overall->setCurrentIndex(static_cast<int>(Choice::Left));
  // Recover unsaved edits after a restart, then recover the server draft.
  auto restored = [&] {
    return start() && widget->picks().size() == 2 && identity->currentText() == "Left" &&
           wardrobe->currentIndex() == 0 && placement->currentText() == "Cannot tell" &&
           overall->currentText() == "Right";
  };
  if (!restored()) return false;
  auto last_post = [&] {
    QJsonObject data;
    for (const auto& req : control.seen())
      if (req.method == "POST" && req.target == base + "/review")
        data = QJsonDocument::fromJson(req.body).object();
    return data;
  };
  widget->trigger_save_draft();
  if (!until([&] { return control.count("POST", base + "/review") == 1 &&
                          identity->isEnabled(); })) return false;
  auto saved = last_post();
  const auto picks = saved["picks"].toObject();
  const QJsonObject expected{{"identity", "left"}, {"side_placement", "cannot_tell"}};
  if (saved["submit"].toBool() ||
      saved["criteria"].toArray() != QJsonArray{"legacy", "identity", "wardrobe", "cel_edges", "side_placement"} ||
      picks["01"].toObject()["criteria"].toObject() != expected ||
      !picks["02"].toObject()["criteria"].toObject().isEmpty()) return false;
  saved.insert("exists", true);
  control.reply(draft, 200, QJsonDocument(saved).toJson());
  if (!restored()) return false;
  control.reply("POST " + base + "/review", 200, R"({"submitted":true})");
  widget->trigger_submit();
  if (!until([&] { return control.count("POST", base + "/review") == 2 &&
                          last_post()["submit"].toBool() && !identity->isEnabled(); })) return false;
  return last_post()["picks"].toObject() == picks &&
         last_post()["criteria"].toArray() == saved["criteria"].toArray();
}

bool blind_session() {
  rp::dashboard::test::FakeControl control;
  if (!control.port()) return false;
  auto* api = control.make_client(&control);
  control.reply("GET /blind", 200, R"({"packs":["day","night"]})");
  QJsonArray pairs;
  for (int i = 1; i <= 20; ++i) {
    pairs.append(number(i));
    control.reply("GET /blind/day/pair?n=" + number(i).toUtf8(), 200, composite(i));
  }
  for (const auto& pack : {QByteArray("day"), QByteArray("night")}) {
    const QJsonObject info{{"pack", QString::fromUtf8(pack)}, {"pairs", pairs}};
    control.reply("GET /blind/" + pack, 200, QJsonDocument(info).toJson());
    control.reply("GET /blind/" + pack + "/review?reviewer=Test", 200,
                  R"({"exists":false,"submitted":false,"criteria":[],"picks":{}})");
  }
  control.reply("GET /blind/night/pair?n=01", 200, composite(101));
  control.reply("GET /blind/night/pair?n=02", 200, composite(102));
  control.reply("POST /blind/day/review", 200, R"({"submitted":false})");

  std::unique_ptr<BlindWidget> widget;
  QLineEdit* reviewer = nullptr;
  QLineEdit* note = nullptr;
  QPushButton* reveal = nullptr;
  QComboBox* choice = nullptr;
  QComboBox* packs = nullptr;
  QCheckBox* wrong = nullptr;
  QGraphicsView* canvas = nullptr;
  QListWidget* list = nullptr;
  auto start = [&] {
    widget = std::make_unique<BlindWidget>();
    widget->set_api(api);
    reviewer = nullptr;
    note = nullptr;
    reveal = nullptr;
    choice = nullptr;
    wrong = nullptr;
    for (auto* editor : widget->findChildren<QLineEdit*>()) {
      if (editor->placeholderText() == "reviewer name") reviewer = editor;
      if (editor->placeholderText() == "note (optional)") note = editor;
    }
    for (auto* button : widget->findChildren<QPushButton*>())
      if (button->text() == "Reveal") reveal = button;
    for (auto* box : widget->findChildren<QComboBox*>())
      if (box->itemText(0) == "Left") choice = box;
    for (auto* flag : widget->findChildren<QCheckBox*>())
      if (flag->text() == "Wrong for this character") wrong = flag;
    canvas = widget->findChild<QGraphicsView*>("blindPair");
    if (!reviewer || !note || !reveal || !choice || !wrong || !canvas) return false;
    reviewer->setText("Test");
    widget->resize(950, 700);
    widget->show();
    widget->reload_packs();
    if (!until([&] { return showing(canvas, 1) && choice->isEnabled(); })) return false;
    packs = nullptr;
    list = nullptr;
    for (auto* box : widget->findChildren<QComboBox*>())
      if (box->itemText(0) == "day") packs = box;
    for (auto* rows : widget->findChildren<QListWidget*>())
      if (rows->count() == 20) list = rows;
    return list && packs;
  };
  if (!start() || note->isEnabled() || wrong->isEnabled()) return false;

  // Make each even reply arrive after the next requested odd one, then revisit it.
  constexpr int hold = 120;
  auto settle = [] {
    QElapsedTimer timer;
    timer.start();
    until([&] { return timer.elapsed() > hold + 60; });
  };
  auto delay = [&](const QByteArray& path, int row) {
    const int seen = control.count("GET", path);
    control.delay("GET " + path, hold);
    list->setCurrentRow(row);
    const bool waiting = until([&] { return control.count("GET", path) > seen; });
    control.delay("GET " + path, 0);
    return waiting && !choice->isEnabled();
  };
  auto pick = [&](int id) {
    const auto key = number(id).toStdString();
    if (!until([&] { return showing(canvas, id) && choice->isEnabled(); })) return false;
    if (widget->current_pair_id() != key) return false;
    choice->setCurrentIndex(static_cast<int>(Choice::Right));
    if (!note->isEnabled() || !wrong->isEnabled()) return false;
    wrong->setChecked(id == 2);
    const auto& picks = widget->picks();
    const auto digest = QCryptographicHash::hash(composite(id), QCryptographicHash::Sha256);
    return picks.count(key) && picks.at(key).sha256 == digest.toHex().toStdString() &&
           picks.at(key).choice == Choice::Right && picks.at(key).wrong_for_character == (id == 2);
  };
  QJsonObject first_ten;
  if (!pick(1) || reveal->isEnabled()) return false;
  widget->trigger_reveal();  // A local-only pick cannot be locked out by Reveal.
  for (int i = 2; i <= 20; i += 2) {
    if (i != 10 && i != 20) {
      if (!delay("/blind/day/pair?n=" + number(i).toUtf8(), i - 1)) return false;
      widget->select_next_pair();
      if (!pick(i + 1)) return false;
      settle();
      if (!showing(canvas, i + 1)) return false;
    }
    list->setCurrentRow(i - 1);
    if (!pick(i)) return false;
    if (i == 10) {
      widget->trigger_save_draft();
      if (!until([&] { return control.count("POST", "/blind/day/review") == 1 &&
                              choice->isEnabled(); })) return false;
      QJsonObject saved;
      for (const auto& req : control.seen())
        if (req.method == "POST" && req.target == "/blind/day/review")
          saved = QJsonDocument::fromJson(req.body).object();
      if (saved.value("picks").toObject().size() != 10 || saved.value("submit").toBool()) return false;
      first_ten = saved.value("picks").toObject();
      saved.insert("exists", true);
      saved.insert("submitted", false);
      control.reply("GET /blind/day/review?reviewer=Test", 200, QJsonDocument(saved).toJson());
      widget.reset();
      if (!start() || widget->picks().size() != 10) return false;
      list->setCurrentRow(1);
      if (!until([&] { return showing(canvas, 2); }) || !wrong->isChecked() ||
          choice->currentIndex() != static_cast<int>(Choice::Right)) return false;
      list->setCurrentRow(10);
      if (!pick(11)) return false;
      // No successful save for the eleventh choice. Reload only the ten
      // acknowledged rows from control and the last one from local recovery.
      control.reply("POST /blind/day/review", 503, R"({"error":"offline"})");
      widget->trigger_save_draft();
      if (!until([&] { return control.count("POST", "/blind/day/review") == 2 &&
                              choice->isEnabled(); })) return false;
      widget.reset();
      if (!start() || reveal->isEnabled() || widget->picks().size() != 11 ||
          widget->picks().at("11").choice != Choice::Right) return false;
    }
  }
  if (widget->picks().size() != 20) return false;
  control.reply("POST /blind/day/review", 200, R"({"submitted":false})");
  widget->trigger_save_draft();
  if (!until([&] { return control.count("POST", "/blind/day/review") == 3 &&
                          choice->isEnabled(); })) return false;
  QJsonObject last;
  for (const auto& req : control.seen())
    if (req.method == "POST" && req.target == "/blind/day/review")
      last = QJsonDocument::fromJson(req.body).object();
  const auto final_picks = last.value("picks").toObject();
  if (final_picks.size() != 20 || last.value("submit").toBool()) return false;
  for (auto it = first_ten.begin(); it != first_ten.end(); ++it)
    if (final_picks.value(it.key()) != it.value()) return false;
  control.reply("POST /blind/day/review", 200, R"({"submitted":true})");
  widget->trigger_submit();
  if (!until([&] { return control.count("POST", "/blind/day/review") == 4 &&
                          reviewer->isEnabled() && !choice->isEnabled(); })) return false;
  for (const auto& req : control.seen())
    if (req.method == "POST" && req.target == "/blind/day/review")
      last = QJsonDocument::fromJson(req.body).object();
  if (!last.value("submit").toBool() || last.value("picks").toObject() != final_picks) return false;
  if (control.count("POST", "/blind/day/reveal") || !reveal->isEnabled() ||
      note->isEnabled() || wrong->isEnabled()) return false;
  for (auto* view : widget->findChildren<QTextEdit*>()) {
    if (view->objectName() == "blindPooledResults") {
      if (view->toPlainText() != "Pooled results stay hidden until reveal.") return false;
      if (view->toPlainText().contains("variantA") || view->toPlainText().contains("baseline"))
        return false;
    } else if (!view->toPlainText().isEmpty()) {
      return false;
    }
  }
  const QByteArray stats = "/research/bench/blind/";
  const QByteArray board = stats + "leaderboard?pack=day";
  const QByteArray next = stats + "next-pair?pack=day";
  const QByteArray verdicts = stats + "verdicts";
  if (control.count("GET", board) || control.count("GET", next) ||
      control.count("GET", verdicts)) return false;
  control.reply("GET " + board, 200, R"({
    "pack":"day","revealed":true,"reviewers":["alice","bob"],"pairs":2,"ties":0,
    "n_outcomes":4,"mle_exists":true,"connected":true,"separated":[],"unrated":[],
    "leaderboard":[
      {"item":"baseline","rating":0.0,"ci95":[-13.354211568571484,13.26552908227499],"wins":2,"losses":2,"estimable":true},
      {"item":"variantA","rating":0.0,"ci95":[-18.945709076808928,18.945709076808928],"wins":1,"losses":1,"estimable":true},
      {"item":"variantB","rating":0.0,"ci95":[-18.94570907680893,18.94570907680893],"wins":1,"losses":1,"estimable":true}
    ]})");
  control.reply("GET " + next, 200, R"({
    "pack":"day",
    "next_pair":{"left":"variantA","right":"variantB","gain":46.720833,
                 "reason":"max p(1-p)*(var_left+var_right) plus few-votes exploration"}
  })");
  control.reply("GET " + verdicts, 200, R"({
    "lines":3,"files":2,"verdicts":{"keep":1,"maybe":1,"reject":0},
    "per_root":{"clips":1,"concepts":1},"scored":1,"mean_score":4.0
  })");
  control.reply("POST /blind/day/reveal", 200, R"({"pack":"day","note":"identity unlocked"})");
  widget->trigger_reveal();
  if (!until([&] {
        const auto pooled = widget->pooled_results_text();
        bool revealed = false;
        for (auto* view : widget->findChildren<QTextEdit*>())
          if (view->objectName() != "blindPooledResults" &&
              view->toPlainText().contains("identity unlocked"))
            revealed = true;
        return revealed && pooled.contains("Pooled results · 4 comparisons") &&
               pooled.contains("baseline · 2 wins, 2 losses · 0.00") &&
               pooled.contains("variantA · 1 wins, 1 losses · 0.00") &&
               pooled.contains("Suggested comparison · variantA vs variantB") &&
               pooled.contains("Library verdicts · 2 files · keep 1 · maybe 1 · reject 0");
      }) || choice->isEnabled()) return false;
  // Both packs have pair 01. The old reply cannot replace the new pack's canvas.
  if (!delay("/blind/day/pair?n=01", 0)) return false;
  packs->setCurrentText("night");
  if (!until([&] { return showing(canvas, 101); })) return false;
  settle();
  if (!showing(canvas, 101) || !widget->picks().empty()) return false;
  // A new session clears the reviewer and discards a pending image.
  if (!delay("/blind/night/pair?n=02", 1)) return false;
  auto session = api->auth();
  session.authorization_header = "Bearer synthetic-test-session";
  api->set_session(session);
  settle();
  return reviewer->text().isEmpty() && !choice->isEnabled() &&
         widget->picks().empty() && canvas->scene()->items().empty();
}

bool forwarded_pack() {
  rp::dashboard::test::FakeControl control;
  if (!control.port()) return false;
  auto* api = control.make_client(&control);
  control.reply("GET /blind", 200, R"({"packs":["day","night"]})");
  for (const auto& pack : {QByteArray("day"), QByteArray("night")}) {
    const QJsonObject info{{"pack", QString::fromUtf8(pack)}, {"pairs", QJsonArray{"01"}}};
    control.reply("GET /blind/" + pack, 200, QJsonDocument(info).toJson());
    for (const auto& reviewer : {QByteArray("Test"), QByteArray("Other")}) {
      control.reply("GET /blind/" + pack + "/review?reviewer=" + reviewer,
                    200, R"({"exists":false,"submitted":false,"criteria":[],"picks":{}})");
    }
  }
  control.reply("GET /blind/day/pair?n=01", 200, composite(1));
  control.reply("GET /blind/night/pair?n=01", 200, composite(101));

  // Exercise the real screen activation route. Each widget restart also
  // creates a new API client using the same account and control endpoint.
  QWidget parent;
  rp::dashboard::ScreenContext ctx;
  ctx.api = api;
  auto create = [&](const QString& name) {
    auto screen = rp::dashboard::blind::create_blind_screen(&parent);
    screen->attach(ctx);
    for (auto* field : screen->widget()->findChildren<QLineEdit*>())
      if (field->placeholderText() == "reviewer name") field->setText(name);
    return screen;
  };
  auto screen = create("Test");
  auto* widget = qobject_cast<BlindWidget*>(screen->widget());
  auto* tabs = widget->findChild<QTabWidget*>();
  auto* canvas = widget->findChild<QGraphicsView*>("blindPair");
  if (!tabs || !canvas) return false;
  tabs->setCurrentIndex(1);
  screen->on_activated({"blind", {{"pack", "night"}}});
  if (!until([&] { return showing(canvas, 101); }) || tabs->currentIndex() != 0 ||
      control.count("GET", "/blind/day")) return false;
  QComboBox* choice = nullptr;
  for (auto* box : widget->findChildren<QComboBox*>())
    if (box->itemText(0) == "Left") choice = box;
  if (!choice || !choice->isEnabled()) return false;
  choice->setCurrentIndex(static_cast<int>(Choice::Left));
  if (widget->picks().size() != 1) return false;
  screen->on_activated({"blind", {{"pack", "day"}}});
  if (!until([&] { return showing(canvas, 1); }) || !widget->picks().empty()) return false;
  screen->on_activated({"blind", {{"pack", "night"}}});
  if (!until([&] { return showing(canvas, 101); }) || widget->picks().size() != 1) return false;
  const int requests = control.count("GET", "/blind/day");
  screen->on_activated({"blind", {{"pack", "absent"}}});
  const auto* strip = widget->findChild<rp::dashboard::common::ScreenStatusStrip*>();
  if (!strip || !until([&] { return strip->text().contains("unavailable"); }) ||
      !canvas->scene()->items().empty() || choice->isEnabled() ||
      control.count("GET", "/blind/day") != requests ||
      control.count("GET", "/blind/absent")) return false;
  screen->on_activated({"blind", {{"pack", "day"}}});
  if (!until([&] { return showing(canvas, 1); }) || !strip->text().isEmpty()) return false;

  auto restored_count = [&](const QString& reviewer, int expected, size_t count,
                            const std::string& account = {}) {
    ctx.api = control.make_client(&control);
    if (!account.empty()) {
      auto session = ctx.api->auth();
      session.account_name = account;
      ctx.api->set_session(session);
    }
    auto restarted = create(reviewer);
    auto* current = qobject_cast<BlindWidget*>(restarted->widget());
    auto* view = current->findChild<QGraphicsView*>("blindPair");
    restarted->on_activated({"blind", {{"pack", "night"}}});
    return until([&] { return showing(view, expected); }) && current->picks().size() == count;
  };
  if (!restored_count("Other", 101, 0) || !restored_count("Test", 101, 0, "another-account") ||
      !restored_count("Test", 101, 1)) return false;
  // Same public pair ID with replaced bytes cannot inherit the saved pick.
  control.reply("GET /blind/night/pair?n=01", 200, composite(201));
  if (!restored_count("Test", 201, 0)) return false;
  // The server maps Test. and Test to the same filename. Never load or overwrite
  // the other reviewer's draft when the returned name differs.
  control.reply("GET /blind/night/review?reviewer=Test.", 200,
                R"({"reviewer":"Test","exists":true,"picks":{"01":{"choice":"left","sha256":"old"}}})");
  const int images = control.count("GET", "/blind/night/pair?n=01");
  auto alias = create("Test.");
  auto* blocked = qobject_cast<BlindWidget*>(alias->widget());
  const auto* warning = blocked->findChild<rp::dashboard::common::ScreenStatusStrip*>();
  const auto* overall = blocked->findChild<QComboBox*>("blindChoice");
  alias->on_activated({"blind", {{"pack", "night"}}});
  if (!warning || !overall || !until([&] { return warning->text().contains("another reviewer"); }) ||
      overall->isEnabled() || !blocked->picks().empty()) return false;
  blocked->trigger_save_draft();
  blocked->trigger_submit();
  QApplication::processEvents();
  if (control.count("GET", "/blind/night/pair?n=01") != images) return false;
  return !control.count("POST", "/blind/night/review") &&
         !control.count("POST", "/blind/night/reveal");
}

bool pooled_empty_and_hidden() {
  rp::dashboard::test::FakeControl control;
  if (!control.port()) return false;
  auto* api = control.make_client(&control);
  control.reply("GET /blind", 200, R"({"packs":["empty"]})");
  control.reply("GET /blind/empty", 200,
                R"({"pack":"empty","pairs":["01"],"reviewers":[{"name":"Test","submitted":true}],"revealed":true})");
  control.reply("GET /blind/empty/pair?n=01", 200, composite(1));
  control.reply("GET /blind/empty/reveal", 200,
                R"({"pairs":[],"counts":{},"reviewers":["Test"],"csv":"","note":"already revealed"})");
  const QByteArray board = "/research/bench/blind/leaderboard?pack=empty";
  const QByteArray next = "/research/bench/blind/next-pair?pack=empty";
  const QByteArray verdicts = "/research/bench/blind/verdicts";
  control.reply("GET " + board, 200, R"({
    "pack":"empty","revealed":true,"reviewers":["alice"],"pairs":2,"ties":2,
    "n_outcomes":0,"mle_exists":false,"connected":true,"separated":[],
    "unrated":["baseline","variantA","variantB"],
    "leaderboard":[
      {"item":"baseline","rating":0.0,"ci95":[0.0,0.0],"wins":0,"losses":0,"estimable":false},
      {"item":"variantA","rating":0.0,"ci95":[0.0,0.0],"wins":0,"losses":0,"estimable":false},
      {"item":"variantB","rating":0.0,"ci95":[0.0,0.0],"wins":0,"losses":0,"estimable":false}
    ]})");
  control.reply("GET " + next, 200, R"({"pack":"empty","next_pair":null})");
  control.reply("GET " + verdicts, 200, R"({
    "lines":0,"files":0,"verdicts":{"keep":0,"maybe":0,"reject":0},
    "per_root":{},"scored":0,"mean_score":null
  })");

  BlindWidget widget;
  widget.set_api(api);
  widget.resize(950, 700);
  widget.show();
  widget.reload_packs();
  if (!until([&] {
        const auto pooled = widget.pooled_results_text();
        return pooled.contains("No pooled comparisons yet.") &&
               pooled.contains("baseline · 0 wins, 0 losses · Not enough comparisons") &&
               pooled.contains("No further comparison suggested.") &&
               pooled.contains("No library verdicts yet.");
      })) return false;
  return control.count("GET", board) == 1 && control.count("GET", next) == 1 &&
         control.count("GET", verdicts) == 1;
}

// Win reasons, end to end against a fake server: chips appear only after a winning pick is logged,
// belong to that sheet although the next one is already loaded, and reject-all offers none.
bool win_reasons_session() {
  using rp::dashboard::blind::BestOfFourWidget;
  rp::dashboard::test::FakeControl control;
  if (!control.port()) return false;
  auto* api = control.make_client(&control);
  const QByteArray first = "123e4567-e89b-12d3-a456-426614174000";
  const QByteArray second = "223e4567-e89b-12d3-a456-426614174000";
  const QByteArray third = "323e4567-e89b-12d3-a456-426614174000";
  auto serve_next = [&](const QByteArray& id, int picked) {
    control.reply("GET /blind4/next", 200,
                  R"({"progress":{"picked":)" + QByteArray::number(picked) +
                      R"(,"total":3},"sheet":{"sheet_id":")" + id +
                      R"(","set_id":"set-a","order":[1,2,3,4],"reject_reasons":["anatomy","detail"]}})");
    for (int slot = 1; slot <= 4; ++slot)
      control.reply("GET /blind4/image?sheet=" + id + "&slot=" + QByteArray::number(slot), 200, composite(slot));
  };
  serve_next(first, 0);
  BestOfFourWidget widget;
  widget.resize(1100, 800);
  widget.show();
  QLineEdit* reviewer = nullptr;
  for (auto* editor : widget.findChildren<QLineEdit*>())
    if (editor->placeholderText() == "name for pick log") reviewer = editor;
  if (!reviewer) return false;
  reviewer->setText("Test");
  widget.set_api(api);
  auto loaded = [&](const QByteArray& id) {
    if (widget.sheet_id() != QString::fromUtf8(id)) return false;
    for (int slot = 1; slot <= 4; ++slot)
      if (!control.count("GET", "/blind4/image?sheet=" + id + "&slot=" + QByteArray::number(slot))) return false;
    widget.compare()->set_loupe(QPoint(4, 4));
    for (int a = 0; a < 4; ++a) {
      widget.compare()->set_pair(a + 1, a + 1);
      if (widget.compare()->loupe(0).isNull()) return false;
    }
    widget.compare()->set_pair(1, 2);
    return true;
  };
  if (!until([&] { return loaded(first); })) return false;
  auto* box = widget.findChild<QGroupBox*>("fourReasons");
  if (!box || !box->isHidden()) return false;  // nothing is offered before the choice

  // HTTP success alone does not confirm a winning pick, even if the body contains chips.
  control.reply("POST /blind4/pick", 200, R"({"logged":false,"win_reasons":["palette"]})");
  widget.trigger_pick(2);
  if (!until([&] { return widget.status_text().contains("Could not confirm"); }) ||
      !box->isHidden() || control.count("GET", "/blind4/next") != 1) return false;

  serve_next(second, 1);
  control.reply("POST /blind4/pick", 201, R"({"logged":true,"sheet_id":")" + first +
                R"(","selected_slot":2,"pick_count":1,"win_reasons":["signature","palette"]})");
  if (auto* focused = QApplication::focusWidget()) focused->clearFocus();
  widget.press_digit(2);
  widget.press_digit(2);
  if (!until([&] { return !box->isHidden() && loaded(second); })) return false;
  if (!box->title().contains("candidate 2")) return false;
  QPushButton* palette = nullptr;
  QPushButton* save = nullptr;
  int chips = 0;
  for (auto* button : box->findChildren<QPushButton*>()) {
    if (button->isCheckable()) ++chips;
    if (button->text() == "palette") palette = button;
    if (button->text() == "Save reasons") save = button;
  }
  if (chips != 2 || !palette || !save || save->isEnabled()) return false;
  palette->setChecked(true);
  if (!save->isEnabled()) return false;
  // A failed pick on the new sheet must leave the previous sheet's draft intact.
  control.reply("POST /blind4/pick", 400, R"({"error":"invalid reviewer"})");
  widget.trigger_pick(3);
  if (!until([&] { return widget.status_text().contains("Pick was not logged"); }) ||
      box->isHidden() || !palette->isChecked() || !save->isEnabled()) return false;
  control.reply("POST /blind4/reasons", 201, R"({"logged":true,"sheet_id":")" + second + R"("})");
  save->click();
  widget.trigger_pick(4);
  if (!widget.status_text().contains("Waiting for the previous")) return false;
  if (palette->isEnabled() || !until([&] { return save->isEnabled(); }) ||
      box->isHidden() || !palette->isChecked()) return false;
  control.reply("POST /blind4/reasons", 201, R"({"logged":true,"sheet_id":")" + first + R"("})");
  save->click();
  if (!until([&] { return box->isHidden(); })) return false;
  QJsonObject sent;
  for (const auto& req : control.seen())
    if (req.method == "POST" && req.target == "/blind4/reasons") sent = QJsonDocument::fromJson(req.body).object();
  if (sent.value("sheet_id").toString() != QString::fromUtf8(first) ||
      sent.value("reviewer").toString() != "Test" ||
      sent.value("reasons").toArray() != QJsonArray{"palette"}) return false;

  // Reject-all with a reason chosen from the list: logged with that reason, no chips.
  serve_next(third, 2);
  control.reply("POST /blind4/pick", 201, R"({"logged":true,"sheet_id":")" + second +
                R"(","selected_slot":0,"pick_count":2})");
  QComboBox* reasons = nullptr;
  for (auto* combo : widget.findChildren<QComboBox*>())
    if (combo->findData("anatomy") >= 0) reasons = combo;
  if (!reasons) return false;
  if (auto* focused = QApplication::focusWidget()) focused->clearFocus();
  const int picks_before = control.count("POST", "/blind4/pick");
  widget.press_digit(0);
  if (!widget.status_text().contains("Choose a reject-all reason")) return false;
  reasons->setCurrentIndex(1);
  emit reasons->activated(1);
  if (auto* focused = QApplication::focusWidget()) focused->clearFocus();
  widget.press_digit(0);
  widget.press_digit(0);
  if (!until([&] { return loaded(third); })) return false;
  if (control.count("POST", "/blind4/pick") != picks_before + 1 || !box->isHidden()) return false;
  QJsonObject rejected;
  for (const auto& req : control.seen())
    if (req.method == "POST" && req.target == "/blind4/pick") rejected = QJsonDocument::fromJson(req.body).object();
  return rejected.value("selected_slot").toInt(-1) == 0 &&
         rejected.value("reject_reason").toString() == "detail" &&
         rejected.value("sheet_id").toString() == QString::fromUtf8(second);
}
}  // namespace
#endif

namespace {

// Compare modes, loupe and key guards, with no server. Slot 3 differs from slot 1 only in a
// 6 px "accessory", which is about 2 px once the grid has scaled a 1792 px image down.
template <class Check>
void best_of_four_compare_checks(Check check) {
  using rp::dashboard::blind::BestOfFourWidget;
  using rp::dashboard::blind::FourCompare;
  using rp::dashboard::inspect::Mode;
  const QColor skin(200, 160, 140);
  const QColor clip(240, 190, 30);
  QImage plain(1792, 1024, QImage::Format_RGB32);
  plain.fill(skin);
  QImage with_clip = plain;
  const QRect accessory(1301, 417, 6, 6);
  for (int y = accessory.top(); y <= accessory.bottom(); ++y)
    for (int x = accessory.left(); x <= accessory.right(); ++x) with_clip.setPixelColor(x, y, clip);

  BestOfFourWidget four;
  four.resize(1200, 900);
  four.show();
  QApplication::processEvents();
  rp::dashboard::blind::FourSheet sheet;
  sheet.sheet_id = "423e4567-e89b-12d3-a456-426614174000";
  sheet.set_id = "set-b";
  sheet.reject_reasons = {"anatomy", "detail"};
  four.set_sheet(sheet);
  check(!four.comparing(), "a sheet opens on all four candidates");

  // Keys wait until every image is on screen.
  if (auto* focused = QApplication::focusWidget()) focused->clearFocus();
  four.set_slot_image(1, QPixmap::fromImage(plain));
  four.set_slot_image(2, QPixmap::fromImage(plain));
  four.set_slot_image(3, QPixmap::fromImage(with_clip));
  four.press_digit(2);
  check(four.last_selected_slot() == -1, "a pick key does nothing before all four images are shown");
  four.trigger_pick(3);
  check(four.last_selected_slot() == -1, "a button cannot pick before all four images are shown");
  four.set_slot_image(4, QPixmap::fromImage(plain));

  auto* view_box = four.findChild<QComboBox*>("fourViewBox");
  auto* slot_b = four.findChild<QComboBox*>("fourSlotB");
  check(view_box && slot_b, "view and slot controls exist");
  if (!view_box || !slot_b) return;
  slot_b->setCurrentIndex(2);
  view_box->setCurrentIndex(view_box->findText("Difference"));
  QApplication::processEvents();
  auto* compare = four.compare();
  check(four.comparing() && compare->mode() == Mode::Diff, "choosing Difference opens the compare view");

  // Difference: the accessory lights up at native resolution and nothing else does.
  const QImage diff = compare->picture();
  check(diff.size() == plain.size(), "the comparison is made at the candidates' native size");
  if (diff.size() == plain.size()) {
    const QColor background = diff.pixelColor(10, 10);
    check(diff.pixelColor(1303, 419) != background, "difference marks the planted accessory");
    check(diff.pixelColor(1295, 419) == background && diff.pixelColor(1303, 430) == background,
          "difference marks nothing beside the planted accessory");
  }

  // Blink alternates between the two candidates; only B has the accessory.
  view_box->setCurrentIndex(view_box->findText("Blink"));
  check(compare->blink_running(), "blink runs while its view is open");
  compare->set_blink_shows_b(false);
  check(compare->picture().pixelColor(1303, 419) == skin, "blink shows A without the accessory");
  compare->set_blink_shows_b(true);
  check(compare->picture().pixelColor(1303, 419) == clip, "blink shows B with the accessory");

  // Swipe: A left of the divider, B right of it.
  view_box->setCurrentIndex(view_box->findText("Swipe"));
  check(!compare->blink_running(), "blink stops in another mode");
  compare->set_swipe_ratio(0.95);
  check(compare->picture().pixelColor(1303, 419) == skin, "swipe shows A left of the divider");
  compare->set_swipe_ratio(0.10);
  check(compare->picture().pixelColor(1303, 419) == clip, "swipe shows B right of the divider");

  // Loupe: native pixels of both candidates around one point, unscaled.
  view_box->setCurrentIndex(view_box->findText("Side by side"));
  auto* canvas = compare->findChild<QWidget*>("fourCanvas");
  check(canvas != nullptr, "the comparison canvas is available");
  if (!canvas) return;
  QApplication::processEvents();
  compare->fit();
  const auto start = compare->view();
  const QPointF detail(start.x + start.zoom * 1303.5, start.y + start.zoom * 419.5);
  const QPointF right = detail + QPointF(canvas->width() / 2, 0);
  QWheelEvent wheel(right, canvas->mapToGlobal(right), {}, QPoint(0, 120), Qt::NoButton,
                    Qt::NoModifier, Qt::NoScrollPhase, false);
  QApplication::sendEvent(canvas, &wheel);
  check(compare->view().zoom > start.zoom, "the wheel over B zooms the linked view");
  auto mouse = [&](QEvent::Type type, QPointF position, Qt::MouseButtons held = Qt::NoButton) {
    QMouseEvent event(type, position, canvas->mapToGlobal(position),
                      type == QEvent::MouseMove ? Qt::NoButton : Qt::LeftButton, held, Qt::NoModifier);
    QApplication::sendEvent(canvas, &event);
  };
  mouse(QEvent::MouseMove, right);
  const int mid = FourCompare::kLoupeSpan / 2;
  check(compare->loupe(0).size() == QSize(FourCompare::kLoupeSpan, FourCompare::kLoupeSpan),
        "the loupe is a square of native pixels");
  check(compare->loupe(0).pixelColor(mid, mid) == skin, "the loupe shows A's pixel");
  check(compare->loupe(1).pixelColor(mid, mid) == clip, "the loupe shows B's accessory pixel");
  int clip_pixels = 0;
  const QImage magnified = compare->loupe(1);
  for (int y = 0; y < magnified.height(); ++y)
    for (int x = 0; x < magnified.width(); ++x)
      if (magnified.pixelColor(x, y) == clip) ++clip_pixels;
  check(clip_pixels == 36, "all 36 accessory pixels are in the loupe, none lost to scaling");
  const QPointF shift(-30, 12);
  mouse(QEvent::MouseButtonPress, right, Qt::LeftButton);
  mouse(QEvent::MouseMove, right + shift, Qt::LeftButton);
  mouse(QEvent::MouseButtonRelease, right + shift);
  mouse(QEvent::MouseMove, detail + shift);
  check(compare->loupe(1) == magnified, "both panes point at the same native pixels after wheel zoom and drag");

  // Zoom and pan are one view for both panes.
  compare->fit();
  const auto fitted = compare->view();
  compare->zoom_view(3.0, QPointF(40, 30));
  compare->pan_view(QPointF(-25, 10));
  const auto moved = compare->view();
  check(moved.zoom > fitted.zoom * 2.9, "zoom changes the shared view");
  slot_b->setCurrentIndex(3);
  check(compare->view().zoom == moved.zoom && compare->view().x == moved.x && compare->view().y == moved.y,
        "changing the other candidate keeps the zoom and pan");
  view_box->setCurrentIndex(view_box->findText("Difference"));
  check(compare->view().zoom == moved.zoom && compare->view().x == moved.x,
        "changing the mode keeps the zoom and pan");
  compare->actual_size();
  check(qFuzzyCompare(compare->view().zoom * canvas->devicePixelRatioF(), 1.0),
        "native size is one physical screen pixel per image pixel");

  // Keys. With no server a pick goes no further than last_selected_slot. A logged pick is final,
  // so a key only selects, and the same key again logs it.
  if (auto* focused = QApplication::focusWidget()) focused->clearFocus();
  auto* key3 = four.findChild<QShortcut*>("fourKey3");
  check(key3 && key3->key() == QKeySequence(Qt::Key_3) && !key3->autoRepeat(), "key 3 is bound, without auto-repeat");
  if (key3) emit key3->activated();
  check(four.last_selected_slot() == -1, "one press of key 3 logs nothing");
  check(four.status_text().contains("Press 3 again"), "one press of key 3 says how to log it");
  four.press_digit(1);
  check(four.last_selected_slot() == -1, "a different key moves the selection and logs nothing");
  if (key3) emit key3->activated();
  check(four.last_selected_slot() == -1, "coming back to key 3 after another key starts over");
  if (key3) emit key3->activated();
  check(four.last_selected_slot() == 3, "key 3 twice picks candidate 3");
  four.press_digit(1);
  four.press_digit(1);
  check(four.last_selected_slot() == 1, "key 1 twice picks candidate 1");

  four.press_digit(4);
  four.press_digit(0);
  check(four.last_selected_slot() == 1, "key 0 requires a reason");
  check(four.status_text().contains("Choose a reject-all reason"), "key 0 asks for a reason");
  four.press_digit(4);
  check(four.last_selected_slot() == 1, "asking for a reason cancels the previous key selection");
  QComboBox* reasons = nullptr;
  for (auto* combo : four.findChildren<QComboBox*>())
    if (combo->findData("anatomy") >= 0) reasons = combo;
  check(reasons != nullptr, "reject reasons combo exists");
  if (reasons) {
    check(reasons->currentIndex() == -1, "no reject reason is preselected");
    reasons->setCurrentIndex(0);
    emit reasons->activated(0);
    if (auto* focused = QApplication::focusWidget()) focused->clearFocus();
    four.press_digit(0);
    check(four.last_selected_slot() == 1, "one press of key 0 logs nothing");
    four.press_digit(0);
    check(four.last_selected_slot() == 0, "key 0 twice rejects all once a reason was chosen");
  }

  QLineEdit* reviewer = nullptr;
  for (auto* editor : four.findChildren<QLineEdit*>())
    if (editor->placeholderText() == "name for pick log") reviewer = editor;
  check(reviewer != nullptr, "reviewer field exists");
  if (reviewer) {
    four.activateWindow();
    reviewer->setFocus();
    QApplication::processEvents();
    check(QApplication::focusWidget() == reviewer, "the reviewer field takes focus");
    four.press_digit(4);
    check(four.last_selected_slot() == 0, "a digit typed into a text field is not a pick");
    reviewer->clearFocus();
  }

  // The next sheet starts clean: all four, no old pixels, keys waiting for its images again.
  sheet.sheet_id = "523e4567-e89b-12d3-a456-426614174000";
  four.set_sheet(sheet);
  check(!four.comparing() && compare->picture().isNull(), "the next sheet carries no comparison over");
  four.press_digit(2);
  check(four.last_selected_slot() == -1, "keys wait again for the next sheet's images");
  for (int slot = 1; slot <= 4; ++slot) four.set_slot_image(slot, QPixmap::fromImage(plain));
  four.press_digit(2);
  sheet.sheet_id = "623e4567-e89b-12d3-a456-426614174000";
  four.set_sheet(sheet);
  for (int slot = 1; slot <= 4; ++slot) four.set_slot_image(slot, QPixmap::fromImage(plain));
  four.press_digit(2);
  check(four.last_selected_slot() == -1, "a key pressed on the previous sheet does not count towards this one");

  // The pick keys are scoped to the widget, so opening its tab has to bring focus with it.
  QWidget window;
  auto* column = new QVBoxLayout(&window);
  auto* outside = new QLineEdit(&window);
  auto* tabs = new QTabWidget(&window);
  tabs->addTab(new QWidget(), "Other");
  auto* opened = new BestOfFourWidget();
  tabs->addTab(opened, "Best of 4");
  column->addWidget(outside);
  column->addWidget(tabs);
  window.show();
  window.activateWindow();
  outside->setFocus();
  QApplication::processEvents();
  check(QApplication::focusWidget() == outside, "a field outside best-of-four starts with the focus");
  tabs->setCurrentIndex(1);
  QApplication::processEvents();
  check(QApplication::focusWidget() == opened, "opening the Best of 4 tab takes the focus for the pick keys");
}

}  // namespace

int main(int argc, char* argv[]) {
  rp::dashboard::test::IsolatedSettings isolated_settings;
  qputenv("QT_QPA_PLATFORM", "offscreen");
  QApplication app(argc, argv);

  auto screen = rp::dashboard::blind::create_blind_screen();
  int failures = 0;
  auto check = [&](bool cond, const char* msg) {
    if (!cond) {
      std::cerr << "GUI SMOKE FAIL: " << msg << "\n";
      ++failures;
    }
  };
  check(screen->descriptor().id == "blind", "descriptor id");
  auto* widget = dynamic_cast<rp::dashboard::blind::BlindWidget*>(screen->widget());
  check(widget != nullptr, "widget exists");

  if (widget) {
    // Feed deliberately long pack and pair names to guard against horizontal overflow (>1600 px).
    const std::string long_pack(140, 'p');
    const std::string long_pair_a = "pair_01_" + std::string(120, 'a');
    const std::string long_pair_b = "pair_02_" + std::string(120, 'b');
    const std::string long_pair_c = "pair_03_" + std::string(120, 'c');
    widget->set_packs({long_pack, "short-pack"}, long_pack);

    rp::dashboard::blind::PackInfo info;
    info.pack = long_pack;
    info.pairs = {long_pair_a, long_pair_b, long_pair_c};
    info.reviewers.push_back({"overseer", false});
    info.revealed = false;
    widget->set_info(info);
    app.processEvents();

    check(widget->minimumSizeHint().width() < 900,
          "BlindWidget minimumSizeHint().width() stays under 900 px even with long labels");

    // Progress starts at 0 / 3 and navigating unpicked pairs must not fabricate picks.
    check(widget->progress_text() == "Picked 0 / 3 pairs", "initial progress readout is 0 / 3");
    check(widget->pooled_results_text() == "Pooled results stay hidden until reveal.",
          "pooled results stay hidden before reveal");
    check(!widget->pooled_results_text().contains(QString::fromStdString(long_pack)),
          "before-reveal pooled panel does not name the pack");
    check(widget->current_pair_row() == 0, "starts on row 0");
    check(widget->current_pair_id() == long_pair_a, "current pair id matches raw UserRole id");

    widget->select_next_pair();
    check(widget->current_pair_row() == 1, "Next pair moves to row 1");
    check(widget->current_pair_id() == long_pair_b, "row 1 raw pair id");
    check(widget->picks().empty(), "navigating unpicked pairs does not record spurious picks");
    check(widget->progress_text() == "Picked 0 / 3 pairs", "progress stays 0 / 3 after navigation");

    widget->select_next_pair();
    check(widget->current_pair_row() == 2, "Next pair moves to row 2");
    widget->select_next_pair();
    check(widget->current_pair_row() == 2, "Next pair clamps at last row");

    widget->select_prev_pair();
    check(widget->current_pair_row() == 1, "Prev pair moves back to row 1");
    widget->select_prev_pair();
    check(widget->current_pair_row() == 0, "Prev pair moves back to row 0");
    widget->select_prev_pair();
    check(widget->current_pair_row() == 0, "Prev pair clamps at row 0");

    // Record a pick via set_pick and via UI choice combo, verifying progress and item marker.
    widget->set_pick(long_pair_a, {rp::dashboard::blind::Choice::Left, "clean seam", {}});
    check(widget->progress_text() == "Picked 1 / 3 pairs", "progress updates to 1 / 3 after set_pick");

    auto* pairs_list = widget->findChild<QListWidget*>();
    check(pairs_list != nullptr && pairs_list->count() == 3, "pairs_list has 3 items");
    if (pairs_list && pairs_list->count() == 3) {
      check(pairs_list->item(0)->text().contains(QString::fromUtf8("✓")),
            "picked pair visually marked in pairs_list");
      check(pairs_list->item(0)->data(Qt::UserRole).toString().toStdString() == long_pair_a,
            "raw pair id preserved in Qt::UserRole");
      check(!pairs_list->item(1)->text().contains(QString::fromUtf8("✓")),
            "unpicked pair has no picked mark");
    }

    // Move to row 1 and choose Right via choice combo.
    widget->select_next_pair();
    auto combos = widget->findChildren<QComboBox*>();
    QComboBox* choice_box = nullptr;
    for (auto* cb : combos) {
      if (cb->count() == static_cast<int>(rp::dashboard::blind::kChoices.size()) &&
          cb->itemText(0) == "Left") {
        choice_box = cb;
        break;
      }
    }
    check(choice_box != nullptr, "choice combo found");
    if (choice_box) {
      choice_box->setCurrentIndex(static_cast<int>(rp::dashboard::blind::Choice::Right));
      check(widget->picks().count(long_pair_b) == 1 &&
                widget->picks().at(long_pair_b).choice == rp::dashboard::blind::Choice::Right,
            "choice change records pick under raw UserRole pair id");
      check(widget->progress_text() == "Picked 2 / 3 pairs",
            "progress updates to 2 / 3 after combo pick");
    }
    auto* target = widget->findChild<QLabel*>("blindTarget");
    auto* edge = widget->findChild<QComboBox*>("cel_edges");
    check(target && edge && target->isHidden() && edge->parentWidget()->isHidden(),
          "normal packs have no character criteria or hint");
    info.pack = "confluence-watch";
    widget->set_packs({info.pack}, info.pack);
    widget->set_info(info);
    check(target && !target->isHidden() && target->text().contains("arms crossed") &&
              widget->findChild<QComboBox*>("pose") && edge && !edge->parentWidget()->isHidden(),
          "watch pack requests crossed arms and pose comparison");
    info.pack = "confluence-right";
    widget->set_packs({info.pack}, info.pack);
    widget->set_info(info);
    check(target && target->text().contains("indigo should be on your right") &&
              widget->findChild<QComboBox*>("side_placement") && widget->picks().empty(),
          "right pack uses viewer-relative placement without leaking picks");
    widget->set_packs({"short-pack"}, "short-pack");
    check(target && target->isHidden() && edge && edge->parentWidget()->isHidden(),
          "leaving a character comparison hides criteria");
    auto* four = widget->best_of_four();
    check(four != nullptr, "best-of-four tab exists");
    if (four) {
      check(four->displayed_candidate_count() == 0, "best-of-four starts empty");
      rp::dashboard::blind::FourSheet sheet;
      sheet.sheet_id = "123e4567-e89b-12d3-a456-426614174000";
      sheet.set_id = "set-a";
      sheet.reject_reasons = {"anatomy", "detail"};
      four->set_sheet(sheet);
      app.processEvents();
      check(four->displayed_candidate_count() == 4, "best-of-four shows all four candidates");
      check(four->sheet_id().toStdString() == sheet.sheet_id, "best-of-four retains opaque sheet id");
      for (int slot = 1; slot <= 4; ++slot) {
        QPixmap image(24, 24);
        image.fill(QColor(slot * 40, 80, 120));
        four->set_slot_image(slot, image);
      }
      four->trigger_pick(2);
      check(four->last_selected_slot() == 2, "best-of-four candidate pick action");
      four->trigger_pick(0);
      check(four->last_selected_slot() == 2 && four->status_text().contains("Choose a reject-all reason"),
            "the reject-all button requires an explicit reason");

      // Queue flow: the next-sheet reply drives the tab, and the recipe form stays hidden.
      check(four->manual_form_hidden(), "best-of-four manual recipe form is hidden by default");
      rp::dashboard::blind::FourNext empty;
      empty.progress = {5, 5};
      four->set_next(empty, "Candidate 2 logged.");
      check(four->displayed_candidate_count() == 0, "finished queue shows no sheet");
      check(four->progress_text() == "Picked 5 / 5 sheets", "finished queue progress");
      check(four->status_text().contains("All 5 sheets are picked"), "finished queue status");
      rp::dashboard::blind::FourNext queued;
      queued.has_sheet = true;
      queued.sheet = sheet;
      queued.sheet.sheet_id = "223e4567-e89b-12d3-a456-426614174000";
      queued.progress = {5, 9};
      four->set_next(queued, "Candidate 2 logged.");
      check(four->displayed_candidate_count() == 4, "next queued sheet shows four candidates");
      check(four->sheet_id().toStdString() == queued.sheet.sheet_id, "next sheet keeps its opaque id");
      check(four->progress_text() == "Picked 5 / 9 sheets", "queue progress shown");
      check(four->status_text().startsWith("Candidate 2 logged."), "pick note is kept");
      check(four->manual_form_hidden(), "recipe form stays hidden while a queued sheet is shown");
      four->set_next(queued);  // same sheet again (Next pressed with no pick): no reload
      check(four->sheet_id().toStdString() == queued.sheet.sheet_id, "same sheet is kept");
    }
  }

  best_of_four_compare_checks(check);
#if defined(QT_NETWORK_LIB) && defined(RP_DASHBOARD_HAS_API_CLIENT) && RP_DASHBOARD_HAS_API_CLIENT
  check(blind_session(), "20 real composite replies, draft restart and stale pair, pack and session");
  check(inspect_pair_session(), "native-size inspection, pointer zoom, pan, fit and reset on next pair");
  check(confluence_session(), "optional relative criteria, local recovery, server draft and submit");
  check(forwarded_pack(), "forwarded pack, missing pack, reviewer isolation and digest change");
  check(pooled_empty_and_hidden(), "revealed empty pooled results match the empty fixture");
  check(win_reasons_session(), "win reasons after a logged pick, none after reject-all, over the fake server");
#endif
  if (failures == 0) std::cout << "blind_gui_smoke_test OK\n";
  return failures == 0 ? 0 : 1;
}
