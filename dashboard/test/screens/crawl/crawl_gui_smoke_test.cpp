// Offscreen GUI smoke for the native Crawl screen (#59, #230).
// Locked chips (age, style-artist, character, or locked=true) have no remove
// control. A job chip does, until the viewer is a partner.

#include <QApplication>
#include <QCheckBox>
#include <QComboBox>
#include <QElapsedTimer>
#include <QFrame>
#include <QLineEdit>
#include <QPushButton>
#include <QSpinBox>

#include <functional>
#include <iostream>
#include <string>

#include "../ca_tasks/fake_control.hpp"
#include "support/isolated_settings.hpp"
#include "screens/crawl/crawl_screen.hpp"
#include "screens/crawl/register.hpp"

int main(int argc, char* argv[]) {
  rp::dashboard::test::IsolatedSettings isolated_settings;
  qputenv("QT_QPA_PLATFORM", "offscreen");
  QApplication app(argc, argv);

  auto screen = rp::dashboard::crawl::create_crawl_screen();
  int failures = 0;
  auto check = [&](bool cond, const char* msg) {
    if (!cond) {
      std::cerr << "GUI SMOKE FAIL: " << msg << "\n";
      ++failures;
    }
  };
  check(screen->descriptor().id == "crawl", "descriptor id");
  check(std::string(screen->descriptor().group) == "Dataset & Models", "nav group");
  check(screen->widget() != nullptr, "widget exists");

  using namespace rp::dashboard::crawl;
  using rp::dashboard::query_chips::ChipView;
  CrawlWidget widget;
  widget.resize(900, 600);
  widget.show();

  QCheckBox* dry_run = nullptr;
  for (auto* box : widget.findChildren<QCheckBox*>()) {
    if (box->text().contains(QStringLiteral("Dry run"))) dry_run = box;
  }
  check(dry_run && dry_run->isChecked(), "dry-run is the default");

  auto make = [](const char* tag, const char* badge, bool locked, bool removable, const char* reason) {
    ChipView chip;
    chip.tag = tag;
    chip.badge = badge;
    chip.locked = locked;
    chip.removable = removable;
    chip.reason = reason;
    return chip;
  };
  // removable=true on the age chip is a hostile payload; the control must stay hidden.
  widget.set_preview_chips({
      make("age-rule", "age", true, true, "permanent age rule"),
      make("style-rule", "style-artist", true, false, "style rule"),
      make("cast-rule", "character", false, false, "cast rule"),
      make("job-rule", "job", false, true, "transient exclude"),
  });
  TagQueryDraft draft = empty_query_draft();
  draft.exclude = {"job-rule"};
  widget.set_draft(draft);

  QList<QPushButton*> removes = widget.findChildren<QPushButton*>(QStringLiteral("crawl-chip-remove"));
  check(removes.size() == 1, "only the job chip is removable");
  check(removes.size() == 1 && removes[0]->property("chipTag").toString() == QStringLiteral("job-rule"),
        "remove control is the job chip");

  int locked_tips = 0;
  for (auto* frame : widget.findChildren<QFrame*>(QStringLiteral("crawl-chip"))) {
    const QString badge = frame->property("chipBadge").toString();
    if (badge == QLatin1String("age") || badge == QLatin1String("style-artist") ||
        badge == QLatin1String("character")) {
      check(!frame->toolTip().isEmpty(), "locked chip exposes a hover reason");
      ++locked_tips;
    }
  }
  check(locked_tips == 3, "three locked badges are shown");

  if (!removes.isEmpty()) removes[0]->click();
  check(widget.current_draft().exclude.empty(), "job exclude dropped");
  check(widget.findChildren<QPushButton*>(QStringLiteral("crawl-chip-remove")).isEmpty(),
        "no remove control remains");
  int remaining = 0;
  for (auto* frame : widget.findChildren<QFrame*>(QStringLiteral("crawl-chip"))) {
    const QString tag = frame->property("chipTag").toString();
    check(tag != QLatin1String("job-rule"), "job chip left the row");
    if (tag == QLatin1String("age-rule") || tag == QLatin1String("style-rule") ||
        tag == QLatin1String("cast-rule"))
      ++remaining;
  }
  check(remaining == 3, "locked chips stayed");

  draft = empty_query_draft();
  draft.exclude = {"job-rule"};
  widget.set_draft(draft);
  widget.set_role(DashboardRole::Partner);
  check(widget.findChildren<QPushButton*>(QStringLiteral("crawl-chip-remove")).isEmpty(),
        "partner sees no remove control");
  check(dry_run && dry_run->isChecked() && !dry_run->isEnabled(), "partner stays on dry-run");
  bool saw_disabled_edit = false;
  for (auto* edit : widget.findChildren<QLineEdit*>()) {
    if (!edit->isEnabled()) saw_disabled_edit = true;
  }
  check(saw_disabled_edit, "partner editors are read-only");

  widget.show_source_status(
      "danbooru",
      R"({"sources":{"danbooru":{"interval_s":1,"paid_tier":false,"paid_tier_notes":"free tier"}}})");
  widget.show_preview_metrics(
      R"({"filter_pass_rate":0.5,"character_hits":[{"tag":"cast-a","count":2}],
          "samples":[{"image_id":"img1","sha256_prefix":"abcd"}]})");
  auto label_text = [&](const char* name) {
    auto* label = widget.findChild<QLabel*>(QString::fromLatin1(name));
    return label ? label->text() : QString();
  };
  check(label_text("desk-rate") == QStringLiteral("Rate budget: 1 request at a time, at least 1 s apart"),
        "rate budget label");
  check(label_text("desk-paid") == QStringLiteral("Paid tier: off"), "paid tier label");
  auto* paid = widget.findChild<QLabel*>(QStringLiteral("desk-paid"));
  check(paid && paid->toolTip() == QStringLiteral("free tier"), "paid tier note is the tooltip");
  check(label_text("desk-pass") == QStringLiteral("Pass rate: 50%"), "pass rate label");
  check(label_text("desk-hits") == QStringLiteral("Character hits: cast-a 2"), "character hits label");
  check(label_text("desk-samples") == QStringLiteral("Preview samples: img1 abcd"), "samples label");

  // A queued crawl is followed to its end against a canned control server.
  auto wait_for = [&](const std::function<bool()>& done) {
    QElapsedTimer clock;
    clock.start();
    while (!done() && clock.elapsed() < 8000) app.processEvents(QEventLoop::AllEvents, 50);
    return done();
  };
  auto shows = [](CrawlWidget& w, const char* needle) {
    for (auto* label : w.findChildren<QLabel*>()) {
      if (label->text().contains(QString::fromUtf8(needle))) return true;
    }
    return false;
  };
  auto queue_button = [](CrawlWidget& w) -> QPushButton* {
    for (auto* button : w.findChildren<QPushButton*>()) {
      if (button->text().startsWith(QStringLiteral("Queue"))) return button;
    }
    return nullptr;
  };
  TagQueryDraft wanted = empty_query_draft();
  wanted.include = {"example_tag"};
  const QByteArray id(32, 'a');
  const QByteArray poll = "GET /jobs/pipeline/" + id;
  const QByteArray queued = R"({"id":")" + id + R"(","state":"queued"})";

  struct Case {
    const char* name;
    QByteArray job;
    const char* expected;
  };
  const Case cases[] = {
      {"a failed job shows the worker's error",
       R"({"state":"failed","error":"example: this source requires credentials"})",
       "example: this source requires credentials"},
      {"a placeholder worker is reported, not shown as success",
       R"({"state":"succeeded","result":{"stub":true,"kind":"crawl"}})", "crawler did not run"},
      {"a query the site has nothing for says so",
       R"({"state":"succeeded","result":{"mode":"real","posts_seen":0,"accepted":0,"skipped":0,"site_count":0}})",
       "no posts"},
      {"posts dropped by filters are counted by reason",
       R"({"state":"succeeded","result":{"mode":"real","posts_seen":3,"accepted":0,"skipped":3,"skip_reasons":{"banned_tag_hits":3}}})",
       "banned-tag filter: 3"},
      {"a dry run says nothing was downloaded",
       R"({"state":"succeeded","result":{"mode":"dry-run","posts_seen":5,"accepted":4,"skipped":1}})",
       "Nothing was downloaded"},
      {"a download names its folder",
       R"({"state":"succeeded","result":{"mode":"real","posts_seen":3,"accepted":2,"skipped":1,"downloaded":2,"target":"/example/out"}})",
       "/example/out"},
      {"running progress is shown",
       R"({"state":"running","progress":0.5,"status_text":"5 of 10 posts checked"})",
       "5 of 10 posts checked"},
  };
  for (const Case& c : cases) {
    rp::dashboard::test::FakeControl fake;
    fake.reply("POST /jobs/pipeline", 201, queued);
    fake.reply(poll, 200, c.job);
    CrawlWidget tracked;
    tracked.set_api(fake.make_client(&tracked));
    tracked.set_draft(wanted);
    auto* button = queue_button(tracked);
    check(button != nullptr, "queue button exists");
    if (button) button->click();
    check(wait_for([&] { return shows(tracked, c.expected); }), c.name);
  }

  {
    // A crawl no worker picks up says so, and is still followed when one finally does.
    rp::dashboard::test::FakeControl fake;
    fake.reply("POST /jobs/pipeline", 201, queued);
    fake.reply(poll, 200, R"({"state":"queued"})");
    CrawlWidget stuck;
    stuck.set_queued_warning_after(0);
    stuck.set_api(fake.make_client(&stuck));
    stuck.set_draft(wanted);
    if (auto* button = queue_button(stuck)) button->click();
    auto* error = stuck.findChild<QLabel*>(QStringLiteral("crawl-error"));
    check(wait_for([&] { return error && error->text().contains("no worker has picked it up"); }),
          "a crawl that is never picked up is reported as a problem");
    fake.reply(poll, 200, R"({"state":"queued","error":"waiting for a free job slot"})");
    check(wait_for([&] { return error && error->text().contains("waiting for a free job slot"); }),
          "the control server's reason for the wait is shown");
    fake.reply(poll, 200,
               R"({"state":"succeeded","result":{"mode":"real","posts_seen":3,"accepted":2,"skipped":1,"downloaded":2,"target":"/example/late"}})");
    check(wait_for([&] { return shows(stuck, "/example/late"); }),
          "polling continues past the warning");
  }

  {
    // One crawl at a time: a second press while the first runs posts nothing.
    rp::dashboard::test::FakeControl fake;
    fake.reply("POST /jobs/pipeline", 201, queued);
    fake.reply(poll, 200, R"({"state":"running","status_text":"1 of 3 posts checked"})");
    CrawlWidget busy;
    busy.set_api(fake.make_client(&busy));
    busy.set_draft(wanted);
    auto* button = queue_button(busy);
    if (button) button->click();
    check(button && !button->isEnabled(), "the button is off as soon as it is pressed");
    check(wait_for([&] { return shows(busy, "1 of 3 posts checked"); }), "first crawl is running");
    if (button) button->click();
    app.processEvents(QEventLoop::AllEvents, 200);
    check(fake.count("POST", "/jobs/pipeline") == 1, "a second press while running posts nothing");
    busy.set_role(DashboardRole::Overseer);
    check(button && !button->isEnabled(), "a session reload does not switch the button back on");
    fake.reply(poll, 200, R"({"state":"failed","error":"example: done"})");
    check(wait_for([&] { return button && button->isEnabled(); }),
          "the button is back once the crawl has ended");
  }

  {
    // A refused enqueue and a job the server no longer knows both give the button back.
    rp::dashboard::test::FakeControl fake;
    fake.reply("POST /jobs/pipeline", 403, R"({"error":"example: refused"})");
    CrawlWidget refused;
    refused.set_api(fake.make_client(&refused));
    refused.set_draft(wanted);
    auto* button = queue_button(refused);
    if (button) button->click();
    check(wait_for([&] { return shows(refused, "enqueue failed"); }), "a refused enqueue is shown");
    check(button && button->isEnabled(), "the button is back after a refused enqueue");
    fake.reply("POST /jobs/pipeline", 201, queued);
    fake.reply(poll, 404, R"({"error":"example: no such job"})");
    if (button) button->click();
    check(wait_for([&] { return shows(refused, "Lost track of crawl job"); }), "a lost job is shown");
    check(button && button->isEnabled(), "the button is back after the job is lost");
  }

  {
    // Without an include tag the tab says what is missing and posts nothing.
    rp::dashboard::test::FakeControl fake;
    CrawlWidget bare;
    bare.set_api(fake.make_client(&bare));
    if (auto* button = queue_button(bare)) button->click();
    check(wait_for([&] { return shows(bare, "at least one include tag"); }),
          "an empty query is explained");
    check(fake.count("POST", "/jobs/pipeline") == 0, "an empty query is not posted");
  }

  {
    // The output folder is kept per source and sent with the job; blank sends none.
    rp::dashboard::test::FakeControl fake;
    fake.reply("POST /jobs/pipeline", 201, queued);
    fake.reply(poll, 200, R"({"state":"failed","error":"done"})");
    auto choose = [](CrawlWidget& w, const char* source) {
      if (auto* box = w.findChild<QComboBox*>()) box->setCurrentText(QString::fromLatin1(source));
    };
    {
      CrawlWidget first;
      choose(first, "gelbooru");
      auto* dir = first.findChild<QLineEdit*>(QStringLiteral("crawl-output-dir"));
      check(dir != nullptr, "output folder field exists");
      check(first.findChild<QPushButton*>(QStringLiteral("crawl-output-browse")) != nullptr,
            "output folder picker exists");
      check(dir && dir->text().isEmpty(), "output folder defaults to blank");
      if (dir) dir->setText(QStringLiteral("/example/gelbooru-out"));
      choose(first, "danbooru");
      check(dir && dir->text().isEmpty(), "another source keeps its own folder");
      if (dir) dir->setText(QStringLiteral("/example/danbooru-out"));
      choose(first, "gelbooru");
      check(dir && dir->text() == QStringLiteral("/example/gelbooru-out"),
            "switching back restores the folder");
    }
    CrawlWidget second;
    choose(second, "gelbooru");
    auto* dir = second.findChild<QLineEdit*>(QStringLiteral("crawl-output-dir"));
    check(dir && dir->text() == QStringLiteral("/example/gelbooru-out"),
          "the folder survives a new widget");
    second.set_api(fake.make_client(&second));
    second.set_draft(wanted);
    if (auto* spin = second.findChild<QSpinBox*>(QStringLiteral("crawl-max-items"))) spin->setValue(3);
    if (auto* button = queue_button(second)) button->click();
    check(wait_for([&] { return fake.count("POST", "/jobs/pipeline") == 1; }), "job posted");
    QByteArray body;
    for (const auto& seen : fake.seen()) {
      if (seen.method == "POST") body = seen.body;
    }
    check(body.contains("gelbooru-out") && body.contains("output_dir"), "folder is in the payload");
    check(body.contains("max_items"), "post limit is in the payload");
    if (dir) dir->clear();
    check(wait_for([&] { return queue_button(second) && queue_button(second)->isEnabled(); }),
          "the first crawl ends before the next is queued");
    if (auto* button = queue_button(second)) button->click();
    check(wait_for([&] { return fake.count("POST", "/jobs/pipeline") == 2; }), "second job posted");
    for (const auto& seen : fake.seen()) {
      if (seen.method == "POST") body = seen.body;
    }
    check(!body.contains("output_dir"), "a blank folder sends no output_dir");
  }

  if (failures == 0) std::cout << "crawl_gui_smoke_test OK\n";
  return failures == 0 ? 0 : 1;
}
