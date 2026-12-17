// Offscreen GUI smoke for the native Blind screen (#230).

#include <QApplication>
#include <QColor>
#include <QComboBox>
#include <QListWidget>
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
  QComboBox* choice = nullptr;
  QComboBox* packs = nullptr;
  QCheckBox* wrong = nullptr;
  QGraphicsView* canvas = nullptr;
  QListWidget* list = nullptr;
  auto start = [&] {
    widget = std::make_unique<BlindWidget>();
    widget->set_api(api);
    reviewer = nullptr;
    choice = nullptr;
    wrong = nullptr;
    for (auto* editor : widget->findChildren<QLineEdit*>())
      if (editor->placeholderText() == "reviewer name") reviewer = editor;
    for (auto* box : widget->findChildren<QComboBox*>())
      if (box->itemText(0) == "Left") choice = box;
    for (auto* flag : widget->findChildren<QCheckBox*>())
      if (flag->text() == "Wrong for this character") wrong = flag;
    canvas = widget->findChild<QGraphicsView*>("blindPair");
    if (!reviewer || !choice || !wrong || !canvas) return false;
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
  if (!start()) return false;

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
    wrong->setChecked(id == 2);
    const auto& picks = widget->picks();
    const auto digest = QCryptographicHash::hash(composite(id), QCryptographicHash::Sha256);
    return picks.count(key) && picks.at(key).sha256 == digest.toHex().toStdString() &&
           picks.at(key).choice == Choice::Right && picks.at(key).wrong_for_character == (id == 2);
  };
  if (!pick(1)) return false;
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
    }
  }
  if (widget->picks().size() != 20) return false;
  const QByteArray stats = "/research/bench/blind/";
  const QByteArray board = stats + "leaderboard?pack=day";
  const QByteArray next = stats + "next-pair?pack=day";
  const QByteArray verdicts = stats + "verdicts";
  if (control.count("GET", board) || control.count("GET", next) ||
      control.count("GET", verdicts)) return false;
  control.reply("GET " + board, 200,
                R"({"pack":"day","revealed":true,"connected":true,"n_outcomes":12,"leaderboard":[]})");
  control.reply("GET " + next, 200,
                R"({"pack":"day","next_pair":{"left":"red","right":"blue"}})");
  control.reply("GET " + verdicts, 200, R"({"files":7,"verdicts":{"keep":4}})");
  widget->set_reveal({});
  if (!until([&] {
        for (auto* view : widget->findChildren<QTextEdit*>()) {
          const auto text = view->toPlainText();
          if (text.contains("12 comparisons") && text.contains("red vs blue") &&
              text.contains("7 files")) return true;
        }
        return false;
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
}  // namespace
#endif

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
      check(four->last_selected_slot() == 0, "best-of-four reject-all action");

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

#if defined(QT_NETWORK_LIB) && defined(RP_DASHBOARD_HAS_API_CLIENT) && RP_DASHBOARD_HAS_API_CLIENT
  check(blind_session(), "20 real composite replies, draft restart and stale pair, pack and session");
#endif
  if (failures == 0) std::cout << "blind_gui_smoke_test OK\n";
  return failures == 0 ? 0 : 1;
}
