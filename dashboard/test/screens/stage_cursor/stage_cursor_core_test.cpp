// Qt-free ctest for the Stage Cursor core (#556).

#include <cmath>
#include <cstdlib>
#include <iostream>
#include <limits>
#include <string>

#include "core/json/json_lite.hpp"
#include "screens/stage_cursor/stage_cursor_model.hpp"

using namespace rp::dashboard::stage_cursor;
using rp::dashboard::json_lite::Value;

namespace {

void expect(bool cond, const char* msg) {
  if (!cond) {
    std::cerr << "FAIL: " << msg << "\n";
    std::exit(1);
  }
}

CoordinateRecord aligned() {
  CoordinateRecord c;
  c.width = 256;
  c.height = 256;
  c.convention = "edge";
  c.crop_x = 100.0;
  c.crop_y = 40.0;
  c.crop_w = 80.0;
  c.crop_h = 80.0;
  c.scale = 0.5;
  c.pad_left = 3;
  c.pad_top = 1;
  c.pad_right = 7;
  c.pad_bottom = 5;
  c.has_transform = true;
  return c;
}

}  // namespace

int main() {
  const AlignmentResult fixture = check_codex_fixture();
  expect(fixture.ok, "codex alignment fixture");

  const AlignmentResult ok = alignment_test(aligned());
  expect(ok.ok, "aligned crop/scale/pad");
  expect(ok.max_error_px <= 1.0, "within one source pixel");

  CoordinateRecord missing = aligned();
  missing.has_transform = false;
  missing.scale.reset();
  expect(!alignment_test(missing).ok, "missing transform fails");
  expect(overlay_mode(aligned(), aligned()) == "overlay", "overlay when both align");
  expect(overlay_mode(aligned(), missing) == "separate", "separate when alignment fails");
  auto a = aligned();
  auto b = aligned();
  a.parent_hash = "source-a";
  expect(overlay_mode(a, b) == "separate", "only one known parent hash");
  b.parent_hash = "source-b";
  expect(overlay_mode(a, b) == "separate", "different parents");
  b.parent_hash = a.parent_hash;
  expect(overlay_mode(a, b) == "overlay", "same parent and geometry");
  b.convention = "pixel_center";
  expect(alignment_test(b).ok && overlay_mode(a, b) == "separate", "different conventions");
  b.convention = "unknown";
  expect(!alignment_test(b).ok, "unknown convention");
  b = a;
  b.pad_bottom++;
  expect(overlay_mode(a, b) == "separate", "different padding");
  const double nan = std::numeric_limits<double>::quiet_NaN();
  const double inf = std::numeric_limits<double>::infinity();
  for (const double scale : {0.0, -1.0, nan, inf, 1e308}) {
    b = a;
    b.scale = scale;
    expect(!alignment_test(b).ok, "invalid or overflowing scale");
  }
  for (const char* fields : {R"("crop_x":"oops")", R"("crop_w":0)", R"("crop_h":-1)",
                             R"("crop":[0,0,false,10])", R"("padding":[0,1,2])",
                             R"("pad_left":-1)", R"("pad_top":0.5)", R"("pad_right":4294967296)",
                             R"("has_transform":"false")"}) {
    Value coords;
    const std::string raw = std::string(R"({"width":32,"height":32,"scale":1,)") + fields + "}";
    expect(rp::dashboard::json_lite::parse(raw, coords), "parse malformed coordinate record");
    expect(!alignment_test(parse_coords(coords)).ok, "invalid field disables transform");
  }

  StageRow cached;
  cached.cached = true;
  cached.start_ms = 0.0;
  cached.end_ms = 0.0;
  const TimingMark cached_mark = mark_timing(cached, {0.0, 100.0, 200.0});
  expect(cached_mark.mark == "cached", "cached node marked cached");
  expect(!cached_mark.duration_ms.has_value(), "cached node has no duration");

  StageRow short_node;
  short_node.start_ms = 120.0;
  short_node.end_ms = 160.0;
  const TimingMark unsampled = mark_timing(short_node, {0.0, 100.0, 200.0});
  expect(unsampled.mark == "timed", "short node is timed");
  expect(unsampled.duration_ms.has_value() && std::abs(*unsampled.duration_ms - 40.0) < 1e-9,
         "duration 40 ms");
  expect(unsampled.sample_count == 0, "no sample in 120-160");
  expect(unsampled.sample_mark == "unsampled", "unsampled mark");
  for (const double invalid : {-1.0, 170.0, inf, nan}) {
    short_node.start_ms = invalid;
    const auto mark = mark_timing(short_node, {140.0});
    expect(mark.mark == "incomplete" && !mark.duration_ms && mark.sample_mark.empty(),
           "invalid or reversed interval has no sample evidence");
  }

  RunCursorStore store;
  store.open_view("run-a", "left");
  store.open_view("run-a", "right");
  store.open_view("run-b", "left");
  store.move("run-a", 140.0);
  store.move("run-a", nan);
  store.move("run-a", -1.0);
  expect(store.view_times("run-a")["left"] == 140.0, "left view follows cursor");
  expect(store.view_times("run-a")["right"] == 140.0, "right view follows cursor");
  expect(store.cursor("run-b") == 0.0, "other run cursor stays put");

  const std::string body = R"({
    "schema": "rp-stage-manifest@1",
    "run_id": "r1",
    "pipeline": "stitch",
    "stages": [
      {"stage_id": "a", "coords": {"width": 256, "height": 256, "crop_x": 100, "crop_y": 40,
        "crop_w": 80, "crop_h": 80, "scale": 0.5, "pad_left": 3, "pad_top": 1,
        "pad_right": 7, "pad_bottom": 5}},
      {"stage_id": "b", "cached": true, "coords": {"width": 256, "height": 256, "scale": 1.0}}
    ]
  })";
  Value root;
  expect(rp::dashboard::json_lite::parse(body, root), "parse manifest json");
  StageManifest manifest;
  expect(parse_manifest(root, manifest), "parse manifest");
  expect(manifest.pipeline == "stitch", "pipeline stitch");
  expect(manifest.stages.size() == 2, "two stages");
  expect(manifest.stages[1].cached, "second stage cached");
  expect(overlay_mode(manifest.stages[0].coords, manifest.stages[1].coords) == "separate",
         "a scaled crop and an identity grid cannot be blended directly");

  const std::string live = R"({
    "schema": "rp-stage-manifest@1",
    "run_id": "live_run",
    "pipeline": "generation",
    "samples": [{"t_ms": 0}, {"t_ms": 100}, {"t_ms": 200}, {"t_ms": true}, -1, "140"],
    "stages": [
      {"stage_id": "cached-node", "cached": true, "preview": "stages/a.png",
       "coords": {"width": 256, "height": 256, "scale": 1.0}},
      {"stage_id": "short-node", "preview": "stages/b.png", "start_ms": 120, "end_ms": 160,
       "coords": {"width": 256, "height": 256, "has_transform": false}}
    ]
  })";
  Value live_root;
  expect(rp::dashboard::json_lite::parse(live, live_root), "parse live manifest json");
  StageManifest live_manifest;
  expect(parse_manifest(live_root, live_manifest), "parse live manifest");
  expect(live_manifest.run_id == "live_run", "live run id");
  expect(live_manifest.stages[0].preview == "stages/a.png", "preview path kept");
  expect(live_manifest.samples.size() == 3, "samples parsed");
  expect(overlay_mode(live_manifest.stages[0].coords, live_manifest.stages[1].coords) == "separate",
         "live overlay refused when alignment fails");
  const TimingMark live_cached = mark_timing(live_manifest.stages[0], live_manifest.samples);
  expect(live_cached.mark == "cached", "live cached node stays cached");
  const TimingMark live_short = mark_timing(live_manifest.stages[1], live_manifest.samples);
  expect(live_short.sample_mark == "unsampled", "live unsampled interval stays unsampled");

  std::cout << "stage_cursor_core_test OK\n";
  return 0;
}
