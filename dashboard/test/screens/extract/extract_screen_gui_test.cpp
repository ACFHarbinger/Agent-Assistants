// Offscreen GUI test for the Extract screen layout that follows Image-Toolkit's Extract tab:
// cut marks separate from the range, the persistent Output folder row, the gallery as a
// full-width pane, the action strip under the player, one Extraction Settings page,
// the recents combo, Hold GIF/MP4 without a tab switch, the Process/Cancel Queue toggle,
// open-tab tiles and the right_tab_index clamp. No control server: there is no API client.

#include <QAction>
#include <QApplication>
#include <QComboBox>
#include <QKeyEvent>
#include <QLineEdit>
#include <QListWidget>
#include <QMenu>
#include <QProgressBar>
#include <QPushButton>
#include <QSplitter>
#include <QTabWidget>
#include <QTemporaryDir>
#include <QToolButton>

#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>

#include "screens/extract/extract_screen.hpp"
#include "support/isolated_settings.hpp"

using namespace rp::dashboard;
using namespace rp::dashboard::extract;

namespace {

int failures = 0;

void expect(bool cond, const std::string& msg) {
  if (!cond) {
    std::cerr << "FAIL: " << msg << "\n";
    ++failures;
  }
}

QLineEdit* options_out_dir_field(ExtractOptionsPanel* panel) {
  for (auto* edit : panel->findChildren<QLineEdit*>()) {
    if (edit->placeholderText().startsWith("Default: $ROGUE_PLAY_DATA/extract")) return edit;
  }
  return nullptr;
}

}  // namespace

int main(int argc, char** argv) {
  rp::dashboard::test::IsolatedSettings isolated_settings;
  qputenv("QT_QPA_PLATFORM", "offscreen");
  QApplication app(argc, argv);

  QTemporaryDir tmp("/var/tmp/extract_screen_gui_XXXXXX");
  expect(tmp.isValid(), "temp dir under /var/tmp");
  const std::filesystem::path root(tmp.path().toStdString());
  std::filesystem::create_directories(root / "episodes");
  std::filesystem::create_directories(root / "out-a");
  std::filesystem::create_directories(root / "out-b");
  for (const char* name : {"probe-a.mp4", "probe-b.mp4", "probe-c.mp4"}) {
    std::ofstream(root / "episodes" / name) << "fake";
  }
  qputenv("ROGUE_PLAY_DATA", (root / "data").string().c_str());

  ExtractScreenWidget w;
  w.set_data_root((root / "data").string());
  w.resize(1600, 1000);
  w.show();
  app.processEvents();

  // --- Layout: three side tabs, gallery is a full-width pane, short subtab names ---
  expect(w.side_tabs()->count() == 3, "three side tabs");
  expect(w.side_tabs()->tabText(0) == "Extraction Settings", "first side tab is Extraction Settings");
  expect(w.side_tabs()->tabText(1) == "Queue" && w.side_tabs()->tabText(2) == "Recents",
         "Queue and Recents side tabs");
  expect(w.output_splitter() && w.output_splitter()->count() == 2, "output splitter has two panes");
  expect(w.output_splitter()->widget(1) == w.gallery_panel(), "gallery is the bottom pane");
  expect(w.output_splitter()->widget(0) == w.gallery_splitter(), "media + workspace on top");
  expect(w.gallery_splitter()->count() == 2, "gallery_splitter keeps two panes");
  expect(w.mode_tabs()->tabText(0) == "Video" && w.mode_tabs()->tabText(1) == "Image",
         "subtabs are Video / Image");
  auto* settings_page = w.side_tabs()->widget(0);
  expect(settings_page->isAncestorOf(w.options_panel()),
         "options panel is on the Extraction Settings page");
  expect(settings_page->isAncestorOf(w.export_panel()), "export panel is on the Extraction Settings page");
  expect(settings_page->isAncestorOf(w.recents_combo()), "recents combo heads the settings page");
  expect(w.output_dir_edit() != nullptr && w.output_dir_edit()->isVisible(),
         "output folder row is visible");
  expect(w.output_dir_edit()->placeholderText().startsWith("Default: "),
         "output folder row shows the default as placeholder");

  // --- Folder and open-tab tiles ---
  w.open_episode_folder(QString::fromStdString((root / "episodes").string()));
  app.processEvents();
  const QString vid_a = QString::fromStdString((root / "episodes" / "probe-a.mp4").string());
  const QString vid_b = QString::fromStdString((root / "episodes" / "probe-b.mp4").string());
  w.open_video_file(vid_b, true);
  w.open_video_file(vid_a, true);
  app.processEvents();
  expect(w.folder_media_grid()->video_count() == 3, "folder grid keeps 3 videos");
  expect(w.folder_media_grid()->is_open_video(vid_b), "probe-b tile is marked open in a tab");
  expect(!w.folder_media_grid()->is_open_video(
             QString::fromStdString((root / "episodes" / "probe-c.mp4").string())),
         "probe-c tile is not open");
  // G14: opening a video from elsewhere keeps the scanned folder.
  std::filesystem::create_directories(root / "elsewhere");
  std::ofstream(root / "elsewhere" / "probe-d.mp4") << "fake";
  w.open_video_file(QString::fromStdString((root / "elsewhere" / "probe-d.mp4").string()), true);
  expect(w.folder_media_grid()->video_count() == 3, "folder grid survives a video from elsewhere");
  w.open_video_file(vid_a, true);

  // --- G1: cut marks are separate from the range ---
  auto* p = w.player();
  p->seek_to_ms(2000, true);
  p->set_range_start_here();
  p->seek_to_ms(9000, true);
  p->set_range_end_here();
  expect(!p->add_cut_enabled(), "Add Cut disabled before cut marks");
  p->seek_to_ms(5000, true);
  p->set_cut_start_here();
  p->seek_to_ms(4000, true);
  p->set_cut_end_here();
  expect(!p->add_cut_enabled(), "Add Cut disabled when cut end is before cut start");
  p->seek_to_ms(4000, true);
  p->set_cut_start_here();
  p->seek_to_ms(5000, true);
  p->set_cut_end_here();
  expect(p->cut_start_button_text().startsWith("Cut Start ["), "Cut Start shows its time");
  expect(p->add_cut_enabled(), "Add Cut enabled with end > start");
  p->add_cut_from_marks();
  const auto* tab = p->session().active();
  expect(tab && tab->cuts.size() == 1 && tab->cuts[0].start_ms == 4000 && tab->cuts[0].end_ms == 5000,
         "Add Cut adds the marked 4-5 s cut");
  expect(tab && tab->start_ms == 2000 && tab->end_ms == 9000, "Add Cut leaves the 2-9 s range");
  expect(!p->pending_cut_start_ms() && !p->pending_cut_end_ms(), "Add Cut resets the marks");
  expect(p->cut_start_button_text() == "Set Cut Start", "Cut Start label resets");
  p->seek_to_ms(6000, true);
  p->set_cut_start_here();
  p->open_video(vid_b, true);
  expect(!p->pending_cut_start_ms(), "switching video drops pending cut marks");
  p->open_video(vid_a, true);
  app.processEvents();

  // --- G7 / G4: action strip labels show the effective duration after cuts ---
  expect(w.strip_extract_button()->text() == "Extract Range (00:06)",
         "Extract label shows 00:06 (" + w.strip_extract_button()->text().toStdString() + ")");
  expect(w.strip_mp4_button()->text() == "MP4 (00:06)", "MP4 label shows 00:06");
  expect(w.strip_gif_button()->text() == "GIF (00:06)", "GIF label shows 00:06");
  expect(w.strip_extract_button()->isEnabled() == w.export_panel()->can_extract(),
         "strip uses the export panel's enable rule");
  // Extract with no API reaches the shared status line under the player.
  w.strip_extract_button()->click();
  expect(w.run_status_label()->text() == "Extract: control API not connected",
         "strip status shows the extract result (" + w.run_status_label()->text().toStdString() + ")");
  expect(!w.run_progress_bar()->isVisible(), "no progress bar without a running job");
  p->clear_range();
  app.processEvents();
  expect(w.strip_extract_button()->text() == "Extract Full Video", "no range: Extract Full Video");

  // --- The A/B loop moved into a menu; its L key still goes through the player's key filter ---
  {
    // A text field with focus swallows player keys by design; start from no focus.
    if (QWidget* f = QApplication::focusWidget()) f->clearFocus();
    auto press_key = [&](Qt::Key key, Qt::KeyboardModifiers mods = Qt::NoModifier) {
      QKeyEvent ev(QEvent::KeyPress, key, mods);
      QApplication::sendEvent(p, &ev);
      app.processEvents();
    };
    p->seek_to_ms(3000, true);
    press_key(Qt::Key_A);
    p->seek_to_ms(7000, true);
    press_key(Qt::Key_B);
    const auto* ab = p->session().active() ? &p->session().active()->ab_loop : nullptr;
    expect(ab && ab->a_ms == 3000 && ab->b_ms == 7000, "A and B keys set the loop points");
    const bool before = ab && ab->enabled;
    press_key(Qt::Key_L);
    const bool after = ab && ab->enabled;
    expect(before != after, "L key toggles the A/B loop");
    expect(p->loop_button()->text() == (after ? "Loop: on" : "Loop"), "Loop button shows the loop state");
    press_key(Qt::Key_A, Qt::ShiftModifier);
    expect(ab && !ab->enabled && !ab->a_ms && !ab->b_ms, "Shift+A clears the loop");
    expect(p->loop_button()->text() == "Loop", "Loop button resets after clearing");
  }

  // --- G2: Output folder row binds both ways ---
  const QString out_a = QString::fromStdString((root / "out-a").string());
  const QString out_b = QString::fromStdString((root / "out-b").string());
  w.side_tabs()->setCurrentIndex(1);
  w.queue_panel()->add_hold_item(w.options_panel()->options(), HoldKind::Extract, 12000,
                                 "2026-12-16T20:00:00Z");
  w.output_dir_edit()->setText(out_a);
  emit w.output_dir_edit()->editingFinished();
  expect(w.options_panel()->options().out_dir == out_a.toStdString(), "top row sets options out_dir");
  expect(w.queue_panel()->model().hold_items().front().options.out_dir == out_a.toStdString(),
         "top row retargets held items");
  auto* form_field = options_out_dir_field(w.options_panel());
  expect(form_field != nullptr, "options form output field found");
  if (form_field) {
    expect(form_field->text() == out_a, "options form shows the top row's folder");
    form_field->setText(out_b);
    app.processEvents();
    expect(w.output_dir_edit()->text() == out_b, "options form edit shows in the top row");
  }
  w.queue_panel()->model().clear_hold();
  w.queue_panel()->refresh_ui();

  // --- G10: Hold GIF from the strip menu, no forced tab switch ---
  w.side_tabs()->setCurrentIndex(0);
  QAction* hold_gif = nullptr;
  for (QAction* act : w.strip_hold_button()->menu()->actions()) {
    if (act->objectName() == "extractHoldGif") hold_gif = act;
  }
  expect(hold_gif != nullptr && hold_gif->isEnabled(), "Hold GIF action enabled");
  if (hold_gif) hold_gif->trigger();
  expect(w.queue_panel()->model().hold_items().size() == 1 &&
             w.queue_panel()->model().hold_items().front().kind == HoldKind::ExportGif,
         "Hold GIF adds a GIF item");
  expect(w.side_tabs()->currentIndex() == 0, "holding does not switch the side tab");
  w.queue_panel()->model().clear_hold();
  w.queue_panel()->refresh_ui();

  // --- G8: recents combo follows the recents model ---
  w.recents_panel()->record_run(RecentRunKind::Extract, w.options_panel()->options(),
                                w.options_panel()->settings(), "2026-12-16T20:00:00Z", 0, 12000);
  expect(w.recents_combo()->count() ==
             static_cast<int>(w.recents_panel()->model().entries().size()) &&
             w.recents_combo()->count() >= 1,
         "recents combo lists the recents");

  // --- G5: an old session's right_tab_index (Gallery = 4) is clamped ---
  auto session = w.capture_session();
  session.right_tab_index = 4;
  w.restore_session(session);
  expect(w.side_tabs()->currentIndex() == 2, "old right_tab_index 4 clamps to the last tab");
  expect(w.output_dir_edit()->text() == out_b, "restore keeps the output row in sync");

  // --- G9: Process Queue / Cancel Queue toggle, done/total, side by side when wide ---
  {
    ExtractQueuePanel queue;
    queue.resize(1400, 500);
    queue.show();
    app.processEvents();
    expect(queue.side_by_side(), "queue boxes side by side when wide");
    queue.resize(500, 600);
    app.processEvents();
    expect(!queue.side_by_side(), "queue boxes stacked when narrow");
    auto* process = queue.findChild<QPushButton*>("extractProcessQueueButton");
    expect(process && process->text() == "Process Queue" && !process->isEnabled(),
           "Process Queue disabled with nothing on hold");
    ExtractOptionsState opts;
    opts.source = "/var/tmp/probe-a.mp4";
    queue.add_hold_item(opts, HoldKind::Extract, 1000, "t0");
    expect(process->isEnabled(), "Process Queue enabled with an item on hold");
    QObject::connect(&queue, &ExtractQueuePanel::start_hold_item_requested,
                     [&queue](const HoldItem&) { queue.note_dispatched_job("job-1"); });
    QString cancelled;
    QObject::connect(&queue, &ExtractQueuePanel::cancel_server_job_requested,
                     [&cancelled](const QString& id) { cancelled = id; });
    process->click();
    expect(process->text() == "Cancel Queue", "running queue shows Cancel Queue");
    expect(queue.run_progress_text() == "0/1", "run shows 0/1");
    queue.sync_server_jobs_json(R"({"jobs":[{"id":"job-1","kind":"extract","state":"running"}]})");
    expect(process->text() == "Cancel Queue", "still Cancel Queue while job-1 runs");
    process->click();
    expect(cancelled == "job-1", "Cancel Queue cancels the job it started");
    expect(process->text() == "Process Queue", "Cancel Queue turns back into Process Queue");

    queue.add_hold_item(opts, HoldKind::Extract, 1000, "t1");
    QObject::disconnect(&queue, &ExtractQueuePanel::start_hold_item_requested, nullptr, nullptr);
    QObject::connect(&queue, &ExtractQueuePanel::start_hold_item_requested,
                     [&queue](const HoldItem&) { queue.note_dispatched_job("job-2"); });
    process->click();
    queue.sync_server_jobs_json(R"({"jobs":[{"id":"job-2","kind":"extract","state":"succeeded"}]})");
    expect(queue.run_progress_text() == "1/1", "finished run shows 1/1");
    expect(!queue.queue_running() && process->text() == "Process Queue",
           "finished run returns to Process Queue");
  }

  if (failures == 0) std::cout << "extract_screen_gui_test: ALL PASS\n";
  return failures == 0 ? 0 : 1;
}
