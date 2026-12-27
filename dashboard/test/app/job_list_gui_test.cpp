// The list behind the job strip: its rows and their buttons, what stays when the server
// answers again, the keyboard, the theme of the window it hangs in and where it is put.
// The list in the app's own window is job_list_window_gui_test.cpp.
#include <QApplication>
#include <QLabel>
#include <QLayout>
#include <QPointer>
#include <QProgressBar>
#include <QPushButton>

#include <iostream>
#include <string>

#include "app/job_list_panel.hpp"
#include "app/job_list_stage.hpp"
#include "app/pipeline_status_strip.hpp"
#include "core/theme.hpp"
#include "support/isolated_settings.hpp"
#include "ui/theme/theme_metrics.hpp"

namespace {

using namespace rp::dashboard;
using namespace rp::dashboard::test::job_list;

void test_rows_and_buttons() {
  Stage stage;
  stage.control.reply("GET /jobs", 200,
                      R"({"jobs":[{"id":"g1","status":"pending"},{"id":"g2","status":"pending"}]})");
  stage.strip->apply_pipeline_jobs_json(kThree);
  stage.strip->apply_workbench_runs_json(kRun);
  check(stage.panel() == nullptr, "the list is not built until it is asked for");
  check(stage.control.count("GET", "/jobs") == 0, "and the review queue is not asked for before that");

  stage.strip->list_button()->click();
  stage.strip->refresh();  // while the first request for the review queue is still out
  JobListPanel* panel = stage.panel();
  check(panel != nullptr && panel->isVisible(), "the strip's button opens the list");
  if (panel == nullptr) return;
  check(panel->rows().size() == 3, "three rows: two pipeline jobs and a run");
  check(panel->row_text(0) == QStringLiteral("Extract · running 42% · frame 42/100"),
        "what runs is first (" + panel->row_text(0).toStdString() + ")");
  check(panel->row_text(1) == QStringLiteral("night sweep · running"), "then the run that runs");
  check(panel->row_text(2) == QStringLiteral("Train · queued"), "then what waits");
  check(panel->stop_button(0) != nullptr && panel->stop_button(0)->text() == QStringLiteral("Cancel"),
        "a pipeline job has Cancel");
  check(panel->stop_button(0)->accessibleName() == QStringLiteral("Cancel Extract") &&
            panel->stop_button(1)->accessibleName() == QStringLiteral("Stop night sweep"),
        "each stop button says what it stops to a screen reader");
  check(panel->open_button(0) != nullptr && panel->open_button(0)->text() == QStringLiteral("Open Extract"),
        "and opens its screen by the sidebar's name");
  check(panel->stop_button(1) != nullptr && panel->stop_button(1)->text() == QStringLiteral("Stop"),
        "a run has Stop");
  check(panel->open_button(1) != nullptr && panel->open_button(1)->text() == QStringLiteral("Open Job Queue"),
        "and opens the Job Queue, where runs are listed");
  check(panel->stop_button(2) != nullptr && panel->open_button(2) == nullptr,
        "a kind with no screen of its own can be cancelled and has nothing to open");
  check(panel->progress_bar(0) != nullptr && !panel->progress_bar(0)->isHidden() &&
            panel->progress_bar(0)->value() == 42,
        "a known progress is drawn");
  check(panel->progress_bar(2) != nullptr && panel->progress_bar(2)->isHidden(), "an unknown one is not");
  check(panel->empty_label()->isHidden(), "the empty line is hidden while there are rows");
  QApplication::processEvents();
  check(panel->stop_button(0)->x() == panel->stop_button(2)->x() &&
            panel->stop_button(0)->x() == panel->stop_button(1)->x() &&
            panel->stop_button(0)->width() == panel->stop_button(1)->width(),
        "the stop buttons stand in one column, a row with nothing to open included");
  check(panel->open_button(0)->x() == panel->open_button(1)->x() &&
            panel->open_button(0)->width() == panel->open_button(1)->width(),
        "and the open buttons in the next");
  check(panel->stop_button(0)->geometry().right() < panel->open_button(0)->x(), "side by side");
  auto* first_line = panel->findChild<QLabel*>(QStringLiteral("jobListRowStatus"));
  check(first_line != nullptr && first_line->text() == QStringLiteral("running 42% · frame 42/100") &&
            first_line->toolTip().isEmpty(),
        "a line that fits is shown whole (" + (first_line ? first_line->text().toStdString() : "") + ")");
  check(panel->focusWidget() == panel,
        "the keyboard starts on the list itself: a stray Space does not cancel the first job");
  press(panel, Qt::Key_Tab);
  check(panel->focusWidget() == panel->stop_button(0), "Tab goes to the first button");
  press(panel->focusWidget(), Qt::Key_Tab);
  check(panel->focusWidget() == panel->open_button(0), "and on to the next");

  check(pump_until([&] { return panel->rows().size() == 4 && stage.idle(); }),
        "the review queue arrives as a fourth row");
  check(stage.control.count("GET", "/jobs") == 1,
        "asked for once, though a refresh came while the answer was on its way");
  check(panel->row_text(3) == QStringLiteral("Job Queue · 2 waiting for review"),
        "it says how many wait (" + panel->row_text(3).toStdString() + ")");
  check(panel->stop_button(3) == nullptr && panel->open_button(3) != nullptr,
        "nothing stops a review queue; it opens the Job Queue");
  check(!stage.strip->isHidden() && stage.strip->list_button()->text() == QStringLiteral("3 jobs ▴"),
        "the strip counts work in progress, not the queue");
}

void test_rows_stay_while_the_jobs_do() {
  Stage stage;
  stage.strip->apply_pipeline_jobs_json(kThree);
  stage.strip->apply_workbench_runs_json(kRun);
  stage.strip->list_button()->click();
  JobListPanel* panel = stage.panel();
  if (panel == nullptr) return check(false, "the list opened");
  settle();

  const QPointer<QPushButton> stop = panel->stop_button(0);
  const QPointer<QPushButton> run_stop = panel->stop_button(1);
  const QPoint where = panel->pos();
  stage.strip->apply_pipeline_jobs_json(R"({"jobs":[
    {"id":"ex-1","kind":"extract","state":"running","progress":0.57,"status_text":"frame 57/100"},
    {"id":"tr-1","kind":"train","state":"queued"}
  ]})");
  settle();
  check(stop != nullptr && panel->stop_button(0) == stop, "new progress keeps the row's button");
  check(panel->row_text(0) == QStringLiteral("Extract · running 57% · frame 57/100"), "and changes its words");
  check(panel->progress_bar(0)->value() == 57, "and its bar");
  check(panel->pos() == where, "and the list does not move");

  // A line that needs more room, and a first percent of nought on the job that waits.
  const QRect before = panel->geometry();
  const int train_y = panel->stop_button(2)->y();
  stage.strip->apply_pipeline_jobs_json(R"({"jobs":[
    {"id":"ex-1","kind":"extract","state":"running","progress":0.57,
     "status_text":"frame 57/100 of the second of three passes over the reel"},
    {"id":"tr-1","kind":"train","state":"queued","progress":0.0}
  ]})");
  settle();
  check(panel->stop_button(0) == stop, "a longer line keeps the row's button too");
  check(panel->width() > before.width() && panel->geometry().right() == before.right(),
        "the list grows to the left for it, its right edge where it was (" +
            std::to_string(before.width()) + " to " + std::to_string(panel->width()) + ")");
  check(!panel->progress_bar(2)->isHidden() && panel->progress_bar(2)->value() == 0,
        "nought percent is a known progress: an empty bar");
  check(panel->height() == before.height() && panel->stop_button(2)->y() == train_y,
        "and the bar's arrival makes no row taller");

  // The shorter line again: the list keeps the width it grew to, so nothing moves under the pointer.
  const QRect grown = panel->geometry();
  stage.strip->apply_pipeline_jobs_json(R"({"jobs":[
    {"id":"ex-1","kind":"extract","state":"running","progress":0.57,"status_text":"frame 57/100"},
    {"id":"tr-1","kind":"train","state":"queued","progress":0.0}
  ]})");
  settle();
  check(panel->geometry() == grown, "a shorter line leaves the list as wide as it grew");

  // The keyboard is on the run's Stop when a new job is listed above it.
  if (run_stop) run_stop->setFocus();
  check(panel->focusWidget() == run_stop, "the keyboard is on the run's Stop");
  stage.strip->apply_pipeline_jobs_json(R"({"jobs":[
    {"id":"st-9","kind":"stitch","state":"running","progress":0.1},
    {"id":"ex-1","kind":"extract","state":"running","progress":0.57},
    {"id":"tr-1","kind":"train","state":"queued"}
  ]})");
  settle();
  check(stop == nullptr && run_stop == nullptr, "a new job rebuilds the rows");
  check(panel->rows().size() == 4 && panel->rows()[2].id == "wb-1", "the run is now the third row");
  const auto held = [panel] {
    const QWidget* w = panel->focusWidget();
    if (w == nullptr) return std::string("nobody");
    const auto* button = qobject_cast<const QPushButton*>(w);
    return w->objectName().toStdString() + (button ? " \"" + button->text().toStdString() + "\"" : "");
  };
  check(panel->focusWidget() != nullptr && panel->focusWidget() == panel->stop_button(2),
        "and the keyboard is still on the run's Stop (on " + held() + ")");

  // The same from an Open button, with the rows built again by a job that ended.
  panel->open_button(2)->setFocus();
  stage.strip->apply_pipeline_jobs_json(R"({"jobs":[
    {"id":"ex-1","kind":"extract","state":"running","progress":0.57},
    {"id":"tr-1","kind":"train","state":"queued"}
  ]})");
  settle();
  check(panel->rows().size() == 3 && panel->rows()[1].id == "wb-1", "the run is the second row again");
  check(panel->focusWidget() != nullptr && panel->focusWidget() == panel->open_button(1),
        "the keyboard is on the run's Open, not on its Stop (on " + held() + ")");

  // The keyboard is on a Cancel when the rows are built again and that job is being cancelled:
  // its button is greyed out, so the list takes the keyboard.
  panel->stop_button(0)->setFocus();
  stage.strip->apply_pipeline_jobs_json(R"({"jobs":[
    {"id":"st-9","kind":"stitch","state":"running","progress":0.2},
    {"id":"ex-1","kind":"extract","state":"cancelling","progress":0.57},
    {"id":"tr-1","kind":"train","state":"queued"}
  ]})");
  settle();
  check(panel->rows().size() == 4 && panel->rows()[1].id == "ex-1" && !panel->stop_button(1)->isEnabled(),
        "the job is being cancelled by the server");
  check(panel->focusWidget() == panel, "the list took the keyboard from its greyed-out button (on " + held() + ")");

  // The row with the keyboard goes away: the list takes it, never another job's button.
  panel->stop_button(2)->setFocus();
  check(panel->rows()[2].id == "wb-1" && panel->focusWidget() == panel->stop_button(2),
        "the keyboard is on the run's Stop");
  stage.strip->apply_workbench_runs_json(R"({"runs":[]})");
  settle();
  check(panel->rows().size() == 3, "the run ended");
  check(panel->focusWidget() == panel,
        "the list took the keyboard, not another job's button (on " + held() + ")");

  // Nothing left: the list says so, and stays open.
  stage.strip->apply_pipeline_jobs_json(R"({"jobs":[]})");
  settle();
  check(panel->isVisible() && panel->rows().empty() && !panel->empty_label()->isHidden(),
        "an emptied list says nothing is running");
  check(panel->empty_label()->text() == QStringLiteral("Nothing is running."), "in those words");
  check(stage.strip->isHidden(), "and the strip under it has gone");
}

// As many rows as before, but other jobs in them: each row's buttons are its own job's.
void test_other_jobs_in_the_same_places() {
  Stage stage;
  const char stitch[] = R"({"jobs":[{"id":"b2","kind":"stitch","state":"running"},
                                    {"id":"c3","kind":"train","state":"queued"}]})";
  stage.control.reply(QByteArray("GET ") + kPipeline, 200, stitch);
  stage.control.reply("POST /jobs/pipeline/b2/cancel", 200, "{}");
  stage.strip->apply_pipeline_jobs_json(R"({"jobs":[{"id":"a1","kind":"extract","state":"running"}]})");
  stage.strip->apply_workbench_runs_json(R"({"runs":[{"id":"a1","name":"sweep","status":"running"}]})");
  stage.strip->list_button()->click();
  JobListPanel* panel = stage.panel();
  if (panel == nullptr) return check(false, "the list opened");
  settle();

  // A job and a run may carry one id. The keyboard follows the job, not the id.
  panel->stop_button(0)->setFocus();
  stage.strip->apply_pipeline_jobs_json(R"({"jobs":[{"id":"a1","kind":"extract","state":"running"},
                                                    {"id":"c3","kind":"train","state":"queued"}]})");
  settle();
  check(panel->rows().size() == 3 && panel->focusWidget() == panel->stop_button(0),
        "the keyboard stays on the job's Cancel, not on the Stop of the run with its id");

  stage.strip->apply_pipeline_jobs_json(stitch);
  settle();
  check(panel->rows().size() == 3 && panel->open_button(0) != nullptr &&
            panel->open_button(0)->text() == QStringLiteral("Open Stitch"),
        "another job in the same place has its own Open");
  panel->stop_button(0)->click();
  check(pump_until([&] { return stage.control.count("POST", "/jobs/pipeline/b2/cancel") == 1; }),
        "and its Cancel cancels that job");
  check(pump_until([&] { return stage.idle(); }), "every answer arrived");
  check(stage.control.count("POST", "/jobs/pipeline/a1/cancel") == 0, "not the job that was there");

  stage.strip->apply_workbench_runs_json(R"({"runs":[{"id":"a1","name":"day sweep","status":"running"}]})");
  settle();
  check(panel->row_text(1) == QStringLiteral("day sweep · running"),
        "a renamed run shows its new name (" + panel->row_text(1).toStdString() + ")");
}

void test_stop_and_open_from_a_row() {
  Stage stage;
  stage.control.reply(QByteArray("GET ") + kPipeline, 200, kThree);
  stage.control.reply("POST /workbench/runs/wb-1/stop", 200, "{}");
  stage.control.reply("POST /jobs/pipeline/tr-1/cancel", 500, R"({"error":"no"})");
  stage.strip->apply_pipeline_jobs_json(kThree);
  stage.strip->apply_workbench_runs_json(kRun);
  stage.strip->list_button()->click();
  JobListPanel* panel = stage.panel();
  if (panel == nullptr) return check(false, "the list opened");
  QString opened;
  QObject::connect(stage.strip, &PipelineStatusStrip::open_screen_requested, stage.strip,
                   [&](const QString& screen) { opened = screen; });

  const QPointer<QPushButton> run_stop = panel->stop_button(1);
  run_stop->click();
  check(run_stop != nullptr && !run_stop->isEnabled() && run_stop->text() == QStringLiteral("Stopping…"),
        "a row's Stop shows at once on that row");
  check(panel->stop_button(0)->isEnabled() && stage.strip->stop_button()->isEnabled(),
        "and on no other row, nor on the strip's own button");
  check(pump_until([&] { return stage.control.count("POST", "/workbench/runs/wb-1/stop") == 1; }),
        "the server was asked to stop that run");
  check(pump_until([&] { return stage.idle(); }), "every answer arrived");
  check(stage.control.count("POST", "/jobs/pipeline/ex-1/cancel") == 0, "no other stop went out");

  panel->stop_button(2)->click();
  check(!panel->stop_button(2)->isEnabled(), "the waiting job is asked to cancel");
  check(pump_until([&] { return panel->stop_button(2)->isEnabled(); }),
        "the server refused, and the row's button works again");
  check(panel->stop_button(2)->text() == QStringLiteral("Cancel"), "with Cancel on it");
  check(pump_until([&] { return stage.idle(); }), "every answer arrived");

  panel->open_button(0)->click();
  check(opened == QStringLiteral("extract"), "Open asks for the row's screen (" + opened.toStdString() + ")");
  check(!panel->isVisible(), "and closes the list");
}

void test_keyboard_and_asking() {
  Stage stage;
  stage.control.reply(QByteArray("GET ") + kPipeline, 200, kThree);
  stage.strip->apply_pipeline_jobs_json(kThree);
  stage.strip->list_button()->click();
  JobListPanel* panel = stage.panel();
  if (panel == nullptr) return check(false, "the list opened");
  check(pump_until([&] { return stage.control.count("GET", "/jobs") == 1 && stage.idle(); }),
        "opening asked for the review queue");

  for (int asked = 2; asked <= 3; ++asked) {
    stage.strip->refresh();
    check(pump_until([&] { return stage.control.count("GET", "/jobs") == asked && stage.idle(); }),
          "while the list is open each refresh asks again (" + std::to_string(asked) + ")");
  }

  press(panel, Qt::Key_Tab);
  check(panel->focusWidget() == panel->stop_button(0), "Tab reached a button");
  press(panel->focusWidget(), Qt::Key_Escape);
  check(!panel->isVisible(), "Esc closes the list from a button in it");

  const int pipeline_asked = stage.control.count("GET", kPipeline);
  stage.strip->refresh();
  check(pump_until([&] { return stage.control.count("GET", kPipeline) > pipeline_asked && stage.idle(); }),
        "a refresh with the list closed asks for the jobs");
  check(stage.control.count("GET", "/jobs") == 3, "and not for the review queue");

  stage.strip->list_button()->click();
  check(panel->isVisible() && panel == stage.panel(), "the same list opens again");
  check(panel->focusWidget() == panel, "with the keyboard on the list again, not where it was left");
  press(panel, Qt::Key_Escape);
  check(!panel->isVisible(), "Esc closes it from there too");
  stage.strip->list_button()->click();
  check(pump_until([&] { return stage.control.count("GET", "/jobs") == 4 && stage.idle(); }),
        "and asks for the review queue again");
}

void test_theme_and_place() {
  Stage stage(UiDensity::Compact);
  stage.strip->apply_pipeline_jobs_json(kThree);
  stage.strip->list_button()->click();
  JobListPanel* panel = stage.panel();
  if (panel == nullptr) return check(false, "the list opened");
  QApplication::processEvents();

  const int compact = ui::theme_px(&stage.host, QStringLiteral("space_xl"));
  check(panel->layout()->contentsMargins().left() == compact && compact == 6,
        "the list takes its gaps from the window it hangs in: compact (" +
            std::to_string(panel->layout()->contentsMargins().left()) + ")");
  const QRect room(stage.host.mapToGlobal(QPoint(0, 0)), stage.host.size());
  const QPoint button = stage.strip->list_button()->mapToGlobal(QPoint(0, 0));
  check(panel->geometry().bottom() < button.y(), "the list is above the strip's button");
  check(panel->geometry().right() == button.x() + stage.strip->list_button()->width() - 1,
        "its right edge on the button's (" + std::to_string(panel->geometry().right()) + " against " +
            std::to_string(button.x() + stage.strip->list_button()->width() - 1) + ")");
  check(room.contains(panel->geometry()), "and inside the window");
  check(panel->styleSheet().isEmpty(), "it carries no stylesheet of its own: the window's reaches it");
  check(panel->progress_bar(0)->height() == 4, "a row's bar is thin: the theme's compact gap (" +
                                                   std::to_string(panel->progress_bar(0)->height()) + ")");

  dress(stage.host, UiDensity::Spacious);
  QApplication::processEvents();
  const int spacious = ui::theme_px(&stage.host, QStringLiteral("space_xl"));
  check(panel->layout()->contentsMargins().left() == spacious && spacious == 18,
        "a change of density reaches the open list (" +
            std::to_string(panel->layout()->contentsMargins().left()) + ")");
  check(panel->progress_bar(0)->height() == 12, "and its bars (" +
                                                    std::to_string(panel->progress_bar(0)->height()) + ")");

  // A line far longer than the window is wide.
  const std::string longest(900, 'w');
  stage.strip->apply_pipeline_jobs_json(
      R"({"jobs":[{"id":"ex-1","kind":"extract","state":"running","status_text":")" + longest + R"("},
                  {"id":"tr-1","kind":"train","state":"queued"}]})");
  QApplication::processEvents();
  check(panel->width() <= room.width() && room.contains(panel->geometry()),
        "a very long line leaves the list inside the window (" + std::to_string(panel->width()) + " wide)");
  auto* line = panel->findChild<QLabel*>(QStringLiteral("jobListRowStatus"));
  check(line != nullptr && line->text().endsWith(QChar(0x2026)) && line->toolTip().size() > 900,
        "the line is cut short and whole in its tooltip");
  check(stage.host.minimumSizeHint().width() < 900, "and the window is not made wider by it");
}

// At twice the text size the list is measured with the larger font, not the one it was built with.
void test_large_text() {
  Stage stage(UiDensity::Comfortable, 2.0);
  stage.strip->apply_pipeline_jobs_json(kThree);
  stage.strip->list_button()->click();
  JobListPanel* panel = stage.panel();
  if (panel == nullptr) return check(false, "the list opened");
  QApplication::processEvents();
  auto* line = panel->findChild<QLabel*>(QStringLiteral("jobListRowStatus"));
  check(line != nullptr && line->text() == QStringLiteral("running 42% · frame 42/100"),
        "at 200% text a line that the window has room for is shown whole (" +
            (line ? line->text().toStdString() : "") + ")");
  check(line != nullptr && line->font().pixelSize() > 14,
        "in the large font (" + std::to_string(line ? line->font().pixelSize() : 0) + " px)");
  const QRect room(stage.host.mapToGlobal(QPoint(0, 0)), stage.host.size());
  check(room.contains(panel->geometry()), "and the list is inside the window");
}

void test_open_with_the_strip_hidden() {
  Stage stage;
  stage.control.reply("GET /jobs", 200, R"({"jobs":[{"id":"g1","status":"pending"}]})");
  check(stage.strip->isHidden(), "nothing is in progress: the strip is hidden");
  stage.strip->show_list(stage.pill);
  JobListPanel* panel = stage.panel();
  check(panel != nullptr && panel->isVisible(), "the list opens from another button all the same");
  if (panel == nullptr) return;
  check(panel->rows().empty() && !panel->empty_label()->isHidden(), "it says nothing is running");
  check(panel->width() == 16 * ui::theme_px(&stage.host, QStringLiteral("row_height")),
        "an empty list is no narrower than sixteen rows are tall (" + std::to_string(panel->width()) + ")");
  const QRect room(stage.host.mapToGlobal(QPoint(0, 0)), stage.host.size());
  check(panel->geometry().bottom() < stage.pill->mapToGlobal(QPoint(0, 0)).y() && room.contains(panel->geometry()),
        "it hangs above that button, inside the window");

  // With nothing to hang from, and the strip hidden, it sits in the window's bottom corner.
  panel->close();
  stage.strip->show_list();
  check(stage.strip->isHidden() && panel->isVisible() && room.contains(panel->geometry()) &&
            panel->geometry().bottom() > stage.pill->mapToGlobal(QPoint(0, 0)).y(),
        "opened from nowhere, the list is in the window's bottom corner");
  panel->close();
  stage.strip->show_list(stage.pill);

  check(pump_until([&] { return panel->rows().size() == 1; }), "the review queue arrives");
  check(panel->row_text(0) == QStringLiteral("Job Queue · 1 waiting for review"),
        "as its only row (" + panel->row_text(0).toStdString() + ")");
  check(room.contains(panel->geometry()) &&
            panel->geometry().bottom() < stage.pill->mapToGlobal(QPoint(0, 0)).y(),
        "the list is still above the button after it grew a row");

  // What waits for review brings the strip up, and then the list hangs from the strip's button.
  const QPushButton* open = stage.strip->open_button();
  check(!stage.strip->isHidden() && !open->isHidden() &&
            stage.strip->summary_text() == QStringLiteral("Job Queue: 1 waiting for review"),
        "the strip comes up to say what waits (" + stage.strip->summary_text().toStdString() + ")");
  panel->close();
  // A wider window since the list button was last placed: the list hangs from the button on show.
  stage.host.resize(stage.host.width() + 120, stage.host.height());
  settle();
  stage.strip->show_list();
  const QRect wider(stage.host.mapToGlobal(QPoint(0, 0)), stage.host.size());
  check(panel->isVisible() && wider.contains(panel->geometry()) &&
            panel->geometry().bottom() < open->mapToGlobal(QPoint(0, 0)).y() &&
            panel->geometry().right() + 1 == open->mapToGlobal(QPoint(open->width(), 0)).x(),
        "opened from nowhere now, the list hangs above the strip's own button, right edges together");
}

}  // namespace

int main(int argc, char* argv[]) {
  rp::dashboard::test::IsolatedSettings isolated_settings;
  QApplication app(argc, argv);
  test_rows_and_buttons();
  test_rows_stay_while_the_jobs_do();
  test_other_jobs_in_the_same_places();
  test_stop_and_open_from_a_row();
  test_keyboard_and_asking();
  test_theme_and_place();
  test_large_text();
  test_open_with_the_strip_hidden();

  std::cout << "job_list_gui_test: " << (g_checks - g_failures) << "/" << g_checks << " passed\n";
  return g_failures == 0 ? 0 : 1;
}
