// Qt-free ctest for the read-only stitch lineage core (#454).

#include <cstdlib>
#include <iostream>
#include <string>

#include "screens/stitch_lineage/stitch_lineage_model.hpp"
#include "core/json/json_lite.hpp"

using namespace rp::dashboard::stitch_lineage;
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
  const std::string body = R"({
    "notice": "Read-only stitch lineage.",
    "wrote": false,
    "output_path": "/data/stitch/hist_stitch1.png",
    "missing": {"output": false, "history": false, "lineage": false},
    "history_truncated": false,
    "history": [{"edit_id": "edit-1", "seq": 1, "kind": "disable_edge",
                 "reviewer": "reviewer-a", "reason": "drop skip edge",
                 "time": "2026-12-30T00:00:00+00:00", "status": "committed"}],
    "lineage": {"schema": "rp-stitch-lineage@1", "source_digest": "src",
                "review_state": "edited", "snapshot_id": "snap-1",
                "time_range": {"start_ms": 1000, "end_ms": 1120},
                "settings": {"engine": "asp"},
                "edit_ids": ["edit-1"],
                "frames": [{"index": 0, "path": "frame_00.png", "sha256": "f0", "t_ms": 1000}]},
    "lineage_verified": false
  })";
  Value root;
  expect(rp::dashboard::json_lite::parse(body, root), "parse body");
  Store store;
  expect(parse_store(root, store), "parse store");
  expect(!store.wrote, "readout never writes");
  expect(store.history.size() == 1 && store.history[0].kind == "disable_edge", "history");
  expect(store.has_lineage && store.lineage.review_state == "edited", "lineage");
  expect(store.lineage.frames.size() == 1 && store.lineage.frames[0].sha256 == "f0", "frame");
  expect(store.lineage.start_ms == "1000", "time range");

  const std::string missing = R"({
    "notice": "Read-only stitch lineage.",
    "wrote": false,
    "missing": {"output": true, "history": true, "lineage": true},
    "history": [],
    "lineage": null
  })";
  expect(rp::dashboard::json_lite::parse(missing, root), "parse missing");
  expect(parse_store(root, store), "parse missing store");
  expect(store.missing_output && store.missing_history && store.missing_lineage, "missing flags");
  expect(!store.has_lineage && store.history.empty(), "empty records");

  const std::string listed = R"({
    "notice": "Read-only stitch lineage.",
    "wrote": false,
    "outputs": [{"output_path": "/data/stitch/hist_stitch1.png",
                 "lineage_path": "/data/stitch/hist_stitch1_lineage.json",
                 "name": "hist_stitch1.png", "output_missing": false}]
  })";
  expect(rp::dashboard::json_lite::parse(listed, root), "parse list");
  expect(parse_store(root, store), "parse list store");
  expect(store.outputs.size() == 1 && store.outputs[0].name == "hist_stitch1.png", "outputs");
  expect(!parse_store(Value::array(), store), "reject non-object");
  std::cout << "stitch_lineage_core_test OK\n";
  return 0;
}
