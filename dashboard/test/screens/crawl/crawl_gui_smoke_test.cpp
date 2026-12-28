// Offscreen GUI smoke for the native Crawl screen (#59, #230).
// Locked chips (age, style-artist, character, or locked=true) have no remove
// control. A job chip does, until the viewer is a partner. Every server here is
// canned and every tag made up.

#include <QApplication>
#include <QCheckBox>
#include <QComboBox>
#include <QElapsedTimer>
#include <QFrame>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLineEdit>
#include <QListWidget>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QSpinBox>

#include <functional>
#include <iostream>
#include <memory>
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
  widget.set_role(DashboardRole::Overseer);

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

  // The locked rules are rows of their own list, each with its reason.
  auto locked_rows = [](CrawlWidget& w) {
    QStringList rows;
    if (auto* list = w.findChild<QListWidget*>(QStringLiteral("crawl-locked-list"))) {
      for (int i = 0; i < list->count(); ++i) rows << list->item(i)->text();
    }
    return rows;
  };
  const QStringList three_rules = {QStringLiteral("[age] age-rule (permanent age rule)"),
                                   QStringLiteral("[style-artist] style-rule (style rule)"),
                                   QStringLiteral("[character] cast-rule (cast rule)")};
  check(locked_rows(widget) == three_rules, "three locked badges are shown with their reasons");

  if (!removes.isEmpty()) removes[0]->click();
  check(widget.current_draft().exclude.empty(), "job exclude dropped");
  check(widget.findChildren<QPushButton*>(QStringLiteral("crawl-chip-remove")).isEmpty(),
        "no remove control remains");
  check(widget.findChildren<QFrame*>(QStringLiteral("crawl-chip")).isEmpty(), "job chip left the row");
  check(locked_rows(widget) == three_rules, "locked chips stayed");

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
  auto last_body = [](const rp::dashboard::test::FakeControl& fake, const char* target) {
    QByteArray body;
    for (const auto& seen : fake.seen()) {
      if (seen.method == "POST" && seen.target == target) body = seen.body;
    }
    return body;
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
    tracked.set_role(DashboardRole::Overseer);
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
    stuck.set_role(DashboardRole::Overseer);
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
    busy.set_role(DashboardRole::Overseer);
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
    refused.set_role(DashboardRole::Overseer);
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
    bare.set_role(DashboardRole::Overseer);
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
    second.set_role(DashboardRole::Overseer);
    second.set_draft(wanted);
    if (auto* spin = second.findChild<QSpinBox*>(QStringLiteral("crawl-max-items"))) spin->setValue(3);
    if (auto* button = queue_button(second)) button->click();
    check(wait_for([&] { return fake.count("POST", "/jobs/pipeline") == 1; }), "job posted");
    QByteArray body = last_body(fake, "/jobs/pipeline");
    check(body.contains("gelbooru-out") && body.contains("output_dir"), "folder is in the payload");
    check(body.contains("max_items"), "post limit is in the payload");
    if (dir) dir->clear();
    check(wait_for([&] { return queue_button(second) && queue_button(second)->isEnabled(); }),
          "the first crawl ends before the next is queued");
    if (auto* button = queue_button(second)) button->click();
    check(wait_for([&] { return fake.count("POST", "/jobs/pipeline") == 2; }), "second job posted");
    body = last_body(fake, "/jobs/pipeline");
    check(!body.contains("output_dir"), "a blank folder sends no output_dir");
  }

  // ---- the query preview (#59) ----
  const char* preview_path = "/pipeline/query/preview";
  const QByteArray preview = QByteArray("POST ") + preview_path;
  // The server folds underscores to spaces, so its job chip is not spelled like the field.
  auto preview_reply = [](const QByteArray& sent, int count) {
    return QByteArray(R"({"preview_scope":"catalog","preview_count":)") + QByteArray::number(count) +
           R"(,"effective":{"locked_includes":[],"locked_excludes":[
             {"tag":"rule one","badge":"age","locked":true,"reason":"example reason 1","removable":false},
             {"tag":"rule two","badge":"age","locked":true,"reason":"example reason 2","removable":true},
             {"tag":"my exclude","badge":"job","locked":false,"reason":"transient exclude","removable":true}]},
             "compiled":{"source":"danbooru","sent":")" + sent + R"(","sent_native_parts":[],
             "client_side":[{"text":"third tag","badge":"job","locked":false,"kind":"include"},
               {"text":"rule one","badge":"age","locked":true,"kind":"exclude"},
               {"text":"rule two","badge":"age","locked":true,"kind":"exclude"}],
             "post_download_checks":["example check"],"count_upper_bound_only":true,"tag_slots":2}})";
  };
  auto label = [](CrawlWidget& w, const char* name) {
    auto* found = w.findChild<QLabel*>(QString::fromLatin1(name));
    return found ? found->text() : QString();
  };
  auto plain = [](CrawlWidget& w, const char* name) {
    auto* found = w.findChild<QPlainTextEdit*>(QString::fromLatin1(name));
    return found ? found->toPlainText() : QStringLiteral("missing");
  };
  auto json = [](const QByteArray& body) { return QJsonDocument::fromJson(body).object(); };
  auto pump = [&](int ms) {
    QElapsedTimer clock;
    clock.start();
    while (clock.elapsed() < ms) app.processEvents(QEventLoop::AllEvents, 20);
  };
  TagQueryDraft previewed = wanted;
  previewed.exclude = {"my_exclude"};

  {
    // Overseer: the preview asks about exactly what Queue sends, and shows the whole reply.
    rp::dashboard::test::FakeControl fake;
    fake.reply(preview, 200, preview_reply("example_tag -rule_one", 5));
    fake.reply("POST /jobs/pipeline", 201, queued);
    fake.reply(poll, 200, R"({"state":"failed","error":"done"})");
    CrawlWidget w;
    w.set_api(fake.make_client(&w));
    w.set_role(DashboardRole::Overseer);
    if (auto* box = w.findChild<QComboBox*>()) box->setCurrentText(QStringLiteral("  danbooru "));
    w.set_draft(previewed);
    check(wait_for([&] { return label(w, "crawl-preview-count").contains("Local catalog matches: 5"); }),
          "the local count is shown and named as local");
    check(fake.count("POST", preview_path) == 1, "one draft asks for one preview");
    check(label(w, "crawl-preview-count").contains("every rating"),
          "the local count says that it ignores the blank rating rule");
    check(plain(w, "crawl-preview-sent") == "example_tag -rule_one", "the sent query is shown");
    check(plain(w, "crawl-preview-client").contains("third tag (include)") &&
              plain(w, "crawl-preview-client").contains("2 locked rules") &&
              !plain(w, "crawl-preview-client").contains("rule one"),
          "own tags are listed on this side, locked rules only counted");
    check(label(w, "crawl-preview-checks").contains("example check"), "later checks are shown");
    check(label(w, "crawl-preview-rating").contains("only general and sensitive"),
          "a blank rating states the crawler's own rule");

    check(label(w, "crawl-locked-count").contains("Locked rules: 2"), "locked rules are counted");
    check(locked_rows(w) == QStringList({"[age] rule one (example reason 1)",
                                         "[age] rule two (example reason 2)"}),
          "each locked rule has its reason");
    const auto chips = w.findChildren<QFrame*>(QStringLiteral("crawl-chip"));
    check(chips.size() == 1 && chips[0]->property("chipTag").toString() == "my_exclude",
          "the row holds the typed exclude once");
    check(w.findChildren<QPushButton*>(QStringLiteral("crawl-chip-remove")).size() == 1,
          "only the typed exclude can be removed");

    for (const auto& [toggle, target] : {std::pair{"crawl-locked-toggle", "crawl-locked-list"},
                                         std::pair{"crawl-effective-toggle", "crawl-effective-panel"}}) {
      auto* button = w.findChild<QPushButton*>(QString::fromLatin1(toggle));
      auto* body = w.findChild<QWidget*>(QString::fromLatin1(target));
      check(button && body && !body->isVisibleTo(&w), "details start folded");
      if (button) button->click();
      check(body && body->isVisibleTo(&w), "the button unfolds them");
    }

    if (auto* button = queue_button(w)) button->click();
    check(wait_for([&] { return fake.count("POST", "/jobs/pipeline") == 1; }), "crawl queued");
    const QJsonObject asked = json(last_body(fake, preview_path));
    const QJsonObject sent = json(last_body(fake, "/jobs/pipeline")).value("payload").toObject();
    check(asked.keys() == QStringList({"query", "source"}), "the preview sends no other field");
    check(!asked.value("query").toObject().isEmpty() && asked.value("query") == sent.value("query") &&
              asked.value("source") == "danbooru" && sent.value("source") == "danbooru",
          "the preview and the crawl send the same query and source, without the spaces around it");

    previewed.rating = "q";
    w.set_draft(previewed);
    check(label(w, "crawl-preview-status").contains("for the previous query"),
          "after an edit the old values are marked as old");
    check(wait_for([&] { return fake.count("POST", preview_path) == 2 &&
                                label(w, "crawl-preview-rating").isEmpty(); }),
          "a typed rating drops the blank rating note");
    check(json(last_body(fake, preview_path)).value("query").toObject().value("rating") == "q",
          "a typed rating is previewed");
    previewed.rating.reset();

    QLineEdit* include = nullptr;
    for (auto* edit : w.findChildren<QLineEdit*>()) {
      if (edit->placeholderText().startsWith(QStringLiteral("include tags"))) include = edit;
    }
    check(include != nullptr, "include field exists");
    if (include) include->setText(QStringLiteral("example_tag, added_tag"));
    check(wait_for([&] { return fake.count("POST", preview_path) == 3; }) &&
              json(last_body(fake, preview_path)).value("query").toObject().value("include") ==
                  QJsonArray({"example_tag", "added_tag"}),
          "a tag typed in Include alone is previewed");
  }

  {
    // Partner: opening the screen loads the preview, and nothing in it can be removed.
    rp::dashboard::test::FakeControl fake;
    fake.reply("GET /health", 200,
               R"({"session":{"account":{"name":"pat","role":"partner"}}})");
    fake.reply(preview, 200, preview_reply("example_tag", 5));
    CrawlWidget w;
    w.set_api(fake.make_client(&w));
    w.set_draft(previewed);
    w.reload_session();
    check(wait_for([&] { return w.role() == DashboardRole::Partner && locked_rows(w).size() == 2; }),
          "a partner sees the locked rules");
    check(w.findChildren<QPushButton*>(QStringLiteral("crawl-chip-remove")).isEmpty(),
          "a partner can remove nothing after a preview");
    auto* toggle = w.findChild<QPushButton*>(QStringLiteral("crawl-effective-toggle"));
    check(toggle && toggle->isEnabled(), "a partner can read the effective query");
  }

  {
    // A preview that fails or cannot be read says so and takes the old values away.
    const struct {
      int status;
      QByteArray body;
      const char* expected;
    } bad[] = {{400, R"({"error":"example: refused"})", "example: refused"},
               {200, "not json", "could not be read"},
               {200, "{}", "could not be read"}};
    for (const auto& b : bad) {
      rp::dashboard::test::FakeControl fake;
      fake.reply(preview, 200, preview_reply("example_tag", 5));
      CrawlWidget w;
      w.set_api(fake.make_client(&w));
      w.set_role(DashboardRole::Overseer);
      w.set_draft(previewed);
      check(wait_for([&] { return locked_rows(w).size() == 2; }), "a good preview comes first");
      fake.reply(preview, b.status, b.body);
      w.set_draft(wanted);
      check(wait_for([&] { return label(w, "crawl-preview-status").contains(b.expected); }), b.expected);
      check(locked_rows(w).isEmpty() && label(w, "crawl-locked-count").contains("unknown") &&
                !label(w, "crawl-preview-count").contains("5") &&
                plain(w, "crawl-preview-sent").isEmpty() && plain(w, "crawl-preview-client").isEmpty() &&
                label(w, "crawl-preview-checks").isEmpty(),
            "a failed preview clears the old values");
      fake.reply(preview, 200, preview_reply("example_tag", 6));
      if (auto* again = w.findChild<QPushButton*>(QStringLiteral("crawl-preview-refresh"))) again->click();
      check(wait_for([&] { return label(w, "crawl-preview-count").contains("matches: 6"); }) &&
                label(w, "crawl-preview-status").isEmpty(),
            "Refresh recovers");
    }
  }

  {
    // Every crawl has locked rules, so a reply that lists none is not shown as "0 rules".
    rp::dashboard::test::FakeControl fake;
    fake.reply(preview, 200, preview_reply("example_tag", 5));
    CrawlWidget w;
    w.set_api(fake.make_client(&w));
    w.set_role(DashboardRole::Overseer);
    w.set_draft(previewed);
    check(wait_for([&] { return locked_rows(w).size() == 2; }), "a reply with locked rules comes first");
    fake.reply(preview, 200,
               R"({"preview_scope":"catalog","preview_count":3,"compiled":{"source":"danbooru","sent":"no_rules"}})");
    w.set_draft(wanted);
    check(wait_for([&] { return plain(w, "crawl-preview-sent") == "no_rules"; }),
          "the rest of a reply without locked rules is shown");
    check(locked_rows(w).isEmpty() && label(w, "crawl-locked-count").contains("unknown") &&
              !label(w, "crawl-locked-count").contains("0"),
          "locked rules the reply does not list are unknown, not zero");
  }

  // An answer to an older draft is dropped, during the debounce and after the newer answer.
  for (const int held_ms : {100, 1200}) {
    rp::dashboard::test::FakeControl fake;
    fake.reply(preview, 200, preview_reply("older_draft", 1));
    fake.delay(preview, held_ms);
    CrawlWidget w;
    w.set_api(fake.make_client(&w));
    w.set_role(DashboardRole::Overseer);
    w.set_draft(previewed);
    check(wait_for([&] { return fake.count("POST", preview_path) == 1; }), "older preview asked");
    fake.reply(preview, 200, preview_reply("newer_draft", 2));
    fake.delay(preview, 0);
    w.set_draft(wanted);
    bool saw_older = false;
    QElapsedTimer clock;
    clock.start();
    while (clock.elapsed() < held_ms + 800) {
      app.processEvents(QEventLoop::AllEvents, 10);
      saw_older = saw_older || plain(w, "crawl-preview-sent") == "older_draft";
    }
    check(!saw_older, "the older answer is never shown");
    check(wait_for([&] { return plain(w, "crawl-preview-sent") == "newer_draft"; }),
          "the newer answer stays");
  }

  {
    // The widget may go while its requests run; the client outlives it, as in the app.
    rp::dashboard::test::FakeControl fake;
    fake.reply(preview, 200, preview_reply("example_tag", 5));
    fake.delay(preview, 200);
    fake.delay("GET /health", 200);
    auto* client = fake.make_client(&fake);
    auto w = std::make_unique<CrawlWidget>();
    w->set_api(client);
    w->reload_session();
    check(wait_for([&] { return fake.count("POST", preview_path) == 1; }), "a preview is running");
    w.reset();
    pump(500);
  }

  {
    // Many rules do not widen the screen, and without a source nothing is asked.
    rp::dashboard::test::FakeControl fake;
    CrawlWidget w;
    w.set_api(fake.make_client(&w));
    w.set_role(DashboardRole::Overseer);
    const int width = w.minimumSizeHint().width();
    std::vector<ChipView> many;
    for (int i = 0; i < 300; ++i)
      many.push_back(make(("example rule " + std::to_string(i)).c_str(), "age", true, false, "example"));
    w.set_preview_chips(many);
    if (auto* toggle = w.findChild<QPushButton*>(QStringLiteral("crawl-locked-toggle"))) toggle->click();
    check(locked_rows(w).size() == 300 && w.minimumSizeHint().width() <= width,
          "300 locked rules leave the width alone");
    if (auto* box = w.findChild<QComboBox*>()) box->setCurrentText(QStringLiteral("  "));
    check(wait_for([&] { return label(w, "crawl-preview-status").contains("Choose a source"); }),
          "a blank source is explained");
    check(fake.count("POST", preview_path) == 0, "a blank source is not posted");
  }

  if (failures == 0) std::cout << "crawl_gui_smoke_test OK\n";
  return failures == 0 ? 0 : 1;
}
