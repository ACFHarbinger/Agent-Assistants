// Unit tests for the Qt-free Training core (#229).
#include <fstream>
#include <iostream>
#include <sstream>
#include <string>

#include "screens/training/training_model.hpp"

using namespace rp::dashboard::training;

namespace {
int failures = 0;
void check(bool cond, const std::string& name) {
  if (!cond) {
    std::cerr << "FAIL: " << name << "\n";
    ++failures;
  }
}
}  // namespace

int main() {
  TrainingPlan plan;
  check(parse_training_plan_json(
            R"({"output_name": "rogue_play_style_v1", "resolution": 1024, "epochs": 10,
                 "repeats": 10, "checkpoint_key": "checkpoints/xl.safetensors",
                 "checkpoint_present": true, "sd_scripts_commit": "abc123def4567890",
                 "trainer_present": true, "dataset_dir": "/data/ds", "dataset_present": false,
                 "command": "bash pipeline/src/train/lora/train_lora.sh",
                 "notes": ["a", "b"]})",
            plan),
        "parse plan");
  check(plan.output_name == "rogue_play_style_v1" && plan.resolution == 1024, "plan scalars");
  check(plan.checkpoint_present && plan.trainer_present && !plan.dataset_present, "plan flags");
  check(plan.sd_scripts_commit == "abc123def4567890", "commit string");
  check(plan.notes.size() == 2 && plan.command.find("train_lora.sh") != std::string::npos,
        "notes + command");

  std::vector<NetworkVariant> variants;
  check(parse_networks_json(
            R"({"variants": [
                 {"id": "lora", "module": "networks.lora", "available": true, "dim": 32,
                  "alpha": 16, "command": "bash x.sh", "reason": "", "note": "n"},
                 {"id": "dora", "module": "networks.dora", "available": false, "dim": 32,
                  "alpha": 16, "command": "python3 y", "reason": "no networks/dora.py", "note": ""}
               ], "disclaimer": "d"})",
            variants),
        "parse variants");
  check(variants.size() == 2 && variants[0].available && !variants[1].available, "variant flags");
  check(variants[1].reason.find("dora.py") != std::string::npos, "variant reason");

  BrowseResult browse;
  check(parse_browse_json(R"({"path": "/home/u", "directories": ["a", "b"], "images": ["c.png"]})",
                          browse),
        "parse browse");
  check(browse.directories.size() == 2 && browse.images.size() == 1, "browse lists");

  check(join_browse_path("/a/b/", "c") == "/a/b/c", "join strips trailing slash");
  check(join_browse_path("/a/b", "c") == "/a/b/c", "join plain");
  check(join_browse_path("", "c") == "/c", "join empty base");
  check(browse_url("/a b/c") == "/browse?path=%2Fa%20b%2Fc", "browse url encodes");

  check(!parse_training_plan_json("nope", plan), "reject malformed");
  check(!parse_networks_json("{\"variants\": {}}", variants), "reject non-array variants");

  // Workbench L2 run list, detail stream, and launch payload.
  std::vector<WorkbenchRunSummary> wb_runs;
  check(parse_workbench_runs_json(
            R"({"runs": [{"id": "0123456789abcdef", "kind": "train", "name": "lora_v1",
                          "status": "running", "gpu": true, "gpu_slot": 1,
                          "latest_step": 12, "checkpoint_count": 2,
                          "created_at": "2026-12-02T03:00:00Z", "error": ""}]})",
            wb_runs),
        "parse workbench runs");
  check(wb_runs.size() == 1 && wb_runs[0].kind == "train" && wb_runs[0].gpu && wb_runs[0].gpu_slot == 1,
        "workbench run summary fields");

  WorkbenchRunDetail detail;
  check(parse_workbench_run_detail_json(
            R"({"id": "0123456789abcdef", "kind": "finetune", "name": "ft_1",
                "status": "done", "gpu": true, "gpu_slot": 0, "checkpoint_count": 1,
                "next_log_seq": 2, "next_metric_seq": 1, "next_checkpoint_seq": 1,
                "logs": [{"seq": 1, "stream": "stdout", "line": "hello"}],
                "metrics": [{"seq": 1, "step": 5, "values": {"loss": 0.42}}],
                "checkpoints": [{"seq": 1, "step": 5, "path": "/tmp/step5.safetensors"}]})",
            detail),
        "parse workbench run detail");
  check(detail.logs.size() == 1 && detail.logs[0].line == "hello", "detail logs");
  check(detail.metrics.size() == 1 && detail.metrics[0].step == 5 &&
            detail.metrics[0].summary.find("loss=") != std::string::npos,
        "detail metrics");
  check(detail.checkpoints.size() == 1 && detail.checkpoints[0].path == "/tmp/step5.safetensors",
        "detail checkpoints");
  check(is_terminal_run_status("done") && is_terminal_run_status("failed") &&
            !is_terminal_run_status("running"),
        "terminal status check");

  const std::string launch_json =
      build_workbench_launch_payload("train", "lora_smoke", true, 1, true, {"task=train"});
  check(launch_json.find("\"kind\":\"train\"") != std::string::npos &&
            launch_json.find("\"gpu_slot\":1") != std::string::npos &&
            launch_json.find("\"dry_run\":true") != std::string::npos,
        "launch payload");

  const auto landmarks = landmark_epochs({9, 1, 7, 3, 3});
  check(landmarks.size() == 3 && landmarks[0] == 1 && landmarks[1] == 3 && landmarks[2] == 9,
        "first, nearest-to-median and last epochs");
  const auto two = landmark_epochs({4, 1});
  check(two.size() == 2 && two[0] == 1 && two[1] == 4, "two epochs give two rows");
  const auto one = landmark_epochs({5});
  check(one.size() == 1 && one[0] == 5, "one epoch gives one row");

  const std::string fixture_path =
      std::string(__FILE__).substr(0, std::string(__FILE__).find_last_of("/\\") + 1) +
      "checkpoint_compare_fixture.json";
  std::ifstream fixture_file(fixture_path);
  check(static_cast<bool>(fixture_file), "open compare fixture");
  std::ostringstream fixture_buf;
  fixture_buf << fixture_file.rdbuf();
  CompareFixture fixture;
  check(parse_compare_fixture_json(fixture_buf.str(), fixture), "parse compare fixture");
  check(fixture.runs.size() == 2, "fixture has two runs");
  const SampleGrid grid = build_sample_grid(fixture.runs[0], fixture.runs[1]);
  check(grid.epochs.size() == 3 && grid.epochs[0] == 1 && grid.epochs[1] == 3 && grid.epochs[2] == 9,
        "fixture grid uses first, median and last epochs");
  check(grid.matched == 17, "fixture lines up 17 pairs");
  check(grid.unmatched == 1, "fixture has one unmatched cell");
  int empty_right = 0;
  int filled_from_left = 0;
  for (const SamplePair& pair : grid.pairs) {
    if (pair.left.present && pair.right.present) {
      check(pair.left.sample.path != pair.right.sample.path, "matched pair keeps each run's path");
    }
    if (!pair.right.present) {
      ++empty_right;
      check(!pair.right.present && pair.right.sample.path.empty(), "unmatched right cell stays empty");
      if (pair.left.present && pair.right.sample.path == pair.left.sample.path) ++filled_from_left;
    }
    if (!pair.left.present) {
      check(pair.left.sample.path.empty(), "unmatched left cell stays empty");
    }
  }
  check(empty_right == 1 && filled_from_left == 0, "unmatched cell is shown empty, not filled");

  const auto steps = union_sample_steps(fixture.runs[0], fixture.runs[1]);
  check(steps.size() == 4 && steps[0] == 100 && steps[1] == 300 && steps[2] == 700 && steps[3] == 900,
        "slider steps are the union of saved sample steps");
  const SliderView shared = slider_at_step(fixture.runs[0], fixture.runs[1], 300, "run-a");
  check(shared.left.has_sample && shared.right.has_sample, "slider moves both runs to the same step");
  check(shared.left.status.find("step 300") != std::string::npos &&
            shared.right.status.find("step 300") != std::string::npos,
        "shared step is named for both runs");
  const SliderView missing = slider_at_step(fixture.runs[0], fixture.runs[1], 700, "run-a");
  check(missing.left.has_sample && !missing.right.has_sample, "one run can lack a sample at the step");
  check(missing.right.status.find("has no sample at step 700") != std::string::npos,
        "slider says a run has no sample there");
  check(missing.diff_from_base.find("no sample at step 700") != std::string::npos,
        "base-run diff reports the missing sample");

  check(fixture.has_sweep && fixture.sweep.columns.size() == 3, "sweep fixture has three children");
  check(fixture.sweep.columns[0].value == "8" && fixture.sweep.columns[1].value == "16" &&
            fixture.sweep.columns[2].value == "32",
        "sweep headers are the changed values");
  int sweep_empty = 0;
  for (const auto& row : fixture.sweep.cells) {
    for (const SampleCell& cell : row) {
      if (!cell.present) {
        ++sweep_empty;
        check(cell.sample.path.empty(), "sweep missing cell stays empty");
      }
    }
  }
  check(sweep_empty == 1, "sweep grid shows the missing cell");

  SampleRun saved, gaps;
  check(parse_sample_run_json(R"({"id":"a","name":"base","samples":[
        {"epoch":12,"step":120,"prompt":"a","seed":1,"path":"last.png"},
        {"epoch":2,"step":20,"prompt":"a","seed":1,"path":"first.png"},
        {"epoch":4,"step":40,"prompt":"a","seed":1,"path":"middle.png"}
      ]})", saved), "parse multi-digit epochs");
  check(parse_sample_run_json(R"({"id":"b","name":"a","samples":[
        {"epoch":4,"step":40,"prompt":"a","seed":1,"path":""},
        {"epoch":99,"step":990,"path":"  "},
        {"epoch":999,"step":999},
        {"epoch":4.1,"step":40.4,"path":"fraction.png"},
        {"epoch":4294967300,"step":4294967336,"path":"overflow.png"}
      ]})", gaps), "parse gaps and invalid indices");
  const auto sparse = build_sample_grid(saved, gaps);
  check(sparse.matched == 0 && sparse.unmatched == 3 && sparse.pairs.size() == 3 &&
            sparse.pairs[0].key.epoch == 2 && sparse.pairs[1].key.epoch == 4 &&
            sparse.pairs[2].key.epoch == 12 && !sparse.pairs[1].right.present,
        "only saved paths contribute landmarks, with rows in numeric epoch order");
  check(union_sample_steps(saved, gaps) == std::vector<int>({20, 40, 120}) &&
            !slider_at_step(saved, gaps, -1, "a").right.has_sample,
        "unsaved, fractional and overflowing steps never become slider positions");
  const auto exact = slider_at_step(saved, gaps, 40, "a");
  check(exact.left.has_sample && !exact.right.has_sample &&
            exact.diff_from_base.find("compare with base base") != std::string::npos,
        "exact base id wins over the second run's name");
  const auto sweep = build_sweep_grid("rank", {saved, gaps}, {"8", "16"});
  check(sweep.rows.size() == 3 && sweep.rows.back().epoch == 12 && !sweep.cells[1][1].present,
        "sweep skips unsaved paths and preserves numeric row order");

  SampleRun multiline;
  check(parse_sample_run_json(R"({"samples":[
        {"epoch":1,"step":5,"prompt":"a\nb","prompt_revision":"c","seed":7,"path":"1.png"},
        {"epoch":1,"step":5,"prompt":"a","prompt_revision":"b\nc","seed":7,"path":"2.png"},
        {"epoch":1,"step":5,"prompt":"p","seed":7,"strength":0.12345671,"path":"3.png"},
        {"epoch":1,"step":5,"prompt":"p","seed":7,"strength":0.12345672,"path":"4.png"}
      ]})", multiline), "parse distinct sample keys");
  check(build_sample_grid(multiline, multiline).matched == 4,
        "multiline prompts and similar numeric strengths keep distinct cells");
  auto subset = multiline;
  subset.samples.resize(1);
  check(slider_at_step(multiline, subset, 5, "").diff_from_base.find("3 missing") != std::string::npos,
        "step comparison uses the same keys as the grid");
  auto repeated = subset;
  repeated.samples.push_back(subset.samples.front());
  check(slider_at_step(repeated, subset, 5, "").diff_from_base.find("1 missing") != std::string::npos &&
            slider_at_step(subset, repeated, 5, "").diff_from_base.find("1 extra") != std::string::npos,
        "identical duplicate paths still count");
  auto alternate = repeated;
  alternate.samples.back().path = "other.png";
  check(slider_at_step(repeated, alternate, 5, "").diff_from_base.find("1 different path") != std::string::npos,
        "a second path on an existing key can differ");
  auto reordered = alternate;
  std::swap(reordered.samples.front(), reordered.samples.back());
  check(slider_at_step(reordered, alternate, 5, "").diff_from_base.find("matches base") != std::string::npos,
        "duplicate path order does not change the comparison");
  const auto duplicate_grid = build_sample_grid(reordered, subset);
  check(duplicate_grid.matched == 1 && duplicate_grid.unmatched == 1 &&
            duplicate_grid.pairs.size() == 2 && !duplicate_grid.pairs[0].right.present &&
            duplicate_grid.pairs[0].left.sample.path == "other.png" &&
            duplicate_grid.pairs[1].right.sample.path == "1.png",
        "pair the common path and expose the extra saved path even if it came first");
  const auto repeated_grid = build_sample_grid(subset, repeated);
  check(repeated_grid.matched == 1 && repeated_grid.unmatched == 1 &&
            repeated_grid.pairs.back().right.sample.path == "1.png",
        "an identical duplicate in the right run remains visible");
  const auto duplicate_sweep = build_sweep_grid("rank", {subset, reordered, repeated}, {"8", "16", "32"});
  check(duplicate_sweep.rows.size() == 2 && !duplicate_sweep.cells[0][0].present &&
            duplicate_sweep.cells[1][0].sample.path == "1.png" &&
            duplicate_sweep.cells[0][1].sample.path == "other.png" &&
            duplicate_sweep.cells[0][2].present && duplicate_sweep.cells[1][2].present,
        "sweep keeps duplicate occurrences and leaves genuine gaps empty");

  if (failures == 0) std::cout << "training_core_tests OK\n";
  return failures == 0 ? 0 : 1;
}
