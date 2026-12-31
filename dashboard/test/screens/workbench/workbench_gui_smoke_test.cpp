#include <QApplication>
#include <QComboBox>
#include <QCompleter>
#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QHostAddress>
#include <QImage>
#include <QLineEdit>
#include <QPlainTextEdit>
#include <QPointer>
#include <QPushButton>
#include <QStringList>
#include <QTcpServer>
#include <QTcpSocket>
#include <QTemporaryDir>

#include <clocale>
#include <cstdlib>
#include <iostream>
#include <string>

#include "core/theme.hpp"
#include "core/url_policy.hpp"
#include "net/api_client.hpp"
#include "screens/workbench/register.hpp"
#include "screens/workbench/workbench_widget.hpp"
#include "support/isolated_settings.hpp"

using namespace rp::dashboard::workbench;

namespace {

int g_checks = 0;
int g_form_takeat_warnings = 0;

void check(bool cond, const char* msg) {
  ++g_checks;
  if (!cond) {
    std::cerr << "FAIL: " << msg << "\n";
    std::exit(1);
  }
}

void capture_qt_message(QtMsgType type, const QMessageLogContext& ctx, const QString& msg) {
  (void)type;
  (void)ctx;
  if (msg.contains(QLatin1String("QFormLayout::takeAt"))) ++g_form_takeat_warnings;
  std::cerr << msg.toStdString() << "\n";
}

}  // namespace

int main(int argc, char* argv[]) {
  rp::dashboard::test::IsolatedSettings isolated_settings;
  qInstallMessageHandler(capture_qt_message);
  QApplication app(argc, argv);
  std::setlocale(LC_NUMERIC, "C");

  auto screen = create_workbench_screen(nullptr);
  check(screen != nullptr, "create_workbench_screen returns screen");
  check(screen->descriptor().id == "workbench", "screen id is workbench");
  check(!screen->commands().empty(), "Ctrl+K commands registered");

  auto* w = dynamic_cast<WorkbenchWidget*>(screen->widget());
  check(w != nullptr, "screen widget is WorkbenchWidget");
  w->resize(1200, 760);
  w->show();
  QApplication::processEvents();

  // 1. Default ML-Model starter graph is valid and exports L2 config.
  check(w->mode() == WorkbenchMode::MlModel, "starts in ML-Model mode");
  check(!w->has_validation_errors(), "ML starter graph has zero errors");
  check(w->export_preview_text().contains(QStringLiteral("rp-workbench-run@1")),
        "ML L2 export preview rendered");

  QTemporaryDir tmp;
  check(tmp.isValid(), "temp dir created");

  QString err;
  const QString ml_graph_path = tmp.filePath(QStringLiteral("ml_graph.json"));
  const QString ml_export_path = tmp.filePath(QStringLiteral("ml_run.json"));
  check(w->save_graph_file(ml_graph_path, &err), "save ML graph JSON");
  check(w->export_l2_file(ml_export_path, &err), "export ML L2 config JSON");

  // 2. Add a 4D Conv2D node and verify connecting 2D output -> 4D input is rejected.
  const std::string conv_id = w->add_component_node("conv2d");
  check(!conv_id.empty(), "added conv2d node");
  QString conn_err;
  check(!w->connect_nodes("n3", "y", conv_id, "image", &conn_err),
        "2D -> 4D incompatible port connection rejected");
  check(!conn_err.isEmpty(), "rejection reason populated");

  // 3. Switch to Solver mode, add a cut, wire it, and export Solver L2 config.
  w->set_mode(WorkbenchMode::Solver, true);
  QApplication::processEvents();
  check(w->mode() == WorkbenchMode::Solver, "switched to Solver mode");
  check(!w->has_validation_errors(), "Solver starter graph has zero errors");

  const std::string cut_id = w->add_component_node("capacity_cut");
  check(!cut_id.empty(), "added capacity_cut node");
  check(w->connect_nodes("n1", "", cut_id, "", &conn_err), "linked capacity_cut to alns_solver");
  check(!w->has_validation_errors(), "Solver graph valid after linking cut");

  const QString solver_export_path = tmp.filePath(QStringLiteral("solver_run.json"));
  check(w->export_l2_file(solver_export_path, &err), "export Solver L2 config JSON");
  QFile sf(solver_export_path);
  check(sf.open(QIODevice::ReadOnly), "open exported Solver L2 config");
  const QByteArray bytes = sf.readAll();
  check(bytes.contains("\"mode\": \"solver\""), "exported Solver config has mode=solver");
  check(bytes.contains("\"capacity_cut\""), "exported Solver config includes capacity_cut");

  // 4. Reload saved ML graph and verify mode restores cleanly.
  check(w->open_graph_file(ml_graph_path, &err), "re-open saved ML graph");
  check(w->mode() == WorkbenchMode::MlModel, "mode restored to MlModel on open");

  // 5. Load a custom L0 catalog file from disk.
  const QString cat_path = tmp.filePath(QStringLiteral("catalog.json"));
  {
    QFile cf(cat_path);
    check(cf.open(QIODevice::WriteOnly), "write temp L0 catalog");
    cf.write(QByteArray::fromStdString(dump_json(catalog_to_json(make_starter_catalog()), 2)));
  }
  check(w->load_catalog_file(cat_path, &err), "load L0 catalog JSON from disk");

  // 6. Lane 22: Run straight from canvas (dry-run by default) updates per-node status & log.
  check(w->is_dry_run_default(), "dry-run checkbox is enabled by default");
  QString run_err;
  check(w->run_graph(&run_err), "offline dry-run from canvas succeeds");
  QApplication::processEvents();
  check(w->node_run_state("n1") == NodeRunState::Done, "n1 marked Done after dry-run");
  check(w->node_run_state("n4") == NodeRunState::Done, "n4 marked Done after dry-run");
  check(w->run_log_text().contains(QStringLiteral("offline dry-run")),
        "run log records offline dry-run trace");
  check(w->run_log_text().contains(QStringLiteral("[node:n1] done")),
        "run log records per-node completion");

  // 6b. Live run logs come from GET /workbench/runs/{id}/logs as {id, lines, next_seq}.
  {
    QTcpServer server;
    check(server.listen(QHostAddress::LocalHost, 0), "workbench fake control binds a spare port");
    QObject::connect(&server, &QTcpServer::newConnection, &server, [&server] {
      while (QTcpSocket* socket = server.nextPendingConnection()) {
        QObject::connect(socket, &QTcpSocket::readyRead, socket, [socket] {
          const QByteArray req = socket->readAll();
          const QByteArray path = req.split(' ').value(1);
          QByteArray body = R"({"ok":true})";
          if (req.startsWith("POST") && path == "/workbench/runs") {
            body = R"({"id":"runlive01","status":"running"})";
          } else if (path.startsWith("/workbench/runs/runlive01/logs")) {
            body = R"({"id":"runlive01","lines":[{"seq":1,"line":"[workbench] live line from lines"}],"next_seq":1})";
          } else if (path.startsWith("/workbench/runs/runlive01")) {
            body = R"({"id":"runlive01","status":"running"})";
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
    w->set_api_client(&api);
    QString live_err;
    check(w->run_graph(&live_err), "live run submits to the fake control server");
    QElapsedTimer wait;
    wait.start();
    while (wait.elapsed() < 3000 &&
           !w->run_log_text().contains(QStringLiteral("live line from lines"))) {
      QApplication::processEvents();
    }
    check(w->run_log_text().contains(QStringLiteral("live line from lines")),
          "Graph Builder live logs read the lines array");
    w->set_api_client(nullptr);
    w->stop_run();
  }

  // 6c. Stop stays off until POST /workbench/runs returns a new id, and a Stop
  //     during submit must not target the previous run.
  {
    QTcpServer server;
    check(server.listen(QHostAddress::LocalHost, 0), "workbench submit fake binds a spare port");
    bool hold_launch = false;
    QTcpSocket* held_launch = nullptr;
    QStringList stop_targets;
    int launch_count = 0;
    QObject::connect(&server, &QTcpServer::newConnection, &server, [&] {
      while (QTcpSocket* socket = server.nextPendingConnection()) {
        QObject::connect(socket, &QTcpSocket::readyRead, socket, [&, socket] {
          const QByteArray req = socket->readAll();
          const QByteArray path = req.split(' ').value(1);
          if (req.startsWith("POST") && path.endsWith("/stop")) {
            stop_targets << QString::fromUtf8(path);
          }
          if (req.startsWith("POST") && path == "/workbench/runs") {
            ++launch_count;
            if (hold_launch) {
              held_launch = socket;
              return;
            }
          }
          QByteArray body = R"({"ok":true})";
          if (req.startsWith("POST") && path == "/workbench/runs") {
            body = launch_count == 1 ? QByteArray(R"({"id":"runhold01","status":"running"})")
                                     : QByteArray(R"({"id":"runhold02","status":"running"})");
          } else if (path.contains("/logs")) {
            body = R"({"id":"runhold","lines":[],"next_seq":0})";
          } else if (path.startsWith("/workbench/runs/")) {
            body = R"({"id":"runhold","status":"running"})";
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
    w->set_api_client(&api);
    QPushButton* stop_btn = nullptr;
    for (auto* btn : w->findChildren<QPushButton*>()) {
      if (btn->text() == QLatin1String("Stop")) {
        stop_btn = btn;
        break;
      }
    }
    check(stop_btn != nullptr, "Graph Builder exposes a Stop button");

    QString first_err;
    check(w->run_graph(&first_err), "first live run submits");
    QElapsedTimer wait;
    wait.start();
    while (wait.elapsed() < 3000 && !w->run_log_text().contains(QStringLiteral("Started run runhold01"))) {
      QApplication::processEvents();
    }
    check(w->run_log_text().contains(QStringLiteral("Started run runhold01")),
          "first live run records its id");
    check(stop_btn->isEnabled(), "Stop enables once the first run id is known");

    hold_launch = true;
    held_launch = nullptr;
    QString second_err;
    check(w->run_graph(&second_err), "second live run submits");
    wait.restart();
    while (wait.elapsed() < 3000 && held_launch == nullptr) {
      QApplication::processEvents();
    }
    check(held_launch != nullptr, "second launch is held before the reply");
    check(!stop_btn->isEnabled(), "Stop stays off until the new run id is known");
    w->stop_run();
    QApplication::processEvents();
    check(stop_targets.isEmpty(), "Stop during submit does not target the previous run");

    hold_launch = false;
    const QByteArray body = R"({"id":"runhold02","status":"running"})";
    held_launch->write("HTTP/1.1 200 OK\r\nContent-Type: application/json\r\nContent-Length: " +
                       QByteArray::number(body.size()) + "\r\nConnection: close\r\n\r\n" + body);
    held_launch->disconnectFromHost();
    wait.restart();
    while (wait.elapsed() < 3000 &&
           !stop_targets.contains(QStringLiteral("/workbench/runs/runhold02/stop"))) {
      QApplication::processEvents();
    }
    check(w->run_log_text().contains(QStringLiteral("Started run runhold02")),
          "second live run records its new id");
    check(stop_targets.contains(QStringLiteral("/workbench/runs/runhold02/stop")),
          "queued Stop after submit targets the new run");
    check(!stop_targets.contains(QStringLiteral("/workbench/runs/runhold01/stop")),
          "queued Stop does not target the previous run");
    w->set_api_client(nullptr);
    w->stop_run();
  }

  // 6d. Stop during a pending POST /workbench/runs must still reach the stop route.
  {
    QTcpServer server;
    check(server.listen(QHostAddress::LocalHost, 0), "workbench stop fake control binds a spare port");
    QPointer<QTcpSocket> held_launch;
    bool saw_stop = false;
    QObject::connect(&server, &QTcpServer::newConnection, &server, [&] {
      while (QTcpSocket* socket = server.nextPendingConnection()) {
        QObject::connect(socket, &QTcpSocket::readyRead, socket, [&, socket] {
          const QByteArray req = socket->readAll();
          const QByteArray path = req.split(' ').value(1);
          if (req.startsWith("POST") && path == "/workbench/runs") {
            held_launch = socket;
            return;
          }
          QByteArray body = R"({"ok":true})";
          if (path.contains("/stop")) {
            saw_stop = path.startsWith("/workbench/runs/runstop01/stop");
            body = R"({"id":"runstop01","status":"cancelled"})";
          } else if (path.startsWith("/workbench/runs/runstop01/logs")) {
            body = R"({"id":"runstop01","lines":[],"next_seq":0})";
          } else if (path.startsWith("/workbench/runs/runstop01")) {
            body = R"({"id":"runstop01","status":"cancelled"})";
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
    w->set_api_client(&api);
    QString stop_err;
    check(w->run_graph(&stop_err), "pending-stop run submits to the fake control server");
    QElapsedTimer wait_launch;
    wait_launch.start();
    while (wait_launch.elapsed() < 3000 && held_launch.isNull()) {
      QApplication::processEvents();
    }
    check(!held_launch.isNull(), "launch POST is held until Stop is requested");
    w->stop_run();
    const QByteArray launch_body = R"({"id":"runstop01","status":"running"})";
    held_launch->write("HTTP/1.1 200 OK\r\nContent-Type: application/json\r\nContent-Length: " +
                       QByteArray::number(launch_body.size()) + "\r\nConnection: close\r\n\r\n" +
                       launch_body);
    held_launch->disconnectFromHost();
    QElapsedTimer wait_stop;
    wait_stop.start();
    while (wait_stop.elapsed() < 3000 && !saw_stop) {
      QApplication::processEvents();
    }
    check(saw_stop, "Stop during a pending launch still posts /workbench/runs/{id}/stop");
    w->set_api_client(nullptr);
  }

  // 7. Lane 22: Multi-select, copy/paste, undo, redo.
  const std::size_t base_nodes = w->graph().nodes.size();
  const std::size_t base_edges = w->graph().edges.size();
  w->select_nodes({"n1", "n2"});
  check(w->copy_selected(), "copy_selected succeeds for 2 nodes");
  const auto pasted = w->paste_from_clipboard();
  check(pasted.size() == 2, "paste_from_clipboard created 2 nodes");
  check(w->graph().nodes.size() == base_nodes + 2, "node count increased by 2 after paste");
  check(w->graph().edges.size() == base_edges + 1, "internal edge copied on paste");
  check(w->can_undo(), "can_undo true after paste");
  check(w->undo(), "undo reverts paste");
  check(w->graph().nodes.size() == base_nodes, "undo restored node count");
  check(w->can_redo(), "can_redo true after undo");
  check(w->redo(), "redo re-applies paste");
  check(w->graph().nodes.size() == base_nodes + 2, "redo restored pasted nodes");

  // 8. Lane 22: Sub-graph grouping, save/load preservation, and ungroup.
  w->select_nodes({"n1", "n2"});
  const std::string gid = w->group_selected("Encoder Block");
  check(!gid.empty(), "group_selected created sub-graph group");
  check(w->graph().groups.size() == 1, "graph holds 1 group");

  const QString grouped_path = tmp.filePath(QStringLiteral("grouped_ml.json"));
  check(w->save_graph_file(grouped_path, &err), "save grouped graph");
  check(w->open_graph_file(grouped_path, &err), "re-open grouped graph");
  check(w->graph().groups.size() == 1, "re-opened graph preserves group");
  check(w->graph().groups[0].label == "Encoder Block", "re-opened group label preserved");

  w->select_nodes({"n1"});
  check(w->ungroup_selected(), "ungroup_selected removes group");
  check(w->graph().groups.empty(), "groups empty after ungroup");

  // 9. HITL-DASH Prompt Workbench: autocomplete explicitly OFF, live counts, past-run comparison.
  w->show_prompt_workbench();
  QApplication::processEvents();
  check(w->is_prompt_workbench_active(), "switched to Prompt Workbench tab");
  check(!w->prompt_compare_model().autocomplete_enabled(),
        "Prompt Workbench model keeps autocomplete disabled");
  check(w->findChildren<QCompleter*>().isEmpty(),
        "no QCompleter exists anywhere in WorkbenchWidget");
  for (auto* le : w->findChildren<QLineEdit*>()) {
    check(le->completer() == nullptr, "every QLineEdit has nullptr completer");
  }
  for (auto* cb : w->findChildren<QComboBox*>()) {
    check(cb->completer() == nullptr, "every QComboBox has nullptr completer");
  }
  for (auto* pe : w->findChildren<QPlainTextEdit*>()) {
    if (!pe->isReadOnly()) {
      check((pe->inputMethodHints() & Qt::ImhNoPredictiveText) != 0,
            "editable prompt editors disable predictive text input");
    }
  }

  // Write a temp experiments/log.jsonl + workflow + thumbnail PNG and load into Prompt Workbench.
  QDir tmp_dir(tmp.path());
  check(tmp_dir.mkpath(QStringLiteral("exp/anima_snapref")), "create temp exp subdir");
  {
    QImage thumb_img(160, 224, QImage::Format_RGB32);
    thumb_img.fill(QColor("#2c253d"));
    for (int y = 24; y < 200; ++y) {
      for (int x = 32; x < 128; ++x) {
        thumb_img.setPixelColor(x, y, (x + y) % 16 < 8 ? QColor("#8f7cf7") : QColor("#e5b4d6"));
      }
    }
    check(thumb_img.save(tmp.filePath(QStringLiteral("exp/anima_snapref/thalassa_v4_s101.png"))),
          "save synthetic preview PNG");

    QFile wf(tmp.filePath(QStringLiteral("exp/anima_snapref/thalassa_ref.v4.api.json")));
    check(wf.open(QIODevice::WriteOnly), "write temp workflow JSON");
    wf.write(R"({
      "4": {"class_type": "CLIPTextEncode", "inputs": {"text": "masterpiece, best quality, anime coloring, 1girl, solo, pale skin, purple hair, jacket"}},
      "5": {"class_type": "CLIPTextEncode", "inputs": {"text": "3d, photorealistic, blurry, bad hands, extra fingers"}},
      "11": {"class_type": "AnimaRefPPM", "inputs": {"positive": ["4", 0], "negative": ["5", 0]}},
      "12": {"class_type": "KSampler", "inputs": {
        "positive": ["11", 1], "negative": ["11", 2],
        "sampler_name": "er_sde", "steps": 30, "cfg": 3.0, "scheduler": "simple", "seed": 101
      }}
    })");

    QFile logf(tmp.filePath(QStringLiteral("exp/log.jsonl")));
    check(logf.open(QIODevice::WriteOnly), "write temp log.jsonl");
    logf.write(
        "{\"timestamp\":\"2026-12-26T16:18:00Z\",\"workflow_path\":\"anima_snapref/thalassa_ref.v4.api.json\","
        "\"backbone\":\"Anima-Gem-2.9B-v2 + snapref\",\"changes\":\"Base cel pass\","
        "\"seeds\":[101,303],\"outputs\":[\"thalassa_v4_s101.png\"],"
        "\"verdict\":\"breakthrough_rendering_ceiling_broken\",\"runtime_s_warm\":27.9,\"peak_vram_mib\":11199}\n");
  }

  check(w->load_prompt_history_file(tmp.filePath(QStringLiteral("exp/log.jsonl")), &err),
        "Prompt Workbench loads log.jsonl");
  check(w->past_run_count() == 1, "Prompt Workbench shows 1 past run");
  w->set_manual_prompts(
      QStringLiteral("masterpiece, best quality, anime coloring, 1girl, solo, dark skin, emerald eyes, olive jacket"),
      QStringLiteral("3d, photorealistic, blurry, bad hands, complex background"));
  QApplication::processEvents();
  check(w->positive_stats_text().contains(QStringLiteral("Commas: 7")),
        "live comma count updates for manual positive prompt");
  check(w->negative_stats_text().contains(QStringLiteral("Commas: 4")),
        "live comma count updates for manual negative prompt");
  check(w->prompt_diff_summary_text().contains(QStringLiteral("+3 added / -3 removed")),
        "live token diff computes +3 added / -3 removed vs past run");

  if (const char* shot_path = std::getenv("RP_WORKBENCH_SCREENSHOT_PATH");
      shot_path != nullptr && shot_path[0] != '\0') {
    app.setStyleSheet(QString::fromStdString(rp::dashboard::stylesheet_for_theme("velvet")));
    w->setProperty("theme_id", QStringLiteral("velvet"));
    w->resize(1280, 800);
    QApplication::processEvents();
    check(w->grab().save(QString::fromUtf8(shot_path)), "save 1280x800 Prompt Workbench screenshot");
  }

  check(g_form_takeat_warnings == 0, "inspector rebuild does not warn QFormLayout::takeAt");

  // Parentless widget: destroy it while QApplication is still alive so a
  // QGraphicsScene::selectionChanged-after-~WorkbenchCanvas abort is caught here.
  delete w;
  screen.reset();
  QApplication::processEvents();

  std::cout << "workbench_gui_smoke_test: " << g_checks << " checks passed\n";
  return 0;
}
