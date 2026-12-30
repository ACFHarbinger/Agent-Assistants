// Qt-free ctest for the Stage Cursor core (#556).

#include <cmath>
#include <cstdlib>
#include <iostream>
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

  RunCursorStore store;
  store.open_view("run-a", "left");
  store.open_view("run-a", "right");
  store.open_view("run-b", "left");
  store.move("run-a", 140.0);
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
  expect(overlay_mode(manifest.stages[0].coords, manifest.stages[1].coords) == "overlay",
         "parsed stages overlay");

  std::cout << "stage_cursor_core_test OK\n";
  return 0;
}
