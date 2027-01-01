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
  const std::string preview = math_preview_html("$x$");
  expect(preview.find("katex-math") != std::string::npos &&
             preview.find("data-tex=\"x\"") != std::string::npos &&
             preview.find("<i>x</i>") != std::string::npos,
         "math preview html");
  expect(render_tex_math("\\alpha + \\Omega").find("\xce\xb1") != std::string::npos &&
             render_tex_math("\\alpha + \\Omega").find("\xce\xa9") != std::string::npos,
         "greek symbols");
  const std::string scripts = render_tex_math("x_i^2 + e^{-\\lambda t}");
  expect(scripts.find("<sub><i>i</i></sub>") != std::string::npos &&
             scripts.find("<sup>2</sup>") != std::string::npos &&
             scripts.find("\xce\xbb") != std::string::npos,
         "subscripts and superscripts");
  const std::string inline_frac = render_tex_math("\\frac{a+b}{c}", false);
  expect(inline_frac.find("\xe2\x81\x84") != std::string::npos, "inline fraction slash");
  const std::string display_frac = render_tex_math("\\frac{a+b}{c}", true);
  expect(display_frac.find("<table>") != std::string::npos &&
             display_frac.find("<u>") != std::string::npos,
         "display fraction table");
  const std::string sqrt_html = render_tex_math("\\sqrt[3]{x}");
  expect(sqrt_html.find("<sup>3</sup>") != std::string::npos &&
             sqrt_html.find("\xe2\x88\x9a") != std::string::npos,
         "nth root");
  expect(render_tex_math("\\mathbb{R}").find("\xe2\x84\x9d") != std::string::npos, "blackboard bold R");
  expect(render_tex_math("\\hat{\\theta}").find("\xcc\x82") != std::string::npos, "combining hat accent");
  const std::string matrix = render_tex_math("\\begin{pmatrix} a & b \\\\ c & d \\end{pmatrix}", true);
  expect(matrix.find("<table>") != std::string::npos && matrix.front() == '(' && matrix.back() == ')',
         "pmatrix table");
  expect(render_tex_math("\\text{subject to}").find("subject to") != std::string::npos, "text span");
  expect(render_tex_math("\\tan(x)").find("<span>tan</span>") != std::string::npos, "operator tan");
  const std::string escaped = math_preview_html("$<script>$");
  expect(escaped.find("<script>") == std::string::npos && escaped.find("&lt;script&gt;") != std::string::npos,
         "html escaped in math");
  const std::string wiki_html = math_preview_html("See [[Simplex|the method]]");
  expect(wiki_html.find("<a href=\"wikilink:Simplex\">the method</a>") != std::string::npos,
         "wikilink anchor in preview");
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
