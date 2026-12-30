#include <QAbstractItemView>
#include <QApplication>
#include <QEventLoop>
#include <QFrame>
#include <QHostAddress>
#include <QKeyEvent>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QPushButton>
#include <QTableWidget>
#include <QTcpServer>
#include <QTcpSocket>
#include <QTest>
#include <QTimer>

#include <cstdlib>
#include <iostream>
#include <string>
#include "support/isolated_settings.hpp"

#include "core/url_policy.hpp"
#include "net/api_client.hpp"
#include "screens/jobs/jobs_screen.hpp"
#include "screens/jobs/register.hpp"

using namespace rp::dashboard::jobs;

namespace {

void expect(bool cond, const char* msg) {
  if (!cond) {
    std::cerr << "FAIL: " << msg << "\n";
    std::exit(1);
  }
}

QFrame* status_strip(QWidget* widget) {
  for (auto* frame : widget->findChildren<QFrame*>()) {
    if (frame->objectName() == QLatin1String("screen_status_strip")) return frame;
  }
  return nullptr;
}

QString strip_text(QFrame* strip) {
  QString all;
  if (!strip) return all;
  for (auto* label : strip->findChildren<QLabel*>()) {
    all += label->text();
    all += QLatin1Char('\n');
  }
  return all;
}

QLineEdit* filter_edit(QWidget* widget) {
  for (auto* edit : widget->findChildren<QLineEdit*>()) {
    if (edit->placeholderText().contains(QStringLiteral("Filter jobs"), Qt::CaseInsensitive)) {
      return edit;
    }
  }
  return nullptr;
}

QLabel* showing_label(QWidget* widget) {
  for (auto* label : widget->findChildren<QLabel*>()) {
    if (label->text().startsWith(QStringLiteral("Showing "))) return label;
  }
  return nullptr;
}

QListWidget* job_list_with_id(QWidget* widget, const std::string& job_id) {
  const QString id = QString::fromStdString(job_id);
  for (auto* list : widget->findChildren<QListWidget*>()) {
    for (int row = 0; row < list->count(); ++row) {
      QListWidgetItem* item = list->item(row);
      if (item && item->data(Qt::UserRole).toString() == id) return list;
    }
  }
  return nullptr;
}

}  // namespace

int main(int argc, char** argv) {
  rp::dashboard::test::IsolatedSettings isolated_settings;
  QApplication app(argc, argv);

  // The strip cannot know why a request failed, so it must not say the server is unreachable.
  rp::dashboard::common::ScreenStatusStrip failed;
  failed.set_error(QStringLiteral("HTTP 500: the handler raised"));
  expect(failed.accessibleDescription().startsWith(QStringLiteral("HTTP 500: the handler raised")),
         "error strip shows the caller's message");
  expect(!failed.accessibleDescription().contains(QStringLiteral("is unreachable")),
         "an HTTP 500 is not reported as an unreachable server");
  expect(failed.accessibleDescription().contains(QStringLiteral("just app control")),
         "error strip still says how to start the server");

  auto screen = create_jobs_screen();
  expect(screen != nullptr && screen->descriptor().id == "jobs", "JobQueueScreen registered");

  auto* widget = dynamic_cast<JobQueueWidget*>(screen->widget());
  expect(widget != nullptr, "JobQueueWidget cast");
  widget->resize(1024, 680);
  widget->show();
  app.processEvents();

  QFrame* strip = status_strip(widget);
  expect(strip != nullptr, "Job Queue uses ScreenStatusStrip");
  expect(strip->property("statusState").toString() == QLatin1String("empty"),
         "empty queue uses the status strip");
  const QString empty_copy = strip_text(strip);
  expect(empty_copy.contains(QStringLiteral("Queue a job on the left")),
         "empty state says to queue a job");
  expect(empty_copy.contains(QStringLiteral("press F5")),
         "empty state says to press F5");

  const int hint_w = widget->minimumSizeHint().width();
  if (hint_w >= 1100) {
    std::cerr << "FAIL: minimumSizeHint width " << hint_w << " px is not under 1100\n";
    return 1;
  }

  bool found_muted_label = false;
  for (auto* child : widget->findChildren<QWidget*>()) {
    const QString ss = child->styleSheet();
    expect(!ss.contains(QStringLiteral("#8f9bb3"), Qt::CaseInsensitive), "no hardcoded #8f9bb3");
    expect(!ss.contains(QStringLiteral("#9aa7bd"), Qt::CaseInsensitive), "no hardcoded #9aa7bd");
    expect(!ss.contains(QStringLiteral("#7d8aa3"), Qt::CaseInsensitive), "no hardcoded #7d8aa3");
    if (auto* label = qobject_cast<QLabel*>(child); label && label->objectName() == QLatin1String("mutedLabel")) {
      found_muted_label = true;
    }
  }
  expect(found_muted_label, "Job Queue uses theme-aware mutedLabel");

  QLineEdit* search = filter_edit(widget);
  expect(search != nullptr && search->isClearButtonEnabled(),
         "job filter field has its clear button on");

  widget->set_workflows({"character_lock.v1"});
  JobRecord j;
  j.id = "aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa";
  j.workflow = "character_lock.v1";
  j.asset_id = "smoke.asset";
  j.seed = 42;
  j.status = "pending";
  widget->set_jobs({j});
  widget->select_job(j.id);
  expect(widget->selected_job_id() == j.id, "job selected");
  expect(strip->property("statusState").toString() == QLatin1String("hidden"),
         "a loaded job clears the empty state");
  const int populated_w = widget->minimumSizeHint().width();
  if (populated_w >= 1100) {
    std::cerr << "FAIL: populated minimumSizeHint width " << populated_w
              << " px is not under 1100\n";
    return 1;
  }

  QLabel* count = showing_label(widget);
  expect(count != nullptr && count->objectName() == QLatin1String("mutedLabel"),
         "Showing count uses mutedLabel");
  expect(count->text() == QString::fromStdString(format_showing_count(1, 1)),
         "count reads Showing 1 of 1");

  QListWidget* jobs_list = job_list_with_id(widget, j.id);
  expect(jobs_list != nullptr && jobs_list->count() == 1, "job list has the queued job");
  QListWidgetItem* only = jobs_list->item(0);
  expect(only->data(Qt::UserRole).toString().toStdString() == j.id,
         "row stores the job id in UserRole");
  expect(only->text() != only->data(Qt::UserRole).toString(),
         "visible label is not the raw job id");
  expect(only->text().contains(QStringLiteral("smoke.asset")), "visible label shows the asset id");

  JobRecord second;
  second.id = "bbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbb";
  second.workflow = "portrait.v1";
  second.asset_id = "zeta.asset";
  second.status = "kept";
  second.image_sha256 = "0123456789abcdef0123456789abcdef";
  widget->set_jobs({j, second});
  widget->select_job(j.id);
  expect(widget->selected_job_id() == j.id, "selection stays on the first job");
  expect(showing_label(widget)->text() == QString::fromStdString(format_showing_count(2, 2)),
         "count reads Showing 2 of 2");

  widget->set_filters_and_sort(JobFilter::All, QString(), QStringLiteral("title_asc"));
  jobs_list = job_list_with_id(widget, j.id);
  expect(jobs_list != nullptr, "list still carries the selected job id after sort");
  bool saw_zeta_role = false;
  for (int row = 0; row < jobs_list->count(); ++row) {
    QListWidgetItem* item = jobs_list->item(row);
    if (item->text().contains(QStringLiteral("zeta.asset"))) {
      expect(item->data(Qt::UserRole).toString().toStdString() == second.id,
             "sorted label keeps the job id in UserRole");
      saw_zeta_role = true;
    }
  }
  expect(saw_zeta_role, "title sort still shows zeta.asset");

  search->setText(QStringLiteral("zeta"));
  app.processEvents();
  expect(widget->selected_job_id() == j.id, "filtering does not drop the selected job id");
  expect(showing_label(widget)->text() == QString::fromStdString(format_showing_count(1, 2)),
         "count reads Showing 1 of 2");
  expect(jobs_list->count() == 1, "filter leaves one visible job");
  expect(jobs_list->item(0)->data(Qt::UserRole).toString().toStdString() == second.id,
         "filtered row stores the visible job id");
  expect(!jobs_list->item(0)->text().contains(QString::fromStdString(second.id)),
         "filtered label does not replace the id with the full id string");

  search->setText(QStringLiteral("no-such-job"));
  app.processEvents();
  expect(widget->selected_job_id() == j.id, "a miss still keeps the selected job id");
  expect(strip->property("statusState").toString() == QLatin1String("empty"),
         "a filter miss uses the empty status strip");
  expect(strip_text(strip).contains(QStringLiteral("Clear the filter")),
         "filter miss says to clear the filter");

  search->clear();
  app.processEvents();
  expect(widget->selected_job_id() == j.id, "clearing the filter keeps the selected job id");
  expect(strip->property("statusState").toString() == QLatin1String("hidden"),
         "clearing the filter hides the empty state");
  expect(jobs_list->count() == 2, "clearing the filter restores both jobs");

  widget->select_job(j.id);
  jobs_list->setFocus();
  app.processEvents();
  const std::string before_outside = widget->selected_job_id();
  QKeyEvent outside_j(QEvent::KeyPress, Qt::Key_J, Qt::NoModifier);
  QApplication::sendEvent(widget, &outside_j);
  expect(widget->selected_job_id() == before_outside, "j outside the list does not move selection");

  QTest::keyClick(jobs_list, Qt::Key_J);
  expect(widget->selected_job_id() == second.id, "j moves the selection down");
  QTest::keyClick(jobs_list, Qt::Key_K);
  expect(widget->selected_job_id() == j.id, "k moves the selection up");
  QTest::keyClick(jobs_list, Qt::Key_Down);
  expect(widget->selected_job_id() == second.id, "Down moves the selection down");
  QTest::keyClick(jobs_list, Qt::Key_Up);
  expect(widget->selected_job_id() == j.id, "Up moves the selection up");

  bool saw_reload_cmd = false;
  for (const auto& cmd : screen->commands()) {
    if (cmd.id == "jobs.reload" && cmd.shortcut == "F5") saw_reload_cmd = true;
  }
  expect(saw_reload_cmd, "palette command jobs.reload is F5");

  // A 200 whose body fails parse_jobs_list_json must finish the fetch, keep
  // the previous jobs, and show the parse error instead of staying Loading.
  {
    QTcpServer server;
    expect(server.listen(QHostAddress::LocalHost, 0), "jobs fake control binds a spare port");
    QObject::connect(&server, &QTcpServer::newConnection, &server, [&server] {
      while (QTcpSocket* socket = server.nextPendingConnection()) {
        QObject::connect(socket, &QTcpSocket::readyRead, socket, [socket] {
          const QByteArray req = socket->readAll();
          const QByteArray path = req.split(' ').value(1);
          QByteArray body = R"({"ok":true})";
          if (path.startsWith("/workflows")) {
            body = R"({"workflows":["character_lock.v1"]})";
          } else if (path.startsWith("/jobs")) {
            body = "{not-json";
          } else if (path.startsWith("/workbench/runs")) {
            body = R"({"runs":[]})";
          }
          socket->write("HTTP/1.1 200 OK\r\nContent-Type: application/json\r\nContent-Length: " +
                        QByteArray::number(body.size()) + "\r\nConnection: close\r\n\r\n" + body);
          socket->disconnectFromHost();
        });
      }
    });
    rp::dashboard::ApiClient api(rp::dashboard::ApiTarget{
        rp::dashboard::validate_control_url("http://127.0.0.1:" + std::to_string(server.serverPort()))
            .url,
        {}});
    widget->set_api_client(&api);
    const std::string kept_id = widget->selected_job_id();
    const std::size_t kept_count = widget->jobs().size();
    expect(kept_count == 2, "parse-failure reload starts from the two seeded jobs");
    bool saw_parse_error = false;
    QObject::connect(widget, &JobQueueWidget::error_occurred, &app, [&](const QString& msg) {
      if (msg.contains(QStringLiteral("Invalid JSON"))) saw_parse_error = true;
    });
    widget->reload();
    for (int i = 0; i < 80 && strip->property("statusState").toString() == QLatin1String("loading");
         ++i) {
      QCoreApplication::processEvents(QEventLoop::AllEvents, 50);
      QTest::qWait(20);
    }
    expect(strip->property("statusState").toString() != QLatin1String("loading"),
           "a 200 with unreadable /jobs JSON does not leave the strip Loading");
    expect(saw_parse_error || strip_text(strip).contains(QStringLiteral("Invalid JSON")),
           "a 200 with unreadable /jobs JSON shows the parse error");
    expect(widget->jobs().size() == kept_count, "parse failure keeps the previous jobs");
    expect(widget->selected_job_id() == kept_id, "parse failure keeps the selected job");
    widget->set_api_client(nullptr);
  }

  rp::dashboard::ApiClient closed_port(rp::dashboard::ApiTarget{
      rp::dashboard::validate_control_url("http://127.0.0.1:1").url, {}});
  widget->set_api_client(&closed_port);
  bool saw_error = false;
  QObject::connect(widget, &JobQueueWidget::error_occurred, &app, [&](const QString&) {
    saw_error = true;
  });
  jobs_list->setFocus();
  QTest::keyClick(jobs_list, Qt::Key_F5);
  for (int i = 0; i < 50 && !saw_error; ++i) {
    QCoreApplication::processEvents(QEventLoop::AllEvents, 50);
    QTest::qWait(20);
  }
  if (!saw_error) {
    std::cerr << "FAIL: F5 did not reload; statusState="
              << strip->property("statusState").toString().toStdString() << "\n";
    return 1;
  }
  expect(strip->property("statusState").toString() == QLatin1String("error"),
         "a failed reload uses the error status strip");
  const QString error_copy = strip_text(strip);
  expect(error_copy.contains(QStringLiteral("just app control")),
         "error state says to start the control server");

  // A 200 whose JSON fails parse must complete the fetch leg and keep the previous jobs.
  {
    QTcpServer server;
    expect(server.listen(QHostAddress::LocalHost, 0), "jobs fake control binds a spare port");
    bool serve_invalid = false;
    QObject::connect(&server, &QTcpServer::newConnection, &server, [&server, &serve_invalid] {
      while (QTcpSocket* socket = server.nextPendingConnection()) {
        QObject::connect(socket, &QTcpSocket::readyRead, socket, [socket, &serve_invalid] {
          const QByteArray path = socket->readAll().split(' ').value(1);
          QByteArray body = R"({"ok":true})";
          if (path == "/workflows") {
            body = serve_invalid ? QByteArray("not-json")
                                 : QByteArray(R"({"workflows":["character_lock.v1"]})");
          } else if (path == "/jobs") {
            body = serve_invalid
                       ? QByteArray("not-json")
                       : QByteArray(
                             R"({"jobs":[{"id":"aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa","workflow":"character_lock.v1","prompt":"keep","seed":1,"asset_id":"smoke.asset","status":"pending","created":"2026-11-25T12:00:00Z","note":"","edits":[],"has_image":false}]})");
          } else if (path == "/workbench/runs") {
            body = R"({"runs":[]})";
          }
          socket->write("HTTP/1.1 200 OK\r\nContent-Type: application/json\r\nContent-Length: " +
                        QByteArray::number(body.size()) + "\r\nConnection: close\r\n\r\n" + body);
          socket->disconnectFromHost();
        });
      }
    });
    rp::dashboard::ApiClient local(rp::dashboard::ApiTarget{
        rp::dashboard::validate_control_url("http://127.0.0.1:" + std::to_string(server.serverPort()))
            .url,
        {}});
    widget->set_api_client(&local);
    widget->reload();
    for (int i = 0; i < 80 && widget->jobs().size() != 1; ++i) {
      QCoreApplication::processEvents(QEventLoop::AllEvents, 50);
      QTest::qWait(20);
    }
    expect(widget->jobs().size() == 1, "reload loads one job from the fake control server");
    expect(strip->property("statusState").toString() != QLatin1String("loading"),
           "a successful reload leaves the loading strip");

    serve_invalid = true;
    widget->reload();
    for (int i = 0; i < 80 && strip->property("statusState").toString() == QLatin1String("loading");
         ++i) {
      QCoreApplication::processEvents(QEventLoop::AllEvents, 50);
      QTest::qWait(20);
    }
    expect(strip->property("statusState").toString() != QLatin1String("loading"),
           "a 200 with unreadable JSON completes the fetch leg");
    expect(widget->jobs().size() == 1 &&
               widget->jobs()[0].id == "aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa",
           "a parse failure keeps the previous jobs");
  }

  if (const char* port_env = std::getenv("RP_JOBS_LIVE_PORT"); port_env && *port_env) {
    rp::dashboard::ApiClient live(rp::dashboard::ApiTarget{
        rp::dashboard::validate_control_url(std::string("http://127.0.0.1:") + port_env).url, {}});
    widget->set_api_client(&live);
    QEventLoop loop;
    bool wf_ok = false;
    bool jobs_ok = false;
    QObject::connect(widget, &JobQueueWidget::workflows_loaded, &loop, [&](int count) {
      wf_ok = (count >= 1);
      if (wf_ok && jobs_ok) loop.quit();
    });
    QObject::connect(widget, &JobQueueWidget::jobs_loaded, &loop, [&](int) {
      jobs_ok = true;
      if (wf_ok && jobs_ok) loop.quit();
    });
    QTimer::singleShot(3000, &loop, &QEventLoop::quit);
    widget->reload();
    loop.exec();
    expect(wf_ok && jobs_ok, "JobQueueWidget::reload() loaded live /workflows & /jobs");
  }

  // M-UX-27 (#557): Unified 4-source read-only table, capability-gated buttons,
  // waiting_for_history reconciliation, and 2x-validated pre-GPU estimate.
  {
    widget->set_api_client(nullptr);
    QTableWidget* table = widget->unified_table();
    expect(table != nullptr, "unified_table exists");
    expect(table->editTriggers() == QAbstractItemView::NoEditTriggers,
           "unified table is strictly read-only");

    UnifiedJobRecord u_art;
    u_art.provider = "artlab";
    u_art.native_id = "aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa";
    u_art.kind = "art";
    u_art.title = "char.aria";
    u_art.native_status = "pending";
    u_art.normalized_state = "queued";
    u_art.can_cancel = false;
    u_art.can_retry = false;

    UnifiedJobRecord u_pipe;
    u_pipe.provider = "pipeline";
    u_pipe.native_id = "bbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbb";
    u_pipe.kind = "extract";
    u_pipe.title = "Extract";
    u_pipe.native_status = "running";
    u_pipe.normalized_state = "running";
    u_pipe.can_cancel = true;
    u_pipe.cancel_endpoint = "/jobs/pipeline/bbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbb/cancel";

    UnifiedJobRecord u_wb_wait;
    u_wb_wait.provider = "workbench";
    u_wb_wait.native_id = "0123456789abcdef";
    u_wb_wait.kind = "train";
    u_wb_wait.title = "lora_pre_gpu";
    u_wb_wait.native_status = "waiting_gpu";
    u_wb_wait.normalized_state = "waiting_gpu";
    u_wb_wait.gpu = true;
    u_wb_wait.gpu_slot = 0;
    u_wb_wait.can_cancel = true;
    u_wb_wait.cancel_endpoint = "/workbench/runs/0123456789abcdef/stop";

    UnifiedJobRecord u_res_wait;
    u_res_wait.provider = "research";
    u_res_wait.native_id = "cccccccccccccccccccccccccccccccc";
    u_res_wait.kind = "style_lab";
    u_res_wait.title = "exp_hist";
    u_res_wait.native_status = "interrupted";
    u_res_wait.normalized_state = "waiting_for_history";
    u_res_wait.gpu = true;

    std::vector<PeakRunSample> good_peaks = {
        {"train", 8200.0, 0.0, 30.0},
        {"train", 8600.0, 0.0, 32.0},
        {"train", 9000.0, 0.0, 31.0},
        {"train", 9400.0, 0.0, 33.0},
        {"train", 9800.0, 0.0, 34.0},
    };
    widget->set_unified_sources({u_art}, {u_pipe}, {u_wb_wait}, {u_res_wait}, {}, good_peaks);
    app.processEvents();
    expect(table->rowCount() == 4, "unified table renders all 4 sources");
    expect(widget->unified_estimate_summary().contains(QStringLiteral("~9000 MiB")),
           "calibrated pre-GPU estimate shown when >=5 runs within 2x");

    auto row_actions = [&](const std::string& key) -> std::pair<bool, bool> {
      const QString qk = QString::fromStdString(key);
      for (int r = 0; r < table->rowCount(); ++r) {
        if (table->item(r, 0) && table->item(r, 0)->data(Qt::UserRole).toString() == qk) {
          QWidget* cell = table->cellWidget(r, 5);
          bool has_cancel = false;
          bool has_retry = false;
          if (cell) {
            for (auto* btn : cell->findChildren<QPushButton*>()) {
              if (btn->property("unifiedAction").toString() == QLatin1String("cancel")) has_cancel = true;
              if (btn->property("unifiedAction").toString() == QLatin1String("retry")) has_retry = true;
            }
          }
          return {has_cancel, has_retry};
        }
      }
      return {false, false};
    };

    expect(row_actions("artlab:aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa") == std::make_pair(false, false),
           "artlab row renders read-only without Cancel/Retry");
    expect(row_actions("pipeline:bbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbb") == std::make_pair(true, false),
           "pipeline active row renders Cancel only");
    expect(row_actions("research:cccccccccccccccccccccccccccccccc") == std::make_pair(false, false),
           "waiting_for_history row renders no Cancel or Retry");

    // Reconcile late success -> replaces waiting_for_history without adding a duplicate row.
    widget->reconcile_late_history({HistoryEntry{"research", "cccccccccccccccccccccccccccccccc", "done", ""}});
    app.processEvents();
    expect(table->rowCount() == 4, "late history keeps row count at 4 (no duplicate submission)");
    bool saw_reconciled_done = false;
    for (const auto& j : widget->unified_jobs()) {
      if (j.provider == "research" && j.native_id == "cccccccccccccccccccccccccccccccc" &&
          j.normalized_state == "done" && j.reconciled_from_history) {
        saw_reconciled_done = true;
      }
    }
    expect(saw_reconciled_done, "late success replaced waiting_for_history cleanly");

    // Set outside-2x peak samples -> estimate automatically removed/hidden.
    std::vector<PeakRunSample> bad_peaks = {
        {"train", 9000.0, 9000.0, 30.0},
        {"train", 9100.0, 9000.0, 30.0},
        {"train", 9200.0, 9000.0, 30.0},
        {"train", 9300.0, 9000.0, 30.0},
        {"train", 22000.0, 9000.0, 60.0},
    };
    widget->set_peak_samples(bad_peaks);
    app.processEvents();
    expect(!widget->unified_estimate_summary().contains(QStringLiteral("~")),
           "outside-2x estimate is automatically hidden from UI");
  }

  std::cout << "jobs_gui_smoke_test: ALL PASS\n";
  return 0;
}
