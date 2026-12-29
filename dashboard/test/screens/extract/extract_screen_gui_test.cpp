// Offscreen GUI test for the Extract screen layout that follows Image-Toolkit's Extract tab:
// cut marks separate from the range, the persistent Output folder row, the gallery as a
// full-width pane, the action strip under the player, one Extraction Settings page,
// the recents combo, Hold GIF/MP4 without a tab switch, the Process/Cancel Queue toggle,
// open-tab tiles and the right_tab_index clamp. No control server: there is no API client.

#include <QAbstractItemView>
#include <QAction>
#include <QAbstractItemView>
#include <QAction>
#include <QApplication>
#include <QCheckBox>
#include <QImage>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QComboBox>
#include <QElapsedTimer>
#include <QGroupBox>
#include <QKeyEvent>
#include <QLineEdit>
#include <QListWidget>
#include <QMenu>
#include <QMessageBox>
#include <QMouseEvent>
#include <QProgressBar>
#include <QPushButton>
#include <QScrollArea>
#include <QSplitter>
#include <QTabWidget>
#include <QTemporaryDir>
#include <QTimer>
#include <QToolButton>
#include <QUrl>

#include <algorithm>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>

#include "../ca_tasks/fake_control.hpp"
#include "screens/extract/extract_screen.hpp"
#include "support/density_round.hpp"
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

// The panel keeps the width its two boxes need one above the other. `width` 1 is as narrow as it goes.
void check_queue_follows_density(int width) {
  auto* queue = new ExtractQueuePanel;
  ExtractOptionsState opts;
  for (const char* source :
       {"/var/tmp/probe-a.mp4", "/var/tmp/An episode with a long name - 02.mkv", "/var/tmp/c.mp4"}) {
    opts.source = source;
    queue->add_hold_item(opts, HoldKind::Extract, 1000, "t0");
  }
  queue->sync_server_jobs_json(R"({"jobs":[{"id":"job-1","kind":"extract","state":"running","progress":0.4},
    {"id":"job-2","kind":"extract","state":"succeeded"},
    {"id":"job-3","kind":"extract","state":"failed","error":"no such file"}]})");
  const QStringList problems = test::density_round(queue, {width, 800}, [&](QStringList& found) {
    const auto boxes = queue->findChildren<QGroupBox*>();
    int need = 0;
    for (auto* box : boxes) {
      box->layout()->activate();
      need = std::max(need, box->minimumSizeHint().width());
    }
    const QMargins m = queue->layout()->contentsMargins();
    need += m.left() + m.right();
    if (width == 1 && queue->width() != need)
      found << QString("the panel is %1 px wide, not %2").arg(queue->width()).arg(need);
    if (const QString cut = test::cut_child(queue); !cut.isEmpty()) found << cut;
    QList<test::MeasuredRow> rows;
    for (auto* box : boxes) rows << test::MeasuredRow{box, box->geometry(), {queue->minimumWidth(), 0}, {need, 0}};
    return rows;
  });
  expect(problems.isEmpty(), "the queue panel at " + std::to_string(width) + " px follows the density:\n  " +
                                 problems.join("\n  ").toStdString());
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
  expect(w.queue_panel()->model().hold_items().front().options.out_dir.empty(),
         "top row changes only future jobs");
  auto* form_field = options_out_dir_field(w.options_panel());
  expect(form_field != nullptr, "options form output field found");
  if (form_field) {
    expect(form_field->text() == out_a, "options form shows the top row's folder");
    form_field->setText(out_b);
    app.processEvents();
    expect(w.output_dir_edit()->text() == out_b, "options form edit shows in the top row");
    expect(w.queue_panel()->model().hold_items().front().options.out_dir.empty(),
           "options form preserves the held output folder");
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

  check_queue_follows_density(1);
  check_queue_follows_density(1000);

  // --- A folder loaded over an open video keeps that video as the extraction source ---
  // It used to take the source over, which greyed Snapshot, GIF and MP4, again after each restart.
  {
    const QString episodes = QString::fromStdString((root / "episodes").string());
    ExtractScreenWidget f;
    f.set_data_root((root / "data").string());
    f.resize(1600, 1000);
    f.show();
    app.processEvents();

    f.open_episode_folder(episodes);
    app.processEvents();
    expect(f.active_source_is_folder(), "no video open: the folder is the source");
    expect(f.strip_folder_button() && !f.strip_folder_button()->isVisible(),
           "no second Extract Folder button while the folder is the source");

    f.open_video_file(vid_a, true);
    app.processEvents();
    f.open_episode_folder(episodes);
    app.processEvents();
    expect(!f.active_source_is_folder(), "a folder loaded over an open video leaves the video as the source");
    expect(f.active_source_path() == vid_a, "the open video is still the source path");
    expect(f.strip_snapshot_button()->isEnabled(), "Snapshot Frame stays enabled with a folder loaded");
    expect(f.strip_mp4_button()->isEnabled() && f.strip_gif_button()->isEnabled(),
           "MP4 and GIF stay enabled with a folder loaded");
    expect(f.strip_extract_button()->text() == "Extract Full Video", "Extract still targets the open video");
    expect(f.strip_folder_button() && f.strip_folder_button()->isVisible() &&
               f.strip_folder_button()->isEnabled(),
           "Extract Folder stays reachable with a video open");

    const auto saved = f.capture_session();
    {
      ExtractScreenWidget g;
      g.set_data_root((root / "data").string());
      g.show();
      g.restore_session(saved);
      app.processEvents();
      expect(!g.active_source_is_folder() && g.strip_snapshot_button()->isEnabled(),
             "after a restart the open video is still the source");
      expect(g.folder_media_grid()->video_count() == 3, "after a restart the loaded folder is still listed");
    }
    {
      // A session written by the previous build: folder as the source, the video in the player tabs.
      auto old = saved;
      old.scanned_folder_path.clear();
      old.active_video_is_folder = true;
      old.active_video_path = episodes.toStdString();
      old.options.source = episodes.toStdString();
      old.options.source_is_folder = true;
      ExtractScreenWidget h;
      h.set_data_root((root / "data").string());
      h.show();
      h.restore_session(old);
      app.processEvents();
      expect(!h.active_source_is_folder() && h.strip_snapshot_button()->isEnabled(),
             "a session saved with a folder source comes back with its video as the source");
      expect(h.folder_media_grid()->video_count() == 3, "and still lists that folder");
    }

    // --- The action strip never scrolls away, and the output gallery keeps a usable height ---
    f.resize(1110, 770);
    app.processEvents();
    app.processEvents();
    expect(f.folder_media_grid()->isVisible(), "Available Media is showing");
    for (QPushButton* b : {f.strip_snapshot_button(), f.strip_extract_button()}) {
      expect(!b->visibleRegion().isEmpty(),
             "action strip is on screen in a short window (" + b->text().toStdString() + ")");
    }
    auto* page = f.findChild<QScrollArea*>("extractPageScroll");
    expect(page != nullptr, "the Extract page scrolls as one page");
    if (page) {
      expect(!page->isAncestorOf(f.strip_snapshot_button()), "the action strip is outside the scrolling page");
      expect(page->isAncestorOf(f.gallery_panel()), "the gallery is on the scrolling page");
    }
    expect(f.gallery_panel()->height() >= 440,
           "output gallery fits a row of frames (" + std::to_string(f.gallery_panel()->height()) + " px)");

    // --- Extraction resolution on the strip, bound to Extraction Settings > Output size ---
    QComboBox* size = f.strip_size_combo();
    expect(size != nullptr && !size->visibleRegion().isEmpty(), "Extract at is on the action strip");
    if (size) {
      expect(size->currentData().toString() == "native", "Extract at defaults to Native");
      size->setCurrentIndex(size->findData(QStringLiteral("720p")));
      emit size->activated(size->currentIndex());
      app.processEvents();
      expect(f.options_panel()->options().size == ExtractSize::P720, "Extract at sets the output size");
      auto o = f.options_panel()->options();
      o.size = ExtractSize::P480;
      f.options_panel()->set_options(o);
      f.export_panel()->set_options(f.options_panel()->options());
      app.processEvents();
      expect(size->currentData().toString() == "480p", "Extract at follows the output size");
    }

    // --- Player resolution: Native by default, remembered with the player session ---
    auto* res = f.player()->findChild<QComboBox*>("extractPlayerResolution");
    expect(res != nullptr, "player has a resolution selector");
    if (res) {
      expect(res->currentData().toInt() == 0, "player resolution defaults to Native");
      res->setCurrentIndex(res->findData(480));
      app.processEvents();
      expect(f.player()->session().preferences().video_height == 480, "player resolution is stored");
      const QString json = f.player()->save_session_json();
      res->setCurrentIndex(res->findData(0));
      f.player()->restore_session_json(json);
      expect(res->currentData().toInt() == 480, "player resolution is restored");
    }

    // --- Extract Folder runs the whole folder, without the open video's range or cuts ---
    {
      auto o = f.options_panel()->options();
      o.range = TimeRangeMs{2000, 9000};
      o.cuts_ms = {{4000, 5000}};
      f.options_panel()->set_options(o);
      f.export_panel()->set_options(f.options_panel()->options());
      QString body;
      const auto conn = QObject::connect(f.export_panel(), &ExtractExportPanel::extract_requested,
                                         [&body](const QString& json) { body = json; });
      f.strip_folder_button()->click();
      app.processEvents();
      QObject::disconnect(conn);
      const QJsonObject payload =
          QJsonDocument::fromJson(body.toUtf8()).object().value("payload").toObject();
      expect(payload.value("source").toString() == episodes, "Extract Folder sends the folder as the source");
      expect(payload.value("range").isNull(), "Extract Folder leaves out the open video's range");
      expect(!payload.contains("cuts_ms"), "Extract Folder leaves out the open video's cuts");
      expect(f.active_source_path() == vid_a, "the open video is still the source afterwards");

      auto* hold_folder = f.findChild<QAction*>("extractHoldFolder");
      expect(hold_folder != nullptr && hold_folder->isVisible(), "the folder can be put on hold");
      if (hold_folder) {
        hold_folder->trigger();
        const auto& held = f.queue_panel()->model().hold_items();
        expect(!held.empty() && held.back().options.source == episodes.toStdString() &&
                   held.back().options.source_is_folder && !held.back().options.range.has_value() &&
                   held.back().options.cuts_ms.empty(),
               "the held item is the whole folder");
      }
    }
    // Return is the player's "extract" shortcut, through an application-wide key filter. A Return
    // that belongs to a dropdown must not reach it. Qt picks the item on the Return's
    // ShortcutOverride and closes the popup first, so the KeyPress arrives with no popup open;
    // on X11 the popup does not reliably hold the application focus either.
    {
      int range_requests = 0;
      const auto conn = QObject::connect(f.player(), &ExtractPlayerWidget::extract_range_requested,
                                         [&range_requests]() { ++range_requests; });
      const auto send = [&app](QObject* to, QEvent::Type type, int key) {
        if (auto* focused = QApplication::focusWidget()) focused->clearFocus();
        QKeyEvent ev(type, key, Qt::NoModifier);
        QApplication::sendEvent(to, &ev);
        app.processEvents();
      };
      QComboBox* combo = f.strip_size_combo();
      combo->showPopup();
      app.processEvents();
      expect(QApplication::activePopupWidget() != nullptr, "the dropdown opens");
      combo->view()->setCurrentIndex(combo->view()->model()->index(1, 0));
      send(combo->view(), QEvent::ShortcutOverride, Qt::Key_Return);
      expect(QApplication::activePopupWidget() == nullptr, "Return closes the dropdown");
      expect(combo->currentData().toString() == "480p", "Return picks the highlighted item");
      send(f.player(), QEvent::KeyPress, Qt::Key_Return);
      expect(range_requests == 0, "the Return that picked a dropdown item does not extract");
      send(f.player(), QEvent::KeyRelease, Qt::Key_Return);

      combo->showPopup();
      app.processEvents();
      send(combo->view(), QEvent::KeyPress, Qt::Key_Return);
      expect(range_requests == 0, "keys typed into an open dropdown do not reach the player");
      send(f.player(), QEvent::KeyRelease, Qt::Key_Return);
      combo->hidePopup();
      app.processEvents();

      send(f.player(), QEvent::ShortcutOverride, Qt::Key_Return);
      send(f.player(), QEvent::KeyPress, Qt::Key_Return);
      send(f.player(), QEvent::KeyRelease, Qt::Key_Return);
      expect(range_requests == 1, "Return with no dropdown involved still extracts");
      QObject::disconnect(conn);
    }
    // A saved folder configuration is an explicit choice of source; opening a video takes it back.
    f.open_episode_folder(episodes, true);
    app.processEvents();
    expect(f.active_source_is_folder(), "loading a folder configuration makes the folder the source");
    f.open_video_file(vid_b, true);
    app.processEvents();
    expect(!f.active_source_is_folder() && f.active_source_path() == vid_b,
           "opening a video takes the source back");
  }

  // --- Every started extraction is followed until it ends, with the server's status text ---
  {
    ExtractScreenWidget r;
    r.show();
    app.processEvents();
    QStringList announced;
    QObject::connect(&r, &ExtractScreenWidget::status_message,
                     [&](const QString& m) { announced << m; });
    const std::string first(32, 'a'), second(32, 'b');
    auto row = [](const std::string& id, const std::string& state, const std::string& progress,
                  const std::string& text, const std::string& error = "") {
      return std::string(R"({"kind":"extract","id":")") + id + R"(","state":")" + state +
             R"(","progress":)" + progress + R"(,"status_text":")" + text + R"(","error":")" +
             error + R"("})";
    };
    auto feed = [&](const std::string& a, const std::string& b) {
      r.apply_jobs_response(R"({"jobs":[)" + b + "," + a + "]}");
      app.processEvents();
    };
    auto label = [&] { return r.run_status_label()->text(); };
    r.track_extract_job(QString::fromStdString(first));
    r.track_extract_job(QString::fromStdString(second));

    feed(row(first, "running", "0.42", "analysing frame 2,300 of 5,719"),
         row(second, "queued", "null", ""));
    expect(r.run_progress_bar()->isVisible() && r.run_progress_bar()->value() == 42,
           "the bar follows the running job even when a newer one is queued");
    expect(label() == "Extracting: analysing frame 2,300 of 5,719 (+1 more)",
           "a running job shows the server's status text (" + label().toStdString() + ")");

    feed(row(first, "succeeded", "1.0", "done"), row(second, "running", "0.20", "writing frames"));
    expect(announced.contains("Extract finished: aaaaaaaa"),
           "the first job's completion is announced after a second one was started");
    expect(r.run_progress_bar()->value() == 20, "the bar moves on to the second job");
    expect(label() == "Extracting: writing frames", "and so does the text");

    int asked = 0;
    r.set_close_prompt([&](int running) {
      asked = running;
      return false;
    });
    expect(!r.confirm_close() && asked == 1, "closing while a job runs asks, and can be refused");

    feed(row(first, "succeeded", "1.0", "done"),
         row(second, "cancelled", "0.20", "writing frames",
             R"(Traceback (most recent call last):\n  File x\npipeline.src.operations.job._Cancelled)"));
    expect(label() == "Extract cancelled",
           "a cancelled job says so instead of printing its traceback (" + label().toStdString() + ")");
    expect(!r.run_progress_bar()->isVisible(), "no bar once every job has ended");
    asked = 0;
    expect(r.confirm_close() && asked == 0, "closing with nothing running does not ask");

    const std::string third(32, 'c');
    r.track_extract_job(QString::fromStdString(third));
    r.apply_jobs_response(R"({"jobs":[)" +
                          row(third, "failed", "0.05", "", R"(Traceback\n  File x\nOSError: disk full)") + "]}");
    expect(label() == "Extract failed: OSError: disk full",
           "a failed job shows the last line of its error (" + label().toStdString() + ")");
  }

  // --- The job list is polled without per-frame results, and a row still counts its frames ---
  {
    const std::string id(32, 'd');
    rp::dashboard::test::FakeControl fake;
    fake.reply("GET /jobs/pipeline?summary=1", 200,
               QByteArray::fromStdString(R"({"jobs":[{"kind":"extract","id":")" + id +
                                         R"(","state":"succeeded","result":{"count":3}}]})"));
    ExtractScreenWidget p;
    p.set_api_client(fake.make_client(&p));
    QElapsedTimer clock;
    clock.start();
    while (!p.queue_panel()->model().find_job(id) && clock.elapsed() < 5000)
      app.processEvents(QEventLoop::AllEvents, 50);
    expect(fake.count("GET", "/jobs/pipeline?summary=1") >= 1, "the job list is polled with ?summary=1");
    expect(fake.count("GET", "/jobs/pipeline") == 0, "and never in its full form");
    const auto job = p.queue_panel()->model().find_job(id);
    expect(job && job->frames_extracted == 3, "a summary row gives the frame count from count");
  }

  // The keyboard, both buttons and a restored hold submit through the same
  // checks and send the same payload. Observe the actual HTTP request.
  {
    rp::dashboard::test::FakeControl fake;
    fake.reply("GET /jobs/pipeline?summary=1", 200, R"({"jobs":[]})");
    fake.reply("POST /jobs/pipeline", 201, R"({"id":"0123456789abcdef0123456789abcdef"})");
    ExtractScreenWidget screen;
    screen.set_data_root((root / "data").string());
    screen.open_video_file(vid_a, true);
    screen.set_api_client(fake.make_client(&screen));
    auto* panel = screen.options_panel();
    auto* mode = panel->findChild<QComboBox*>("extractMode");
    auto* profile = panel->findChild<QComboBox*>("extractProfile");
    auto* frames = panel->findChild<QCheckBox*>("extractFramesOnly");
    auto* catalog = panel->findChild<QCheckBox*>("extractCatalog");
    expect(mode && profile && frames && catalog, "extraction controls are available");
    if (!mode || !profile || !frames || !catalog) return 1;
    expect(profile->isEnabled() && !frames->isEnabled(), "v0 offers profiles only");
    ExtractSettings settings;
    settings.threads = 3;
    settings.frame_prefix = "first";
    settings.default_out_dir = out_a.toStdString();
    panel->set_settings(settings);
    panel->set_range(TimeRangeMs{100, 1000});
    panel->set_cuts({{200, 300}});
    mode->setCurrentIndex(mode->findData("interval"));
    frames->click();
    expect(frames->isChecked() && !profile->isEnabled() && !catalog->isEnabled() && !catalog->isChecked(),
           "Frames Only disables analysis controls");
    screen.strip_hold_button()->click();
    const auto saved = json_util::json_stringify(screen.queue_panel()->model().save_state_json());
    auto post = [&](int count) {
      QElapsedTimer clock;
      clock.start();
      while (fake.count("POST", "/jobs/pipeline") < count && clock.elapsed() < 5000)
        app.processEvents(QEventLoop::AllEvents, 25);
      expect(fake.count("POST", "/jobs/pipeline") == count, "one request per extraction action");
      for (auto it = fake.seen().crbegin(); it != fake.seen().crend(); ++it) {
        if (it->method == "POST" && it->target == "/jobs/pipeline")
          return QJsonDocument::fromJson(it->body).object().value("payload").toObject();
      }
      return QJsonObject{};
    };
    screen.strip_extract_button()->click();
    const auto first = post(1);
    expect(first["frames_only"].toBool() && !first["catalog"].toBool(true) && !first.contains("profile") &&
               first["threads"].toInt() == 3 && first["output_root"].toString() == out_a &&
               first["frame_prefix"].toString() == "first" && first["cuts_ms"].toArray().size() == 1,
           "Frames Only POST includes applied settings and cuts");
    mode->setCurrentIndex(mode->findData("v0"));
    profile->setCurrentIndex(profile->findData("stitch"));
    expect(!frames->isChecked() && !frames->isEnabled() && catalog->isChecked(),
           "v0 restores catalog and clears Frames Only");
    settings.threads = 7;
    settings.frame_prefix = "second";
    panel->set_settings(settings);
    panel->set_cuts({});
    screen.output_dir_edit()->setText(out_b);
    emit screen.output_dir_edit()->editingFinished();
    emit screen.player()->extract_range_requested();
    const auto second = post(2);
    expect(second["mode"].toString() == "v0" && second["profile"].toString() == "stitch" &&
               !second.contains("frames_only") && second["threads"].toInt() == 7 &&
               second["output_root"].toString() == out_b, "keyboard submits the stitch profile");
    emit screen.export_panel()->extract_clicked();
    expect(post(3) == second, "panel and shortcut produce identical jobs");
    expect(json_util::json_stringify(screen.queue_panel()->model().save_state_json()) == saved,
           "changing mode, folder, cuts and settings does not edit the persistent queue");
    json_util::JsonValue restored;
    expect(json_util::json_parse(saved, restored), "saved queue parses");
    screen.queue_panel()->model().load_state_json(restored, settings);
    screen.queue_panel()->start_queue_execution();
    expect(post(4) == first, "restored hold sends the original job byte for byte");
    const auto& recent = screen.recents_panel()->model().entries();
    expect(!recent.empty() && recent.front().options.frames_only,
           "recents records the held request rather than the live state");
    bool confirmed = false;
    panel->set_range(TimeRangeMs{0, 150000});
    QTimer::singleShot(0, [&confirmed]() {
      if (auto* dialog = qobject_cast<QMessageBox*>(QApplication::activeModalWidget())) {
        confirmed = true;
        dialog->done(QMessageBox::No);
      }
    });
    screen.submit_extract_now();
    app.processEvents();
    expect(confirmed && fake.count("POST", "/jobs/pipeline") == 4,
           "declining a long extraction also blocks shortcut submission");
  }

  {
    ExtractScreen screen;
    const auto hints = screen.shortcuts();
    const auto has_hint = [&](const char* key) {
      return std::any_of(hints.begin(), hints.end(),
                         [&](const ShortcutHint& hint) { return hint.keys == key; });
    };
    expect(has_hint("K") && has_hint("H") && has_hint("U") && has_hint("B"),
           "Extract shortcut help lists Keep, Hide, Uncertain and Bridge");
    expect(has_hint("Z / Ctrl+Z") && has_hint("[ / ]"),
           "Extract shortcut help lists Undo and shot brackets");
  }

  // A late /extract/outputs reply must not replace a newer folder.
  {
    rp::dashboard::test::FakeControl fake;
    fake.reply("GET /jobs/pipeline?summary=1", 200, R"({"jobs":[]})");
    const QString dir_a = (root / "out-a").string().c_str();
    const QString dir_b = (root / "out-b").string().c_str();
    const QByteArray key_a = "GET /extract/outputs?dir=" + QUrl::toPercentEncoding(dir_a);
    const QByteArray key_b = "GET /extract/outputs?dir=" + QUrl::toPercentEncoding(dir_b);
    fake.reply(key_a, 200,
               R"({"items":[{"path":"/tmp/out-a/old.png","name":"old.png","kind":"image"}]})");
    fake.reply(key_b, 200,
               R"({"items":[{"path":"/tmp/out-b/new.png","name":"new.png","kind":"image"}]})");
    fake.delay(key_a, 250);
    ExtractScreenWidget gallery;
    gallery.set_data_root((root / "missing-extract").string());
    gallery.set_api_client(fake.make_client(&gallery));
    gallery.load_output_folder_gallery(dir_a);
    gallery.load_output_folder_gallery(dir_b);
    QElapsedTimer clock;
    clock.start();
    while (gallery.gallery_panel()->visible_items().empty() && clock.elapsed() < 2000)
      app.processEvents(QEventLoop::AllEvents, 20);
    clock.restart();
    while (clock.elapsed() < 400) app.processEvents(QEventLoop::AllEvents, 20);
    const auto items = gallery.gallery_panel()->visible_items();
    expect(items.size() == 1 && items.front().name == "new.png",
           "late output-folder reply must not replace the newer folder");
  }

  // A late /extract/still whose t_ms is not the current hover time must not paint.
  {
    const QString still_old = QString::fromStdString((root / "still-old.png").string());
    const QString still_new = QString::fromStdString((root / "still-new.png").string());
    QImage old_img(32, 18, QImage::Format_RGB32);
    old_img.fill(qRgb(220, 20, 20));
    QImage new_img(32, 18, QImage::Format_RGB32);
    new_img.fill(qRgb(20, 180, 20));
    expect(old_img.save(still_old) && new_img.save(still_new), "hover still fixtures written");

    rp::dashboard::test::FakeControl fake;
    fake.reply("GET /jobs/pipeline?summary=1", 200, R"({"jobs":[]})");
    fake.reply("POST /extract/still", 200,
               QByteArray("{\"path\":\"") + still_old.toUtf8() + "\"}");
    fake.delay("POST /extract/still", 250);

    ExtractScreenWidget hover;
    hover.set_data_root((root / "data").string());
    hover.resize(1600, 1000);
    hover.show();
    hover.open_video_file(vid_a, true);
    hover.set_api_client(fake.make_client(&hover));
    auto* scrub = hover.player()->scrub_bar();
    expect(scrub != nullptr, "extract player has a scrub bar");
    app.processEvents();
    const int scrub_w = std::max(scrub->width(), 120);

    auto hover_at = [&](double frac) {
      scrub->set_duration_ms(10000);
      const QPointF pos(10.0 + frac * std::max(1, scrub_w - 20), 16);
      QMouseEvent move(QEvent::MouseMove, pos, scrub->mapToGlobal(pos.toPoint()), Qt::NoButton,
                       Qt::NoButton, Qt::NoModifier);
      QApplication::sendEvent(scrub, &move);
    };
    hover_at(0.20);
    QElapsedTimer clock;
    clock.start();
    while (fake.count("POST", "/extract/still") < 1 && clock.elapsed() < 2000) {
      scrub->set_duration_ms(10000);
      app.processEvents(QEventLoop::AllEvents, 20);
    }
    expect(fake.count("POST", "/extract/still") >= 1, "first hover requests /extract/still");
    const qint64 first_hover = static_cast<qint64>(scrub->hover_ms());

    hover_at(0.24);
    fake.reply("POST /extract/still", 200,
               QByteArray("{\"path\":\"") + still_new.toUtf8() + "\"}");
    fake.delay("POST /extract/still", 0);
    clock.restart();
    while (fake.count("POST", "/extract/still") < 2 && clock.elapsed() < 2000) {
      scrub->set_duration_ms(10000);
      app.processEvents(QEventLoop::AllEvents, 20);
    }
    expect(fake.count("POST", "/extract/still") >= 2, "moved hover requests a newer still");
    expect(static_cast<qint64>(scrub->hover_ms()) != first_hover, "hover time moved before the late still");

    clock.restart();
    while (!scrub->hover_thumbnail_shown() && clock.elapsed() < 2000) {
      scrub->set_duration_ms(10000);
      app.processEvents(QEventLoop::AllEvents, 20);
    }
    const QImage painted_new = scrub->hover_thumbnail_image();
    const QRgb new_px = painted_new.isNull()
                            ? 0
                            : painted_new.pixel(painted_new.width() / 2, painted_new.height() / 2);
    expect(!painted_new.isNull() && qGreen(new_px) > 140 && qRed(new_px) < 80,
           "newer hover still paints");

    clock.restart();
    while (clock.elapsed() < 400) app.processEvents(QEventLoop::AllEvents, 20);
    const QImage after_late = scrub->hover_thumbnail_image();
    const QRgb late_px = after_late.isNull()
                             ? 0
                             : after_late.pixel(after_late.width() / 2, after_late.height() / 2);
    expect(!after_late.isNull() && qGreen(late_px) > 140 && qRed(late_px) < 80,
           "late hover still whose t_ms is not the current hover time must not paint");
  }

  if (failures == 0) std::cout << "extract_screen_gui_test: ALL PASS\n";
  return failures == 0 ? 0 : 1;
}
