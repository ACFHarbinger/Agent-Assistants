// Qt-free core for the native dashboard Training screen (#229).
#include "training_model.hpp"

#include <algorithm>
#include <charconv>
#include <cmath>
#include <limits>
#include <map>
#include <sstream>
#include <tuple>
#include <utility>

#include "core/json/json_util.hpp"

namespace rp::dashboard::training {

using rp::dashboard::json_util::JsonArray;
using rp::dashboard::json_util::JsonObject;
using rp::dashboard::json_util::JsonValue;
using rp::dashboard::json_util::json_parse;
using rp::dashboard::json_util::json_stringify;
using rp::dashboard::json_util::url_encode;

bool parse_training_plan_json(const std::string& body, TrainingPlan& out) {
  JsonValue root;
  if (!json_parse(body, root) || !root.is_object()) return false;
  TrainingPlan plan;
  plan.output_name = root.find("output_name") ? root.find("output_name")->as_string() : "";
  plan.resolution = static_cast<int>(root.find("resolution") ? root.find("resolution")->as_int() : 0);
  plan.epochs = static_cast<int>(root.find("epochs") ? root.find("epochs")->as_int() : 0);
  plan.repeats = static_cast<int>(root.find("repeats") ? root.find("repeats")->as_int() : 0);
  plan.checkpoint_key = root.find("checkpoint_key") ? root.find("checkpoint_key")->as_string() : "";
  plan.checkpoint_present = root.find("checkpoint_present") && root.find("checkpoint_present")->as_bool();
  plan.sd_scripts_commit =
      root.find("sd_scripts_commit") ? root.find("sd_scripts_commit")->as_string() : "";
  plan.trainer_present = root.find("trainer_present") && root.find("trainer_present")->as_bool();
  plan.dataset_dir = root.find("dataset_dir") ? root.find("dataset_dir")->as_string() : "";
  plan.dataset_present = root.find("dataset_present") && root.find("dataset_present")->as_bool();
  plan.command = root.find("command") ? root.find("command")->as_string() : "";
  if (const JsonValue* notes = root.find("notes"); notes != nullptr && notes->is_array()) {
    for (const JsonValue& note : *notes->as_array()) {
      if (note.is_string()) plan.notes.push_back(note.as_string());
    }
  }
  out = std::move(plan);
  return true;
}

bool parse_networks_json(const std::string& body, std::vector<NetworkVariant>& out) {
  JsonValue root;
  if (!json_parse(body, root) || !root.is_object()) return false;
  const JsonValue* variants = root.find("variants");
  if (variants == nullptr || !variants->is_array()) return false;
  std::vector<NetworkVariant> parsed;
  for (const JsonValue& entry : *variants->as_array()) {
    if (!entry.is_object()) continue;
    NetworkVariant variant;
    variant.id = entry.find("id") ? entry.find("id")->as_string() : "";
    variant.module = entry.find("module") ? entry.find("module")->as_string() : "";
    variant.available = entry.find("available") && entry.find("available")->as_bool();
    variant.dim = static_cast<int>(entry.find("dim") ? entry.find("dim")->as_int() : 0);
    variant.alpha = static_cast<int>(entry.find("alpha") ? entry.find("alpha")->as_int() : 0);
    variant.command = entry.find("command") ? entry.find("command")->as_string() : "";
    variant.reason = entry.find("reason") ? entry.find("reason")->as_string() : "";
    variant.note = entry.find("note") ? entry.find("note")->as_string() : "";
    parsed.push_back(std::move(variant));
  }
  out = std::move(parsed);
  return true;
}

bool parse_browse_json(const std::string& body, BrowseResult& out) {
  JsonValue root;
  if (!json_parse(body, root) || !root.is_object()) return false;
  BrowseResult result;
  result.path = root.find("path") ? root.find("path")->as_string() : "";
  if (const JsonValue* dirs = root.find("directories"); dirs != nullptr && dirs->is_array()) {
    for (const JsonValue& dir : *dirs->as_array()) {
      if (dir.is_string()) result.directories.push_back(dir.as_string());
    }
  }
  if (const JsonValue* images = root.find("images"); images != nullptr && images->is_array()) {
    for (const JsonValue& image : *images->as_array()) {
      if (image.is_string()) result.images.push_back(image.as_string());
    }
  }
  out = std::move(result);
  return true;
}

std::string browse_url(const std::string& path) {
  return std::string("/browse?path=") + url_encode(path);
}

std::string join_browse_path(const std::string& base, const std::string& name) {
  std::string clean = base;
  while (!clean.empty() && clean.back() == '/') clean.pop_back();
  return clean + "/" + name;
}

namespace {

WorkbenchRunSummary parse_run_summary_object(const JsonValue& entry) {
  WorkbenchRunSummary run;
  run.id = entry.find("id") ? entry.find("id")->as_string() : "";
  run.kind = entry.find("kind") ? entry.find("kind")->as_string() : "";
  run.name = entry.find("name") ? entry.find("name")->as_string() : "";
  run.status = entry.find("status") ? entry.find("status")->as_string() : "";
  run.gpu = entry.find("gpu") && entry.find("gpu")->as_bool();
  if (const JsonValue* slot = entry.find("gpu_slot"); slot != nullptr && slot->is_number()) {
    run.gpu_slot = static_cast<int>(slot->as_int(-1));
  }
  if (const JsonValue* step = entry.find("latest_step"); step != nullptr && step->is_number()) {
    run.latest_step = static_cast<int>(step->as_int(-1));
  }
  run.checkpoint_count =
      static_cast<int>(entry.find("checkpoint_count") ? entry.find("checkpoint_count")->as_int(0) : 0);
  run.created_at = entry.find("created_at") ? entry.find("created_at")->as_string() : "";
  run.error = entry.find("error") ? entry.find("error")->as_string() : "";
  return run;
}

}  // namespace

bool parse_workbench_runs_json(const std::string& body, std::vector<WorkbenchRunSummary>& out) {
  JsonValue root;
  if (!json_parse(body, root) || !root.is_object()) return false;
  const JsonValue* runs = root.find("runs");
  if (runs == nullptr || !runs->is_array()) return false;
  std::vector<WorkbenchRunSummary> parsed;
  for (const JsonValue& entry : *runs->as_array()) {
    if (!entry.is_object()) continue;
    parsed.push_back(parse_run_summary_object(entry));
  }
  out = std::move(parsed);
  return true;
}

bool parse_workbench_run_detail_json(const std::string& body, WorkbenchRunDetail& out) {
  JsonValue root;
  if (!json_parse(body, root) || !root.is_object()) return false;
  if (root.find("id") == nullptr || !root.find("id")->is_string()) return false;
  WorkbenchRunDetail detail;
  detail.summary = parse_run_summary_object(root);
  detail.next_log_seq =
      static_cast<int>(root.find("next_log_seq") ? root.find("next_log_seq")->as_int(0) : 0);
  detail.next_metric_seq =
      static_cast<int>(root.find("next_metric_seq") ? root.find("next_metric_seq")->as_int(0) : 0);
  detail.next_checkpoint_seq = static_cast<int>(
      root.find("next_checkpoint_seq") ? root.find("next_checkpoint_seq")->as_int(0) : 0);
  if (const JsonValue* logs = root.find("logs"); logs != nullptr && logs->is_array()) {
    for (const JsonValue& row : *logs->as_array()) {
      if (!row.is_object()) continue;
      WorkbenchLogLine line;
      line.seq = static_cast<int>(row.find("seq") ? row.find("seq")->as_int(0) : 0);
      line.stream = row.find("stream") ? row.find("stream")->as_string("stdout") : "stdout";
      line.line = row.find("line") ? row.find("line")->as_string() : "";
      detail.logs.push_back(std::move(line));
    }
  }
  if (const JsonValue* metrics = root.find("metrics"); metrics != nullptr && metrics->is_array()) {
    for (const JsonValue& row : *metrics->as_array()) {
      if (!row.is_object()) continue;
      WorkbenchMetricPoint pt;
      pt.seq = static_cast<int>(row.find("seq") ? row.find("seq")->as_int(0) : 0);
      if (const JsonValue* st = row.find("step"); st != nullptr && st->is_number()) {
        pt.step = static_cast<int>(st->as_int(-1));
      }
      if (const JsonValue* vals = row.find("values"); vals != nullptr && vals->is_object()) {
        std::ostringstream oss;
        bool first = true;
        for (const auto& [k, v] : *vals->as_object()) {
          if (!first) oss << "  ";
          first = false;
          oss << k << "=";
          if (v.is_int()) {
            oss << v.as_int();
          } else if (v.is_number()) {
            oss << v.as_double();
          } else {
            oss << v.as_string();
          }
        }
        pt.summary = oss.str();
      }
      detail.metrics.push_back(std::move(pt));
    }
  }
  if (const JsonValue* ckpts = root.find("checkpoints"); ckpts != nullptr && ckpts->is_array()) {
    for (const JsonValue& row : *ckpts->as_array()) {
      if (!row.is_object()) continue;
      WorkbenchCheckpoint ck;
      ck.seq = static_cast<int>(row.find("seq") ? row.find("seq")->as_int(0) : 0);
      if (const JsonValue* st = row.find("step"); st != nullptr && st->is_number()) {
        ck.step = static_cast<int>(st->as_int(-1));
      }
      ck.path = row.find("path") ? row.find("path")->as_string() : "";
      detail.checkpoints.push_back(std::move(ck));
    }
  }
  out = std::move(detail);
  return true;
}

std::string build_workbench_launch_payload(const std::string& kind,
                                           const std::string& name,
                                           bool gpu,
                                           int gpu_slot,
                                           bool dry_run,
                                           const std::vector<std::string>& overrides) {
  JsonObject obj;
  obj["kind"] = JsonValue(kind);
  obj["name"] = JsonValue(name);
  obj["gpu"] = JsonValue(gpu);
  if (gpu) {
    obj["gpu_slot"] = JsonValue(gpu_slot);
  }
  obj["dry_run"] = JsonValue(dry_run);
  JsonArray arr;
  for (const std::string& ov : overrides) {
    if (!ov.empty()) arr.emplace_back(ov);
  }
  obj["overrides"] = JsonValue(std::move(arr));
  return json_stringify(JsonValue(std::move(obj)));
}

bool is_terminal_run_status(const std::string& status) {
  return status == "done" || status == "failed" || status == "cancelled";
}

namespace {

std::string json_text(const JsonValue* value) {
  if (value == nullptr) return "";
  if (value->is_string()) return value->as_string();
  if (value->is_int()) return std::to_string(value->as_int());
  if (value->is_number()) {
    char text[64];
    const auto result = std::to_chars(text, text + sizeof(text), value->as_double());
    if (result.ec == std::errc{}) return std::string(text, result.ptr);
  }
  return "";
}

int sample_index(const JsonValue* field) {
  const double n = field ? field->as_double(-1) : -1;
  if (!std::isfinite(n) || n < 0 || n > std::numeric_limits<int>::max() || n != std::trunc(n)) {
    return -1;
  }
  return static_cast<int>(n);
}

bool has_saved_path(const SavedSample& sample) {
  return sample.path.find_first_not_of(" \t\r\n") != std::string::npos;
}

SavedSample parse_saved_sample(const JsonValue& entry) {
  SavedSample sample;
  sample.epoch = sample_index(entry.find("epoch"));
  sample.step = sample_index(entry.find("step"));
  if (const JsonValue* wall = entry.find("wall_time"); wall != nullptr && wall->is_number()) {
    sample.wall_time = wall->as_double(-1);
  }
  sample.prompt = entry.find("prompt") ? entry.find("prompt")->as_string() : "";
  sample.prompt_revision =
      entry.find("prompt_revision") ? entry.find("prompt_revision")->as_string() : "";
  sample.seed = json_text(entry.find("seed"));
  sample.strength = json_text(entry.find("strength"));
  sample.model_context = entry.find("model_context") ? entry.find("model_context")->as_string() : "";
  sample.path = entry.find("path") ? entry.find("path")->as_string() : "";
  return sample;
}

bool parse_sample_run_object(const JsonValue& entry, SampleRun& out) {
  if (!entry.is_object()) return false;
  SampleRun run;
  run.id = entry.find("id") ? entry.find("id")->as_string() : "";
  run.name = entry.find("name") ? entry.find("name")->as_string() : run.id;
  const JsonValue* samples = entry.find("samples");
  if (samples == nullptr || !samples->is_array()) return false;
  for (const JsonValue& row : *samples->as_array()) {
    if (!row.is_object()) continue;
    auto sample = parse_saved_sample(row);
    if (has_saved_path(sample)) run.samples.push_back(std::move(sample));
  }
  out = std::move(run);
  return true;
}

// Keep epochs numeric and preserve field boundaries even in multiline prompts.
using KeyToken = std::tuple<int, std::string, std::string, std::string, std::string, std::string>;

KeyToken key_token(const SampleKey& key) {
  return {key.epoch, key.prompt, key.prompt_revision, key.seed, key.strength, key.model_context};
}

const SavedSample* find_sample(const SampleRun& run, const SampleKey& key) {
  for (const SavedSample& sample : run.samples) {
    if (has_saved_path(sample) && same_sample_key(sample_key(sample), key)) return &sample;
  }
  return nullptr;
}

std::vector<int> unique_sorted(std::vector<int> values) {
  std::sort(values.begin(), values.end());
  values.erase(std::unique(values.begin(), values.end()), values.end());
  return values;
}

std::vector<SavedSample> samples_at_step(const SampleRun& run, int step) {
  std::vector<SavedSample> out;
  for (const SavedSample& sample : run.samples) {
    if (step >= 0 && sample.step == step && has_saved_path(sample)) out.push_back(sample);
  }
  return out;
}

std::string run_label(const SampleRun& run) {
  if (!run.name.empty()) return run.name;
  if (!run.id.empty()) return run.id;
  return "run";
}

}  // namespace

std::vector<int> landmark_epochs(std::vector<int> saved) {
  saved = unique_sorted(std::move(saved));
  saved.erase(std::remove_if(saved.begin(), saved.end(), [](int epoch) { return epoch < 0; }),
              saved.end());
  if (saved.size() <= 2) return saved;
  const int first = saved.front();
  const int last = saved.back();
  const std::size_t n = saved.size();
  const double median =
      (n % 2 == 1) ? static_cast<double>(saved[n / 2])
                   : (static_cast<double>(saved[n / 2 - 1]) + static_cast<double>(saved[n / 2])) / 2.0;
  int best = saved.front();
  double best_dist = std::fabs(static_cast<double>(saved.front()) - median);
  for (int epoch : saved) {
    const double dist = std::fabs(static_cast<double>(epoch) - median);
    if (dist < best_dist - 1e-12 || (std::fabs(dist - best_dist) < 1e-12 && epoch < best)) {
      best = epoch;
      best_dist = dist;
    }
  }
  std::vector<int> out{first};
  if (best != first && best != last) out.push_back(best);
  if (last != first) out.push_back(last);
  return out;
}

SampleKey sample_key(const SavedSample& sample) {
  SampleKey key;
  key.epoch = sample.epoch;
  key.prompt = sample.prompt;
  key.prompt_revision = sample.prompt_revision;
  key.seed = sample.seed;
  key.strength = sample.strength;
  key.model_context = sample.model_context;
  return key;
}

bool same_sample_key(const SampleKey& a, const SampleKey& b) {
  return a.epoch == b.epoch && a.prompt == b.prompt && a.prompt_revision == b.prompt_revision &&
         a.seed == b.seed && a.strength == b.strength && a.model_context == b.model_context;
}

std::string sample_key_label(const SampleKey& key) {
  std::ostringstream oss;
  oss << "epoch " << key.epoch << " · " << key.prompt;
  if (!key.prompt_revision.empty()) oss << " @" << key.prompt_revision;
  oss << " · seed " << key.seed << " · strength " << key.strength;
  if (!key.model_context.empty()) oss << " · " << key.model_context;
  return oss.str();
}

bool parse_sample_run_json(const std::string& body, SampleRun& out) {
  JsonValue root;
  if (!json_parse(body, root) || !root.is_object()) return false;
  return parse_sample_run_object(root, out);
}

bool parse_compare_fixture_json(const std::string& body, CompareFixture& out) {
  JsonValue root;
  if (!json_parse(body, root) || !root.is_object()) return false;
  const JsonValue* runs = root.find("runs");
  if (runs == nullptr || !runs->is_array()) return false;
  CompareFixture fixture;
  for (const JsonValue& entry : *runs->as_array()) {
    SampleRun run;
    if (!parse_sample_run_object(entry, run)) return false;
    fixture.runs.push_back(std::move(run));
  }
  if (const JsonValue* sweep = root.find("sweep"); sweep != nullptr && sweep->is_object()) {
    const std::string changed = sweep->find("changed") ? sweep->find("changed")->as_string() : "";
    const JsonValue* children = sweep->find("children");
    if (children == nullptr || !children->is_array()) return false;
    std::vector<SampleRun> child_runs;
    std::vector<std::string> values;
    for (const JsonValue& child : *children->as_array()) {
      SampleRun run;
      if (!parse_sample_run_object(child, run)) return false;
      child_runs.push_back(std::move(run));
      values.push_back(json_text(child.find("value")));
    }
    fixture.sweep = build_sweep_grid(changed, child_runs, values);
    fixture.has_sweep = true;
  }
  out = std::move(fixture);
  return true;
}

SampleGrid build_sample_grid(const SampleRun& left, const SampleRun& right) {
  std::vector<int> saved;
  for (const SavedSample& sample : left.samples) {
    if (has_saved_path(sample)) saved.push_back(sample.epoch);
  }
  for (const SavedSample& sample : right.samples) {
    if (has_saved_path(sample)) saved.push_back(sample.epoch);
  }
  SampleGrid grid;
  grid.epochs = landmark_epochs(std::move(saved));

  std::map<KeyToken, SampleKey> keys;
  auto consider = [&](const SampleRun& run) {
    for (const SavedSample& sample : run.samples) {
      if (!has_saved_path(sample)) continue;
      if (std::find(grid.epochs.begin(), grid.epochs.end(), sample.epoch) == grid.epochs.end()) {
        continue;
      }
      const SampleKey key = sample_key(sample);
      keys.emplace(key_token(key), key);
    }
  };
  consider(left);
  consider(right);

  for (const auto& [token, key] : keys) {
    (void)token;
    SamplePair pair;
    pair.key = key;
    if (const SavedSample* found = find_sample(left, key)) {
      pair.left.present = true;
      pair.left.sample = *found;
    }
    if (const SavedSample* found = find_sample(right, key)) {
      pair.right.present = true;
      pair.right.sample = *found;
    }
    if (pair.left.present && pair.right.present) {
      ++grid.matched;
    } else {
      ++grid.unmatched;
    }
    grid.pairs.push_back(std::move(pair));
  }
  return grid;
}

std::vector<int> union_sample_steps(const SampleRun& left, const SampleRun& right) {
  std::vector<int> steps;
  for (const SavedSample& sample : left.samples) {
    if (sample.step >= 0 && has_saved_path(sample)) steps.push_back(sample.step);
  }
  for (const SavedSample& sample : right.samples) {
    if (sample.step >= 0 && has_saved_path(sample)) steps.push_back(sample.step);
  }
  return unique_sorted(std::move(steps));
}

SliderView slider_at_step(const SampleRun& left, const SampleRun& right, int step,
                          const std::string& base_id) {
  SliderView view;
  view.step = step;
  const auto left_samples = samples_at_step(left, step);
  const auto right_samples = samples_at_step(right, step);
  view.left.has_sample = !left_samples.empty();
  view.right.has_sample = !right_samples.empty();
  view.left.sample_count = static_cast<int>(left_samples.size());
  view.right.sample_count = static_cast<int>(right_samples.size());
  view.left.status = view.left.has_sample
                         ? (run_label(left) + " at step " + std::to_string(step))
                         : (run_label(left) + " has no sample at step " + std::to_string(step));
  view.right.status = view.right.has_sample
                          ? (run_label(right) + " at step " + std::to_string(step))
                          : (run_label(right) + " has no sample at step " + std::to_string(step));

  const bool right_base = !base_id.empty() && base_id != left.id &&
                          (base_id == right.id || base_id == right.name);
  const SampleRun& base = right_base ? right : left;
  const SampleRun& other = (&base == &left) ? right : left;
  const auto& base_samples = right_base ? right_samples : left_samples;
  const auto& other_samples = right_base ? left_samples : right_samples;
  if (base_samples.empty() && other_samples.empty()) {
    view.diff_from_base = "Neither run has a sample at step " + std::to_string(step) + ".";
    return view;
  }
  if (other_samples.empty()) {
    view.diff_from_base = run_label(other) + " has no sample at step " + std::to_string(step) +
                          " to compare with base " + run_label(base) + ".";
    return view;
  }
  if (base_samples.empty()) {
    view.diff_from_base = "Base " + run_label(base) + " has no sample at step " +
                          std::to_string(step) + ".";
    return view;
  }

  int missing = 0;
  int extra = 0;
  int changed = 0;
  // Cancel identical paths once per occurrence, then pair remaining paths within each key.
  std::map<KeyToken, std::map<std::string, int>> differences;
  for (const auto& sample : base_samples) ++differences[key_token(sample_key(sample))][sample.path];
  for (const auto& sample : other_samples) --differences[key_token(sample_key(sample))][sample.path];
  for (const auto& entry : differences) {
    int from_base = 0;
    int from_other = 0;
    for (const auto& path : entry.second) {
      from_base += std::max(path.second, 0);
      from_other += std::max(-path.second, 0);
    }
    const int substitutions = std::min(from_base, from_other);
    changed += substitutions;
    missing += from_base - substitutions;
    extra += from_other - substitutions;
  }
  if (missing == 0 && extra == 0 && changed == 0) {
    view.diff_from_base = run_label(other) + " matches base " + run_label(base) + " at step " +
                          std::to_string(step) + ".";
  } else {
    std::ostringstream oss;
    oss << run_label(other) << " vs base " << run_label(base) << " at step " << step << ": ";
    oss << missing << " missing, " << extra << " extra, " << changed << " different path";
    if (changed != 1) oss << "s";
    oss << ".";
    view.diff_from_base = oss.str();
  }
  return view;
}

SweepGrid build_sweep_grid(const std::string& changed, const std::vector<SampleRun>& children,
                           const std::vector<std::string>& values) {
  SweepGrid grid;
  grid.changed = changed;
  std::vector<int> saved;
  std::map<KeyToken, SampleKey> keys;
  for (std::size_t i = 0; i < children.size(); ++i) {
    SweepColumn column;
    column.id = children[i].id;
    column.value = i < values.size() ? values[i] : children[i].name;
    grid.columns.push_back(std::move(column));
    for (const SavedSample& sample : children[i].samples) {
      if (has_saved_path(sample)) saved.push_back(sample.epoch);
    }
  }
  const std::vector<int> epochs = landmark_epochs(std::move(saved));
  for (const SampleRun& child : children) {
    for (const SavedSample& sample : child.samples) {
      if (!has_saved_path(sample)) continue;
      if (std::find(epochs.begin(), epochs.end(), sample.epoch) == epochs.end()) continue;
      const SampleKey key = sample_key(sample);
      keys.emplace(key_token(key), key);
    }
  }
  for (const auto& [token, key] : keys) {
    (void)token;
    grid.rows.push_back(key);
    std::vector<SampleCell> row;
    for (const SampleRun& child : children) {
      SampleCell cell;
      if (const SavedSample* found = find_sample(child, key)) {
        cell.present = true;
        cell.sample = *found;
      }
      row.push_back(std::move(cell));
    }
    grid.cells.push_back(std::move(row));
  }
  return grid;
}

}  // namespace rp::dashboard::training
