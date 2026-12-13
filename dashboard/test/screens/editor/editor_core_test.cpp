// Qt-free ctest for the Editor screen core (#230).

#include <cstdlib>
#include <iostream>
#include <string>

#include "screens/editor/editor_model.hpp"
#include "core/json/json_lite.hpp"

using namespace rp::dashboard::editor;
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
  Value root;
  expect(rp::dashboard::json_lite::parse(R"({"jobs": [
    {"id": "aaaa1111bbbb2222cccc3333dddd4444", "workflow": "card_art", "asset_id": "c1", "has_image": true},
    {"id": "eeee", "workflow": "other", "has_image": false}
  ]})", root), "jobs parse");
  std::vector<Job> jobs;
  expect(parse_jobs(root, jobs) && jobs.size() == 2, "parse jobs");
  const auto editable = editable_jobs(jobs);
  expect(editable.size() == 1 && editable[0].asset_id == "c1", "editable filter");

  expect(rp::dashboard::json_lite::parse(R"({"sets": [{"id": "s1", "name": "charlotte"}]})", root), "sets parse");
  std::vector<ArtSet> sets;
  expect(parse_sets(root, sets) && sets[0].name == "charlotte", "parse sets");

  expect(rp::dashboard::json_lite::parse(R"({"id": "s1", "name": "charlotte", "images": [
    {"name": "a.png", "bucket": "inbox", "width": 1024, "height": 1024}
  ]})", root), "set parse");
  ArtSetDetail d;
  expect(parse_set_detail(root, d) && d.images.size() == 1 && d.images[0].width == 1024, "set detail");

  // edit payload: full crop + rotate
  const Value p1 = build_edit_payload("10", "20", "300", "200", "90");
  expect(p1.int_or("x") == 10 && p1.int_or("w") == 300 && p1.int_or("rotate") == 90, "full payload");
  // empty crop fields -> no crop keys; empty rotate -> no rotate key
  const Value p2 = build_edit_payload("", "", "", "", "");
  expect(rp::dashboard::json_lite::dump(p2) == "{}", "empty payload");
  const Value p3 = build_edit_payload("", "", "300", "200", "");
  expect(p3.find("x") && p3.find("w") && p3.find("rotate") == nullptr, "crop without rotate");

  // aspect presets: 16:9 on 1024x1024 -> 1024x576 centered y=224
  const Crop c = aspect_preset(1024, 1024, 16, 9);
  expect(c.w == 1024 && c.h == 576 && c.x == 0 && c.y == 224, "16:9 preset");
  const Crop tall = aspect_preset(1024, 1024, 9, 16);
  expect(tall.w == 576 && tall.h == 1024 && tall.x == 224 && tall.y == 0, "9:16 preset");

  expect(job_image_path("abc") == "/jobs/abc/image", "job image path");
  expect(set_image_path("s1", "a b.png", "in box") == "/sets/s1/image?name=a%20b.png&bucket=in%20box",
         "set image path");

  const auto links = wikilink_targets("See [[Simplex]] and [[Lecture#^slug]]");
  expect(links.size() == 2 && links[0] == "Simplex" && links[1] == "Lecture", "wikilink targets");
  const auto ranges = wikilink_ranges("[[Lecture#^slug]]");
  expect(ranges.size() == 1 && ranges[0].anchor == "slug", "wikilink block anchor");
  const auto math = math_spans("cost $5 and $x^2$ then $$a+b$$");
  expect(math.size() == 2 && math[0].kind == "inline" && math[1].kind == "display", "math spans");
  expect(math_preview_html("$x$").find("katex-math") != std::string::npos, "math preview html");
  const auto tags = hashtag_ranges("[[#not a tag]] #Real");
  expect(tags.size() == 1 && tags[0].tag == "Real", "hashtags skip wikilinks");

  VaultNote a{"1", "Simplex", "Simplex.md", "the method", {}, {}, ""};
  VaultNote b{"2", "Lecture", "Lecture.md", "See [[Simplex]]", {}, {"Simplex"}, ""};
  const auto backs = backlinks_for({a, b}, "Simplex");
  expect(backs.size() == 1 && backs[0].id == "2", "backlinks from link list");

  Value note_json;
  expect(rp::dashboard::json_lite::parse(
             R"({"id":"n1","title":"T","path":"T.md","body":"hi","links":["X"],"sha256":"ab"})",
             note_json),
         "note json");
  VaultNote parsed;
  expect(parse_vault_note(note_json, parsed) && parsed.title == "T" && parsed.links.size() == 1,
         "parse vault note");
  const Value create = build_note_create_payload("T", "body", "ml");
  expect(create.string_or("title") == "T" && create.string_or("directory") == "ml", "create payload");
  expect(vault_note_path("n1") == "/ca/vault/notes/n1", "note path");
  expect(vault_backlinks_path("n1") == "/ca/vault/notes/n1/backlinks", "backlinks path");

  std::cout << "editor_core_test OK\n";
  return 0;
}
