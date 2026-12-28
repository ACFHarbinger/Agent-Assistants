// Qt-free ctest for the Crawl screen core (#230).

#include <cstdlib>
#include <iostream>
#include <string>

#include "screens/crawl/crawl_model.hpp"
#include "core/json/json_lite.hpp"
#include "ui/data/query_chips.hpp"
#include "ui/data/query_desk.hpp"

using namespace rp::dashboard::crawl;
using rp::dashboard::json_lite::Value;

namespace {

void expect(bool cond, const char* msg) {
  if (!cond) {
    std::cerr << "FAIL: " << msg << "\n";
    std::exit(1);
  }
}

}  // namespace

int main() {
  // split_tags
  const auto tags = split_tags("a, b  c,d");
  expect(tags.size() == 4 && tags[0] == "a" && tags[3] == "d", "split_tags");
  expect(split_tags("").empty(), "split_tags empty");

  // query round-trip
  TagQueryDraft q = empty_query_draft();
  q.include = {"1girl", "solo"};
  q.exclude = {"lowres"};
  q.rating = "s";
  const Value j = query_to_json(q);
  TagQueryDraft back;
  expect(query_from_json(j, back), "query round-trip");
  expect(back.include.size() == 2 && back.exclude.size() == 1, "query lists");
  expect(back.rating && *back.rating == "s", "query rating");
  expect(!back.min_site_score, "unset min_site_score stays null");
  const Value empty = query_to_json(empty_query_draft());
  expect(empty.find("rating")->is_null() && empty.find("include")->is_array(), "empty draft shape");

  // enqueue payload: dry-run -> confirm=false; live -> confirm=true
  const Value dry = build_enqueue_payload("danbooru", q, true);
  expect(dry.string_or("kind") == "crawl", "kind");
  expect(dry.find("confirm")->bool_val == false, "dry-run confirm false");
  const auto* payload = dry.find("payload");
  expect(payload && payload->bool_or("dry_run") == true, "payload dry_run");
  expect(payload->find("query")->find("include")->arr_val.size() == 2, "payload query");
  const Value live = build_enqueue_payload("danbooru", q, false);
  expect(live.find("confirm")->bool_val == true, "live confirm true");

  // post limit and output folder
  expect(payload->int_or("max_items") == 100, "payload default max_items");
  expect(payload->find("output_dir") == nullptr, "no output_dir by default");
  const Value placed = build_enqueue_payload("gelbooru", q, false, "  /example/out dir ", 3);
  expect(placed.find("payload")->string_or("output_dir") == "/example/out dir", "output_dir trimmed");
  expect(placed.find("payload")->int_or("max_items") == 3, "payload max_items");
  const Value blank_dir = build_enqueue_payload("gelbooru", q, false, "   ", 3);
  expect(blank_dir.find("payload")->find("output_dir") == nullptr, "blank output_dir left out");

  // the preview asks about the same source and query, and sends nothing else
  using rp::dashboard::json_lite::dump;
  const Value asked = build_preview_payload("gelbooru", q);
  expect(asked.obj_val.size() == 2 && asked.string_or("source") == "gelbooru" &&
             asked.string_or("source") == placed.find("payload")->string_or("source") &&
             dump(*asked.find("query")) == dump(*placed.find("payload")->find("query")),
         "preview payload matches the crawl's");

  // what the tab says about a preview reply
  const std::string preview_body = R"({"preview_scope":"catalog","preview_count":5,
      "effective":{"locked_includes":[{"tag":"rule zero","badge":"character","locked":true}],
        "locked_excludes":[
          {"tag":"rule one","badge":"age","locked":true,"reason":"example","removable":true},
          {"tag":"","badge":"age","locked":true,"reason":"blank","removable":false},
          {"tag":"own tag","badge":"job","locked":false,"reason":"transient","removable":true}]},
      "compiled":{"source":"danbooru","sent":"tag_a tag_b","tag_slots":2,"count_upper_bound_only":true,
        "client_side":[{"text":"own tag","badge":"job","locked":false,"kind":"exclude"},
                       {"text":"rule one","badge":"age","locked":true,"kind":"exclude"}],
        "post_download_checks":["check one","check two"]}})";
  TagQueryDraft unrated = q;
  unrated.rating.reset();
  PreviewView shown;
  expect(describe_preview(preview_body, "danbooru", unrated, shown), "preview reply is read");
  expect(shown.locked.size() == 2 && shown.locked[0].tag == "rule zero" &&
             shown.locked[0].reason == "always included" && shown.locked[1].tag == "rule one" &&
             shown.locked[1].reason == "example",
         "only locked rules are kept, a removable flag does not free one");
  expect(shown.count_line.find("Local catalog matches: 5.") == 0 &&
             shown.count_line.find("from every source") != std::string::npos &&
             shown.count_line.find("the site was not asked") != std::string::npos &&
             shown.count_line.find("every rating") != std::string::npos,
         "the count is named as local and as not limited to the chosen source");
  expect(shown.sent == "tag_a tag_b" && shown.slots_line.find("source: 2.") != std::string::npos &&
             shown.slots_line.find("does not fit") != std::string::npos,
         "sent query and slots");
  expect(shown.client_side.size() == 2 && shown.client_side[0] == "own tag (exclude)" &&
             shown.client_side[1] == "1 locked rule from the list above",
         "locked clauses are counted, not repeated");
  expect(shown.checks.size() == 2 && shown.checks[1] == "check two", "later checks");
  expect(shown.rating_line.find("only general and sensitive") != std::string::npos,
         "a blank rating states the crawler's rule");
  expect(describe_preview(preview_body, "danbooru", q, shown) && shown.rating_line.empty() &&
             shown.count_line.find("every rating") == std::string::npos,
         "a typed rating has no such note");
  expect(describe_preview(R"({"preview_count":7,"compiled":{"source":"danbooru"}})", "danbooru", q,
                          shown) &&
             shown.count_line == "Local catalog matches: not reported." && shown.locked.empty() &&
             shown.sent == "not reported" && shown.slots_line.empty() &&
             shown.client_side.size() == 1 && shown.client_side[0] == "not reported",
         "a count that is not the catalog's is not called local, and what the reply leaves out is not guessed");
  for (const char* unreadable : {"", "not json", "[]", "{}", R"({"compiled":{"source":"other"}})"}) {
    PreviewView kept;
    kept.sent = "kept";
    expect(!describe_preview(unreadable, "danbooru", q, kept) && kept.sent == "kept",
           "an unreadable preview is refused");
  }

  // what the tab says about a job row
  auto view = [](const char* text) {
    Value row;
    expect(rp::dashboard::json_lite::parse(text, row), "parse job row");
    return describe_job(row);
  };
  auto has = [](const JobView& v, const char* needle) {
    return v.text.find(needle) != std::string::npos;
  };
  auto queued_view = view(R"({"state":"queued"})");
  expect(!queued_view.terminal && !queued_view.problem, "queued keeps polling");
  auto view_after = [](const char* text, int64_t waited) {
    Value row;
    expect(rp::dashboard::json_lite::parse(text, row), "parse job row");
    return describe_job(row, waited);
  };
  auto short_wait = view_after(R"({"state":"queued"})", kQueuedWarnSeconds - 1);
  expect(!short_wait.problem && has(short_wait, "Waiting for the crawler"), "queued before the limit");
  auto stuck = view_after(R"({"state":"queued"})", kQueuedWarnSeconds);
  expect(!stuck.terminal && stuck.problem && has(stuck, "no worker has picked it up") &&
             has(stuck, "Job Queue"),
         "queued past the limit is a problem and keeps polling");
  auto held = view_after(R"({"state":"queued","error":"waiting for a free job slot"})", 0);
  expect(!held.terminal && !held.problem && has(held, "waiting for a free job slot"),
         "a queued row's reason is shown");
  auto held_late = view_after(R"({"state":"queued","error":"waiting for a free job slot"})", 600);
  expect(!held_late.terminal && held_late.problem && has(held_late, "waiting for a free job slot"),
         "a reason that lasts is a problem");
  auto running = view(R"({"state":"running","status_text":"2 of 3 posts checked"})");
  expect(!running.terminal && has(running, "2 of 3 posts checked"), "running shows progress");
  expect(!view(R"({"state":"cancelling"})").terminal, "cancelling keeps polling");
  auto failed = view(R"({"state":"failed","error":"example: HTTP 401"})");
  expect(failed.terminal && failed.problem && has(failed, "example: HTTP 401"), "failed shows error");
  auto silent = view(R"({"state":"failed","error":null})");
  expect(silent.terminal && silent.problem && has(silent, "no reason"), "failed without text");
  auto interrupted = view(R"({"state":"interrupted","error":"supervisor restarted"})");
  expect(interrupted.problem && has(interrupted, "supervisor restarted"), "interrupted");
  auto cancelled = view(R"({"state":"cancelled"})");
  expect(cancelled.terminal && !cancelled.problem, "cancelled");
  auto stub = view(R"({"state":"succeeded","result":{"stub":true,"dry_run":false}})");
  expect(stub.terminal && stub.problem && has(stub, "did not run"), "stub is a problem");
  expect(view(R"({"state":"succeeded","result":null})").problem, "no result is a problem");
  expect(view(R"({"state":"succeeded","result":{}})").problem, "unreadable result is a problem");
  expect(view(R"({"state":"exploded"})").problem, "unknown state is a problem");
  auto none = view(R"({"state":"succeeded","result":{"mode":"real","posts_seen":0,"accepted":0}})");
  expect(none.problem && has(none, "no posts"), "zero posts");
  auto filtered = view(
      R"({"state":"succeeded","result":{"mode":"real","posts_seen":4,"accepted":0,"skipped":4,
         "skip_reasons":{"banned_tag_hits":1,"job: not a still image":3}}})");
  expect(filtered.problem && has(filtered, "banned-tag filter: 1") &&
             has(filtered, "not a still image: 3"),
         "all skipped names the reasons");
  auto already = view(
      R"({"state":"succeeded","result":{"mode":"real","posts_seen":3,"accepted":0,"skipped":3,
         "skip_reasons":{"job: already archived":3},"target":"/example/out"}})");
  expect(already.terminal && !already.problem && has(already, "already saved in /example/out"),
         "a re-run with nothing new is not an error");
  auto partly = view(
      R"({"state":"succeeded","result":{"mode":"real","posts_seen":3,"accepted":0,"skipped":3,
         "skip_reasons":{"job: already archived":2,"banned_tag_hits":1}}})");
  expect(partly.problem && has(partly, "banned-tag filter: 1"),
         "already-saved posts mixed with filtered ones keep the reasons");
  auto dry_done = view(
      R"({"state":"succeeded","result":{"mode":"dry-run","posts_seen":5,"accepted":4,"skipped":1}})");
  expect(!dry_done.problem && has(dry_done, "4 of 5") && has(dry_done, "Nothing was downloaded"),
         "dry run summary");
  auto real_done = view(
      R"({"state":"succeeded","result":{"mode":"real","posts_seen":3,"accepted":2,"skipped":1,
         "downloaded":2,"target":"/example/out"}})");
  expect(!real_done.problem && has(real_done, "2 files saved to /example/out"), "real summary");

  // session role
  Value session;
  expect(rp::dashboard::json_lite::parse(R"({"role": "partner"})", session), "parse session");
  expect(parse_session_role(session) == DashboardRole::Partner, "partner role");
  expect(parse_session_role(session, DashboardRole::Overseer) == DashboardRole::Partner, "partner kept");
  Value overseer_session;
  expect(rp::dashboard::json_lite::parse(R"({"role": "overseer"})", overseer_session),
         "parse overseer session");
  expect(parse_session_role(overseer_session) == DashboardRole::Overseer, "overseer role");
  Value health_overseer;
  expect(rp::dashboard::json_lite::parse(
             R"({"session":{"account":{"name":"local","role":"overseer"}}})", health_overseer),
         "parse health overseer");
  expect(parse_session_role(health_overseer) == DashboardRole::Overseer, "health overseer role");
  Value health_partner;
  expect(rp::dashboard::json_lite::parse(
             R"({"session":{"account":{"name":"pat","role":"partner"}}})", health_partner),
         "parse health partner");
  expect(parse_session_role(health_partner) == DashboardRole::Partner, "health partner role");
  Value empty_session;
  expect(rp::dashboard::json_lite::parse("{}", empty_session), "parse empty session");
  expect(parse_session_role(empty_session) == DashboardRole::Partner, "default partner");

  // Locked chips (#59): permanent badges and locked flags cannot be removed,
  // even when a payload sets removable=true. Partners are read-only.
  using rp::dashboard::query_chips::ChipView;
  namespace chips = rp::dashboard::query_chips;
  auto make = [](const char* tag, const char* badge, bool locked, bool removable) {
    ChipView chip;
    chip.tag = tag;
    chip.badge = badge;
    chip.locked = locked;
    chip.removable = removable;
    chip.reason = "hover reason";
    return chip;
  };
  const ChipView age = make("age-rule", "age", false, true);
  const ChipView style = make("style-rule", "style-artist", true, false);
  const ChipView cast = make("cast-rule", "character", false, false);
  const ChipView locked_job = make("held-rule", "job", true, true);
  const ChipView job = make("job-rule", "job", false, true);
  expect(chips::chip_is_permanent(age) && !chips::chip_remove_allowed(age, false),
         "age badge sticks despite removable flag");
  expect(chips::chip_is_permanent(style) && !chips::chip_remove_allowed(style, false),
         "style-artist badge sticks");
  expect(chips::chip_is_permanent(cast) && !chips::chip_remove_allowed(cast, false),
         "character badge sticks");
  expect(chips::chip_is_permanent(locked_job) && !chips::chip_remove_allowed(locked_job, false),
         "locked job chip sticks");
  expect(!chips::chip_is_permanent(job) && chips::chip_remove_allowed(job, false),
         "overseer can remove a job chip");
  expect(!chips::chip_remove_allowed(job, true), "partner cannot remove a job chip");

  std::vector<ChipView> preview = {job, age, style, cast, locked_job};
  std::vector<std::string> local = {"job-rule", "local-rule"};
  const auto merged = chips::merge_exclude_chips(preview, local);
  expect(merged.size() == 6, "merge count");
  expect(merged[0].tag == "age-rule" && merged[1].tag == "style-rule" &&
             merged[2].tag == "cast-rule" && merged[3].tag == "held-rule",
         "permanent chips stay first");
  expect(merged[4].tag == "job-rule" && merged[4].removable, "preview job chip follows");
  expect(merged[5].tag == "local-rule" && merged[5].badge == "job", "local exclude appended once");

  std::vector<std::string> exclude_tags = {"job-rule", "age-rule"};
  expect(!chips::try_remove_transient(exclude_tags, age, false), "refuse age removal");
  expect(exclude_tags.size() == 2 && exclude_tags[1] == "age-rule", "age tag unchanged");
  expect(!chips::try_remove_transient(exclude_tags, job, true), "partner removal refused");
  expect(exclude_tags.size() == 2, "partner left the list");
  expect(chips::try_remove_transient(exclude_tags, job, false), "overseer removal");
  expect(exclude_tags.size() == 1 && exclude_tags[0] == "age-rule", "only the job tag dropped");
  expect(!chips::try_remove_transient(exclude_tags, job, false), "missing tag is a no-op");

  ChipView blank;
  blank.badge = "job";
  blank.removable = true;
  expect(chips::merge_exclude_chips({blank}, {}).empty(), "empty tag is dropped");

  // #59 desk readouts. A non-positive interval and a pass rate outside 0..1
  // stay unknown instead of printing a nonsense budget or percent.
  namespace desk = rp::dashboard::query_desk;
  const auto sources = desk::source_status_from_json(
      R"({"sources":{"danbooru":{"interval_s":1,"paid_tier":false,"paid_tier_notes":"free tier"},
          "gelbooru":{"interval_s":0.5,"rate":"ignored when interval is set","paid_tier":true},
          "pixiv":{"rate":"conservative, 1 request/s","paid_tier":false},
          "bad":{"interval_s":0,"paid_tier":"yes"}}})",
      "danbooru");
  expect(sources.rate_known &&
             sources.rate_line == "Rate budget: 1 request at a time, at least 1 s apart",
         "integer interval rate budget");
  expect(!sources.paid_enabled && sources.paid_line == "Paid tier: off" &&
             sources.paid_notes == "free tier",
         "paid tier off keeps the note");
  const auto half = desk::source_status_from_json(
      R"({"sources":{"gelbooru":{"interval_s":0.5,"paid_tier":true}}})", "gelbooru");
  expect(half.rate_line == "Rate budget: 1 request at a time, at least 0.5 s apart",
         "half-second interval");
  expect(half.paid_enabled && half.paid_line == "Paid tier: on", "paid tier on");
  const auto noted = desk::source_status_from_json(
      R"({"sources":{"pixiv":{"rate":"conservative, 1 request/s"}}})", "pixiv");
  expect(noted.rate_line == "Rate budget: conservative, 1 request/s" && !noted.paid_known,
         "rate note used when interval is absent");
  const auto bad = desk::source_status_from_json(
      R"({"sources":{"bad":{"interval_s":0,"paid_tier":"yes"}}})", "bad");
  expect(!bad.rate_known && bad.rate_line == "Rate budget: unknown", "non-positive interval rejected");
  expect(!bad.paid_known && bad.paid_line == "Paid tier: unknown", "non-bool paid tier rejected");
  const auto missing = desk::source_status_from_json(R"({"sources":{}})", "danbooru");
  expect(!missing.rate_known && !missing.paid_known, "missing source stays unknown");

  const auto metrics = desk::preview_metrics_from_json(
      R"({"stats":{"filter_pass_rate":0.8},"character_hits":[{"tag":"cast-a","count":4},
         {"tag":"","count":3},{"tag":"cast-b","count":-1},{"tag":"cast-c","count":0}],
         "samples":[{"image_id":"img1","sha256_prefix":"abcd"},{"image_id":""},
                    {"image_id":"img2","sha256_prefix":""}]})");
  expect(metrics.pass_known && metrics.pass_line == "Pass rate: 80%", "pass rate percent");
  expect(metrics.character_line == "Character hits: cast-a 4, cast-c 0",
         "character hits drop empty and negative rows");
  expect(metrics.samples_line == "Preview samples: img1 abcd, img2", "preview samples");
  const auto wild = desk::preview_metrics_from_json(R"({"filter_pass_rate":1.5})");
  expect(!wild.pass_known && wild.pass_line == "Pass rate: —", "pass rate above 1 rejected");
  const auto full = desk::preview_metrics_from_json(R"({"filter_pass_rate":1})");
  expect(full.pass_line == "Pass rate: 100%", "pass rate 100");
  const auto zero = desk::preview_metrics_from_json(R"({"filter_pass_rate":0})");
  expect(zero.pass_line == "Pass rate: 0%", "pass rate 0");

  const auto counted = desk::count_character_hits(
      {"cast-a", "cast-b"}, {{"cast-a", "cast-a", "other"}, {"cast-b"}, {}});
  expect(counted.size() == 2 && counted[0].count == 1 && counted[1].count == 1,
         "a repeated tag on one image is one hit");

  std::string many = R"({"samples":[)";
  for (int i = 0; i < 10; ++i) {
    if (i) many += ",";
    many += "{\"image_id\":\"s" + std::to_string(i) + "\"}";
  }
  many += "]}";
  expect(desk::preview_metrics_from_json(many).samples_line.find("s7") != std::string::npos &&
             desk::preview_metrics_from_json(many).samples_line.find("s8") == std::string::npos,
         "preview samples cap at 8");

  const auto down = desk::graph_neighbourhood_from_json(R"({"ready":false,"edges":[]})");
  expect(!down.ready && down.line == "Graph neighbourhood: not ready", "graph not ready");
  const auto junk = desk::graph_neighbourhood_from_json("not json");
  expect(!junk.ready && junk.line == "Graph neighbourhood: not ready", "graph junk stays not ready");
  const auto empty_graph = desk::graph_neighbourhood_from_json(
      R"({"ready":true,"root_id":"img1","edges":[{"rel":"","dst_id":"x"},{"dst_id":"y"}]})");
  expect(empty_graph.ready && empty_graph.edges.empty() &&
             empty_graph.line == "Graph neighbourhood: none",
         "ready graph with no usable edges");
  const auto linked = desk::graph_neighbourhood_from_json(
      R"({"ready":true,"root_id":"img1","edges":[
           {"rel":"same_post","dst_type":"image","dst_id":"img2"},
           {"rel":"tag","dst_id":"cast-a"}]})");
  expect(linked.ready && linked.root_id == "img1" && linked.edges.size() == 2 &&
             linked.line == "Graph neighbourhood: same_post image:img2, tag node:cast-a",
         "graph edges render");

  // The worker reports which ratings a crawl could keep; every outcome shows them.
  {
    using rp::dashboard::crawl::describe_job;
    const auto view = [](const std::string& result) {
      rp::dashboard::json_lite::Value job;
      expect(rp::dashboard::json_lite::parse(
                 std::string(R"({"state":"succeeded","result":)") + result + "}", job),
             "ratings fixture parses");
      return describe_job(job).text;
    };
    const auto ends_with = [](const std::string& text, const std::string& tail) {
      return text.size() >= tail.size() &&
             text.compare(text.size() - tail.size(), tail.size(), tail) == 0;
    };
    const std::string safe = " Ratings used: general, sensitive.";
    expect(ends_with(view(R"({"mode":"real","posts_seen":4,"accepted":2,"skipped":2,"downloaded":2,
                             "target":"/out","ratings":["g","s"]})"), safe),
           "finished crawl names its ratings");
    expect(ends_with(view(R"({"mode":"dry-run","posts_seen":4,"accepted":2,"skipped":2,
                             "ratings":["g","s"]})"), safe),
           "dry run names its ratings");
    expect(ends_with(view(R"({"mode":"real","posts_seen":4,"accepted":0,"skipped":4,
                             "ratings":["g","s"]})"), safe),
           "a crawl with every post skipped names its ratings");
    expect(ends_with(view(R"({"mode":"real","posts_seen":2,"accepted":0,"skipped":2,
                             "skip_reasons":{"job: already archived":2},"ratings":["g","s"]})"), safe),
           "a crawl with nothing new names its ratings");
    expect(ends_with(view(R"({"mode":"real","posts_seen":0,"ratings":["g","s"]})"), safe),
           "a crawl that found no posts names its ratings");
    expect(ends_with(view(R"({"mode":"dry-run","posts_seen":1,"accepted":1,"ratings":["e"]})"),
                     " Ratings used: explicit."),
           "a chosen rating is shown as chosen");
    expect(ends_with(view(R"({"mode":"dry-run","posts_seen":1,"accepted":1,"ratings":["q","e"]})"),
                     " Ratings used: questionable, explicit."),
           "several ratings are listed");
    expect(ends_with(view(R"({"mode":"dry-run","posts_seen":1,"accepted":0,"skipped":1,"ratings":[]})"),
                     " Ratings used: none."),
           "an empty rating set is said outright");
    expect(view(R"({"mode":"dry-run","posts_seen":1,"accepted":1})").find("Ratings") ==
               std::string::npos,
           "a worker that reports no ratings gets no ratings line");
  }

  std::cout << "crawl_core_test OK\n";
  return 0;
}
