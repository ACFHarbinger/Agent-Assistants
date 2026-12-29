#include <QApplication>
#include <QElapsedTimer>
#include <QEventLoop>
#include <QListWidget>
#include <QTimer>

#include <cstdlib>
#include <iostream>
#include "support/isolated_settings.hpp"

#include "screens/ca_tasks/fake_control.hpp"
#include "screens/library/library_screen.hpp"
#include "screens/library/register.hpp"

using namespace rp::dashboard::library;

namespace {

void expect(bool cond, const char* msg) {
  if (!cond) {
    std::cerr << "FAIL: " << msg << "\n";
    std::exit(1);
  }
}

}  // namespace

int main(int argc, char** argv) {
  rp::dashboard::test::IsolatedSettings isolated_settings;
  QApplication app(argc, argv);

  auto screen = create_library_screen();
  expect(screen != nullptr && screen->descriptor().id == "library", "LibraryScreen registered");

  auto* widget = dynamic_cast<LibraryWidget*>(screen->widget());
  expect(widget != nullptr, "LibraryWidget cast");
  widget->resize(1024, 720);

  CatalogData cat;
  cat.workflows.push_back({"character_lock.v1", "rp-comfy-segments@1", {"base"}, {}});
  cat.style = {"anime cel", "blurry", "charlotte_v2"};
  widget->set_catalog(cat);
  expect(widget->catalog().workflows.size() == 1, "catalog applied");

  widget->set_vault_notes({{"a", "Simplex", "ml/Simplex.md", {"Concept"}, {}},
                           {"b", "Lecture", "Lecture.md", {}, {"Simplex"}}});
  expect(widget->vault_notes().size() == 2, "vault notes applied");
  auto* vault_list = widget->findChild<QListWidget*>("vaultNotesList");
  expect(vault_list && vault_list->count() == 2, "vault notes list");

  if (const char* port_env = std::getenv("RP_LIBRARY_LIVE_PORT"); port_env && *port_env) {
    rp::dashboard::ApiClient live(rp::dashboard::ApiTarget{
        rp::dashboard::validate_control_url(std::string("http://127.0.0.1:") + port_env).url, {}});
    widget->set_api_client(&live);
    QEventLoop loop;
    bool cat_ok = false;
    bool led_ok = false;
    QObject::connect(widget, &LibraryWidget::catalog_loaded, &loop, [&](int wfs, int) {
      cat_ok = (wfs >= 1);
      if (cat_ok && led_ok) loop.quit();
    });
    QObject::connect(widget, &LibraryWidget::ledger_loaded, &loop, [&](int) {
      led_ok = true;
      if (cat_ok && led_ok) loop.quit();
    });
    QTimer::singleShot(3000, &loop, &QEventLoop::quit);
    widget->reload();
    loop.exec();
    expect(cat_ok && led_ok, "LibraryWidget::reload() loaded live /catalog & /ledger");
  }

  // A late catalog/ledger reply must not replace a newer reload.
  {
    rp::dashboard::test::FakeControl fake;
    fake.reply("GET /catalog", 200,
               R"({"workflows":[{"name":"old.v1","format":"x","pipeline":[],"issues":[]}],
                   "prompts":[],"style":{},"nodes":[]})");
    fake.reply("GET /ledger", 200, R"({"models_root":"/old","rows":[{"key":"old.safetensors"}]})");
    fake.delay("GET /catalog", 250);
    fake.delay("GET /ledger", 250);
    LibraryWidget late;
    late.set_api_client(fake.make_client(&late));
    late.reload();
    QElapsedTimer clock;
    clock.start();
    while ((fake.count("GET", "/catalog") < 1 || fake.count("GET", "/ledger") < 1) &&
           clock.elapsed() < 2000)
      QCoreApplication::processEvents(QEventLoop::AllEvents, 20);
    fake.reply("GET /catalog", 200,
               R"({"workflows":[{"name":"new.v1","format":"x","pipeline":[],"issues":[]}],
                   "prompts":[],"style":{},"nodes":[]})");
    fake.reply("GET /ledger", 200, R"({"models_root":"/new","rows":[{"key":"new.safetensors"}]})");
    fake.delay("GET /catalog", 0);
    fake.delay("GET /ledger", 0);
    late.reload();
    clock.restart();
    while ((fake.count("GET", "/catalog") < 2 || fake.count("GET", "/ledger") < 2) &&
           clock.elapsed() < 2000)
      QCoreApplication::processEvents(QEventLoop::AllEvents, 20);
    clock.restart();
    while (clock.elapsed() < 400) QCoreApplication::processEvents(QEventLoop::AllEvents, 20);
    expect(late.catalog().workflows.size() == 1 && late.catalog().workflows.front().name == "new.v1",
           "late catalog reply must not replace the newer reload");
    expect(late.ledger().rows.size() == 1 && late.ledger().rows.front().key == "new.safetensors",
           "late ledger reply must not replace the newer reload");
  }

  // A late vault-notes reply must not replace a newer reload.
  {
    rp::dashboard::test::FakeControl fake;
    fake.reply("GET /catalog", 200,
               R"({"workflows":[],"prompts":[],"style":{},"nodes":[]})");
    fake.reply("GET /ledger", 200, R"({"models_root":"/m","rows":[]})");
    fake.reply("GET /ca/vault/notes", 200,
               R"({"notes":[{"id":"old","title":"Old note","path":"old.md"}]})");
    fake.delay("GET /ca/vault/notes", 250);
    LibraryWidget late;
    late.set_api_client(fake.make_client(&late));
    late.reload();
    QElapsedTimer clock;
    clock.start();
    while (fake.count("GET", "/ca/vault/notes") < 1 && clock.elapsed() < 2000)
      QCoreApplication::processEvents(QEventLoop::AllEvents, 20);
    fake.reply("GET /ca/vault/notes", 200,
               R"({"notes":[{"id":"new","title":"New note","path":"new.md"}]})");
    fake.delay("GET /ca/vault/notes", 0);
    late.reload();
    clock.restart();
    while (fake.count("GET", "/ca/vault/notes") < 2 && clock.elapsed() < 2000)
      QCoreApplication::processEvents(QEventLoop::AllEvents, 20);
    clock.restart();
    while (clock.elapsed() < 400) QCoreApplication::processEvents(QEventLoop::AllEvents, 20);
    expect(late.vault_notes().size() == 1 && late.vault_notes().front().id == "new",
           "late vault-notes reply must not replace the newer reload");
  }

  std::cout << "library_gui_smoke_test: ALL PASS\n";
  return 0;
}
