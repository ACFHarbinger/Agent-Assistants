// Unit tests for the Dataset core (dataset_model.cpp). Uses a fixture payload
// shaped like catalog.db.Catalog.stats output (see dashboard/src/catalogTypes.ts).
#include "screens/dataset/dataset_aids.hpp"
#include "screens/dataset/dataset_model.hpp"

#include <filesystem>
#include <iostream>
#include <string>

namespace {

int failures = 0;

void expect(bool condition, const std::string& name) {
  if (!condition) {
    std::cerr << "FAIL: " << name << "\n";
    failures++;
  }
}

const char* kFixture =
    "{\"route\":\"/catalog/stats\",\"dataset\":null,\"images\":1280,"
    "\"by_review_state\":{\"kept\":900,\"quarantine\":30,\"rejected\":350},"
    "\"by_content_tier\":{\"T0\":700,\"T1\":400,\"T2\":180},"
    "\"by_source_site\":{\"danbooru\":1000,\"gelbooru\":280},"
    "\"by_site_rating\":{\"s\":900,\"q\":380},"
    "\"by_media_type\":{\"png\":1280},"
    "\"tag_histogram\":[{\"tag\":\"1girl\",\"count\":900},{\"tag\":\"solo\",\"count\":450}],"
    "\"missing_captions\":12,\"near_dup_clusters\":7,"
    "\"widths\":{\"min\":512,\"max\":1536},"
    "\"aesthetic_waifu_v3\":{\"min\":0.1,\"max\":0.9,\"mean\":0.55},"
    "\"aesthetic_v25\":null,"
    "\"filter_pass_rate\":0.935,"
    "\"blocking_tags\":[{\"tag\":\"bad\",\"count\":40}],"
    "\"allowlist_as_blocker\":[],"
    "\"skip_log_by_rule\":{\"banned\":40,\"small\":10},"
    "\"list_version\":\"3\"}";

}  // namespace

int main() {
  using namespace rp::dashboard::dataset;

  // Full parse.
  CatalogStats stats;
  expect(catalog_stats_from_json(kFixture, stats), "fixture parses");
  expect(stats.route == "/catalog/stats", "route");
  expect(!stats.dataset.has_value(), "dataset null");
  expect(stats.images == 1280, "images");
  expect(stats.by_review_state.at("kept") == 900 && stats.by_review_state.at("rejected") == 350,
         "review states");
  expect(stats.by_content_tier.at("T2") == 180, "tiers");
  expect(stats.by_source_site.at("danbooru") == 1000, "sources");
  expect(stats.by_site_rating.at("q") == 380, "site ratings");
  expect(stats.by_media_type.at("png") == 1280, "media types");
  expect(stats.tag_histogram.size() == 2 && stats.tag_histogram[0].tag == "1girl" &&
             stats.tag_histogram[0].count == 900,
         "tag histogram");
  expect(stats.missing_captions == 12 && stats.near_dup_clusters == 7, "quality numbers");
  expect(stats.widths.has_value() && stats.widths->first == 512 && stats.widths->second == 1536,
         "widths");
  expect(stats.aesthetic_waifu_v3.has_value() && stats.aesthetic_waifu_v3->mean == 0.55, "waifu summary");
  expect(!stats.aesthetic_v25.has_value(), "null aes summary");
  expect(stats.filter_pass_rate == 0.935, "pass rate");
  expect(stats.blocking_tags.size() == 1 && stats.blocking_tags[0].tag == "bad", "blocking tags");
  expect(stats.allowlist_as_blocker.empty(), "allowlist defect empty");
  expect(stats.skip_log_by_rule.at("banned") == 40, "skip log");
  expect(stats.list_version == "3", "list version");

  // Garbage rejected.
  CatalogStats junk;
  expect(!catalog_stats_from_json("not json", junk), "garbage rejected");
  expect(!catalog_stats_from_json("[1,2]", junk), "non-object rejected");

  // Alarm derivations.
  expect(pass_rate_alarm() == 0.9, "alarm threshold");
  expect(!pass_rate_below_alarm(0.935), "healthy pass rate");
  expect(pass_rate_below_alarm(0.899), "alarming pass rate");
  expect(!has_allowlist_defect(stats), "no defect");
  stats.allowlist_as_blocker.push_back("trusted_tag");
  expect(has_allowlist_defect(stats), "defect flagged");

  // Sorted counts: by value desc, stable on ties.
  {
    std::map<std::string, long long> rows = {{"b", 2}, {"a", 5}, {"c", 2}, {"d", 9}};
    auto sorted = sorted_counts(rows);
    expect(sorted.size() == 4 && sorted[0].first == "d" && sorted[0].second == 9, "sort head");
    expect(sorted[1].first == "a", "sort second");
    expect(sorted[2].first == "b" && sorted[3].first == "c", "tie keeps key order");
  }

  // Display formatting.
  expect(scope_label(stats) == "Catalog" && scope_meta(stats) == "all rows", "scope catalog");
  stats.dataset = "uuid-1";
  expect(scope_label(stats) == "Version" && scope_meta(stats) == "uuid-1", "scope version");
  expect(pass_rate_percent(0.935) == "93.50%", "pass rate percent");
  expect(fixed2(0.1) == "0.10" && fixed2(0.555) == "0.56", "fixed2 rounding");

  // URLs.
  expect(catalog_stats_url(std::nullopt) == "/catalog/stats", "stats url");
  expect(catalog_stats_url("") == "/catalog/stats", "stats url empty dataset");
  expect(catalog_stats_url("a b") == "/catalog/stats?dataset=a%20b", "stats url encodes");

  // M-UX-30: cards match server warnings exactly.
  {
    const char* body =
        "{\"warnings\":["
        "{\"image\":\"a.png\",\"bucket\":\"inbox\",\"code\":\"missing_caption\",\"message\":\"caption is empty\"},"
        "{\"image\":\"b.png\",\"bucket\":\"kept\",\"code\":\"duplicate\",\"message\":\"same pixels as a.png\"},"
        "{\"image\":\"\",\"bucket\":\"inbox\",\"code\":\"soft\",\"message\":\"no image named\"}"
        "]}";
    const auto warnings = warnings_from_json(body);
    const auto cards = finding_cards(warnings);
    expect(warnings.size() == 3 && cards.size() == 3, "one card per warning");
    expect(cards[0].warning.image == "a.png" && cards[0].warning.code == "missing_caption" &&
               cards[0].warning.message == "caption is empty" && cards[0].warning.bucket == "inbox",
           "card 0 matches warning 0");
    expect(cards[1].warning.image == "b.png" && cards[1].warning.code == "duplicate",
           "card 1 matches warning 1");
    expect(cards[0].action == "select" && cards[0].select_images.size() == 1 &&
               cards[0].select_images[0] == "a.png",
           "named image gets select");
    expect(cards[2].action.empty() && cards[2].select_images.empty(),
           "no button when no image to select");
    expect(set_warnings_url("demo") == "/sets/demo/warnings", "warnings url");
  }

  // Verdict loop, citation, structural hint, weekly review-time sum.
  {
    const auto tmp = std::filesystem::temp_directory_path() / "rp-dataset-aids-core";
    std::filesystem::remove_all(tmp);
    std::filesystem::create_directories(tmp);
    const std::string root = tmp.string();

    VerdictRecord first;
    first.id = "v1";
    first.change = {"demo", "caption", "old", "new", "clearer"};
    first.verdict = EditVerdict::Same;
    first.recorded_at = "2026-12-30T10:00:00Z";
    expect(append_verdict(root, first), "append first verdict");

    VerdictRecord second = first;
    second.id = "v2";
    second.recorded_at = "2026-12-30T10:05:00Z";
    expect(append_verdict(root, second), "append second same");

    const auto history = load_verdicts(root);
    expect(history.size() == 2, "two verdicts stored");
    expect(history[0].verdict == EditVerdict::Same && history[1].change.field == "caption",
           "verdict history readable");
    const auto hint = structural_suggestion(history, "caption");
    expect(hint.has_value() && hint->find("structural change") != std::string::npos,
           "repeated Same suggests structural change");
    const std::string citation = verdict_history_citation(history);
    expect(citation.find("caption=Same") != std::string::npos, "citation names verdicts");
    const std::string row = journal_row_citing_history("mux30-1", history);
    expect(row.find(citation) != std::string::npos, "journal row cites history");

    ReviewSpan span_a{"a.png", "2026-12-28T10:00:00Z", "2026-12-28T10:00:05Z", 5000};
    ReviewSpan span_b{"a.png", "2026-12-30T11:00:00Z", "2026-12-30T11:00:02Z", 2000};
    ReviewSpan span_old{"a.png", "2026-12-01T11:00:00Z", "2026-12-01T11:00:09Z", 9000};
    ReviewSpan span_c{"b.png", "2026-12-29T09:00:00Z", "2026-12-29T09:00:01Z", 1000};
    expect(append_review_span(root, span_a) && append_review_span(root, span_b) &&
               append_review_span(root, span_old) && append_review_span(root, span_c),
           "append review spans");
    const auto sums = sum_review_ms_for_week(load_review_spans(root), "2026-12-30");
    expect(sums.at("a.png") == 7000, "week sum for a.png");
    expect(sums.at("b.png") == 1000, "week sum for b.png");
    expect(sums.find("missing") == sums.end(), "unknown asset absent");

    PassiveReviewTimer timer;
    timer.start("demo", "2026-12-30T12:00:00Z");
    const auto stopped = timer.stop("2026-12-30T12:00:03Z", 3000);
    expect(stopped.has_value() && stopped->duration_ms == 3000 && stopped->asset == "demo",
           "passive timer records span");
    expect(!timer.running(), "timer stops");

    std::filesystem::remove_all(tmp);
  }

  if (failures > 0) {
    std::cerr << failures << " dataset core test(s) failed\n";
    return 1;
  }
  std::cout << "dataset core tests passed\n";
  return 0;
}
