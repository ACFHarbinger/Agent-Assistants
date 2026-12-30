#include "jobs_model.hpp"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <iomanip>
#include <map>
#include <set>
#include <sstream>

#include "core/json/json_lite.hpp"

namespace rp::dashboard::jobs {

namespace {

using json_lite::Value;

constexpr int kMinCalibrationRuns = 5;
constexpr int kEvalWindowRuns = 5;
constexpr double kMaxEstimateFactor = 2.0;

std::string to_lower(std::string_view sv) {
  std::string out(sv);
  for (char& c : out) {
    c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
  }
  return out;
}

std::string trim(std::string_view sv) {
  while (!sv.empty() && std::isspace(static_cast<unsigned char>(sv.front()))) sv.remove_prefix(1);
  while (!sv.empty() && std::isspace(static_cast<unsigned char>(sv.back()))) sv.remove_suffix(1);
  return std::string(sv);
}

int state_rank(std::string_view state) {
  if (state == "queued") return 1;
  if (state == "waiting_gpu") return 2;
  if (state == "running") return 3;
  if (state == "waiting_for_history") return 4;
  if (state == "lost") return 5;
  if (state == "cancelled") return 6;
  if (state == "failed") return 7;
  if (state == "done") return 8;
  return 0;
}

double median_of(std::vector<double> vals) {
  if (vals.empty()) return 0.0;
  std::sort(vals.begin(), vals.end());
  const std::size_t n = vals.size();
  if (n % 2 == 1) return vals[n / 2];
  return 0.5 * (vals[n / 2 - 1] + vals[n / 2]);
}

bool parse_job_value(const Value& j, JobRecord& out) {
  if (!j.is_object()) return false;
  out = JobRecord{};
  out.id = j.string_or("id");
  if (out.id.empty()) return false;
  out.workflow = j.string_or("workflow");
  out.prompt = j.string_or("prompt");
  out.seed = j.int_or("seed", 0);
  out.asset_id = j.string_or("asset_id");
  out.status = j.string_or("status", "pending");
  out.created = j.string_or("created");
  out.note = j.string_or("note");
  if (const auto* edits = j.find("edits"); edits && edits->is_array()) {
    out.edit_count = static_cast<int>(edits->arr_val.size());
  }
  out.image_sha256 = j.string_or("image_sha256");
  out.width = static_cast<int>(j.int_or("width", 0));
  out.height = static_cast<int>(j.int_or("height", 0));
  out.has_image = j.bool_or("has_image", false);
  out.decision_at = j.opt_string("decision_at");
  if (auto r = j.opt_int("overseer_rating")) {
    out.overseer_rating = static_cast<int>(*r);
  }
  if (const auto* comfy = j.find("comfy"); comfy && comfy->is_object()) {
    ComfyProbeInfo ci;
    ci.reachable = comfy->bool_or("reachable", false);
    ci.batch_command = comfy->string_or("batch_command");
    out.comfy = std::move(ci);
  }
  return true;
}

bool parse_wb_record_value(const Value& v, WorkbenchJobRecord& out) {
  if (!v.is_object()) return false;
  out = WorkbenchJobRecord{};
  out.id = v.string_or("id");
  if (out.id.empty()) return false;
  out.kind = v.string_or("kind");
  out.name = v.string_or("name");
  out.status = v.string_or("status");
  if (const Value* g = v.find("gpu"); g != nullptr && g->type == Value::Type::Bool) {
    out.gpu = g->bool_val;
  }
  out.gpu_slot = static_cast<int>(v.int_or("gpu_slot", -1));
  out.latest_step = static_cast<int>(v.int_or("latest_step", -1));
  out.checkpoint_count = static_cast<int>(v.int_or("checkpoint_count", 0));
  out.created_at = v.string_or("created_at");
  out.error = v.string_or("error");
  return true;
}

UnifiedJobRecord from_artlab_record(const JobRecord& j) {
  UnifiedJobRecord u;
  u.provider = "artlab";
  u.native_id = j.id;
  u.kind = "art";
  u.title = j.display_title();
  u.native_status = to_lower(j.status.empty() ? std::string("pending") : j.status);
  if (u.native_status == "kept") {
    u.normalized_state = "done";
  } else if (u.native_status == "rejected") {
    u.normalized_state = "failed";
  } else if (u.native_status == "waiting_for_history" || u.native_status == "interrupted") {
    u.normalized_state = "waiting_for_history";
  } else {
    u.normalized_state = "queued";
  }
  u.can_cancel = false;
  u.can_retry = false;
  u.gpu = false;
  u.created_at = j.created;
  u.updated_at = j.decision_at.value_or(j.created);
  u.detail = j.workflow;
  return u;
}

UnifiedJobRecord from_workbench_record(const WorkbenchJobRecord& r) {
  UnifiedJobRecord u;
  u.provider = "workbench";
  u.native_id = r.id;
  u.kind = to_lower(r.kind.empty() ? std::string("workbench") : r.kind);
  u.title = !r.name.empty() ? r.name : r.id;
  u.native_status = to_lower(r.status.empty() ? std::string("queued") : r.status);
  if (u.native_status == "done" || u.native_status == "failed" ||
      u.native_status == "cancelled" || u.native_status == "queued" ||
      u.native_status == "waiting_gpu" || u.native_status == "waiting_for_history" ||
      u.native_status == "lost") {
    u.normalized_state = u.native_status;
  } else if (u.native_status == "canceled") {
    u.normalized_state = "cancelled";
  } else if (u.native_status == "interrupted") {
    u.normalized_state = "waiting_for_history";
  } else if (u.native_status == "running" || u.native_status == "stopping") {
    u.normalized_state = "running";
  } else {
    u.normalized_state = "queued";
  }
  const bool terminal = u.is_terminal();
  u.can_cancel = !terminal && u.normalized_state != "waiting_for_history";
  u.can_retry = (u.normalized_state == "failed" || u.normalized_state == "cancelled" ||
                 u.normalized_state == "lost");
  if (u.can_cancel) {
    u.cancel_endpoint = "/workbench/runs/" + u.native_id + "/stop";
  }
  if (u.can_retry) {
    u.retry_endpoint = "/workbench/runs";
    u.retry_payload_json = build_workbench_job_payload(
        u.kind, u.title, r.gpu, r.gpu_slot >= 0 ? r.gpu_slot : 0, true, {});
  }
  u.gpu = r.gpu;
  u.gpu_slot = r.gpu_slot;
  u.created_at = r.created_at;
  u.updated_at = r.created_at;
  u.detail = r.latest_step >= 0 ? ("step " + std::to_string(r.latest_step)) : u.kind;
  u.error = r.error;
  return u;
}

UnifiedJobRecord merge_same_unified_job(const UnifiedJobRecord& existing,
                                        const UnifiedJobRecord& incoming) {
  if (existing.normalized_state == "waiting_for_history" &&
      (incoming.normalized_state == "done" || incoming.normalized_state == "failed" ||
       incoming.normalized_state == "cancelled")) {
    UnifiedJobRecord merged = incoming;
    merged.reconciled_from_history = true;
    merged.history_polls_waited = existing.history_polls_waited;
    return merged;
  }
  const int ex_rank = state_rank(existing.normalized_state);
  const int in_rank = state_rank(incoming.normalized_state);
  UnifiedJobRecord winner = (in_rank >= ex_rank) ? incoming : existing;
  const UnifiedJobRecord& loser = (in_rank >= ex_rank) ? existing : incoming;
  if (winner.created_at.empty()) winner.created_at = loser.created_at;
  if (winner.detail.empty()) winner.detail = loser.detail;
  if (winner.gpu_slot < 0) winner.gpu_slot = loser.gpu_slot;
  if (winner.progress < 0.0) winner.progress = loser.progress;
  return winner;
}

}  // namespace

std::string provider_key(JobProvider provider) {
  switch (provider) {
    case JobProvider::ArtLab: return "artlab";
    case JobProvider::Pipeline: return "pipeline";
    case JobProvider::Workbench: return "workbench";
    case JobProvider::Research: return "research";
  }
  return "artlab";
}

std::optional<JobProvider> parse_provider_key(std::string_view key) {
  const std::string k = to_lower(trim(key));
  if (k == "artlab") return JobProvider::ArtLab;
  if (k == "pipeline") return JobProvider::Pipeline;
  if (k == "workbench") return JobProvider::Workbench;
  if (k == "research") return JobProvider::Research;
  return std::nullopt;
}

std::string ResourceEstimate::summary_text() const {
  if (!visible || estimated_vram_mib <= 0.0) return {};
  std::ostringstream oss;
  oss << "~" << std::fixed << std::setprecision(0) << estimated_vram_mib << " MiB";
  if (estimated_duration_s > 0.0) {
    oss << " · " << std::fixed << std::setprecision(1) << estimated_duration_s << "s";
  }
  oss << " (advisory, " << sample_count << " runs, <=2x)";
  return oss.str();
}

bool parse_workflows_json(std::string_view json,
                          std::vector<std::string>& out,
                          std::string* error_out) {
  Value root;
  if (!json_lite::parse(json, root) || !root.is_object()) {
    if (error_out) *error_out = "Invalid JSON for /workflows";
    return false;
  }
  out.clear();
  if (const auto* arr = root.find("workflows"); arr && arr->is_array()) {
    for (const auto& item : arr->arr_val) {
      if (item.is_string()) out.push_back(item.str_val);
    }
  }
  return true;
}

bool parse_jobs_list_json(std::string_view json,
                          std::vector<JobRecord>& out,
                          std::string* error_out) {
  Value root;
  if (!json_lite::parse(json, root) || !root.is_object()) {
    if (error_out) *error_out = "Invalid JSON for /jobs";
    return false;
  }
  out.clear();
  if (const auto* arr = root.find("jobs"); arr && arr->is_array()) {
    for (const auto& item : arr->arr_val) {
      JobRecord rec;
      if (parse_job_value(item, rec)) {
        out.push_back(std::move(rec));
      }
    }
  }
  return true;
}

bool parse_job_json(std::string_view json, JobRecord& out, std::string* error_out) {
  Value root;
  if (!json_lite::parse(json, root) || !parse_job_value(root, out)) {
    if (error_out) *error_out = "Invalid JSON for job";
    return false;
  }
  return true;
}

StatusTone classify_job_status(std::string_view status) {
  const std::string s = to_lower(status);
  if (s == "kept" || s == "done" || s == "succeeded") return StatusTone::Ok;
  if (s == "rejected" || s == "failed" || s == "cancelled" || s == "lost") return StatusTone::Error;
  return StatusTone::Warn;
}

std::vector<JobRecord> filter_jobs(const std::vector<JobRecord>& jobs,
                                   JobFilter status_filter,
                                   std::string_view query) {
  const std::string q = to_lower(trim(query));
  std::vector<JobRecord> out;
  for (const auto& item : jobs) {
    const std::string st = to_lower(item.status);
    if (status_filter == JobFilter::Pending && st != "pending") continue;
    if (status_filter == JobFilter::Kept && st != "kept") continue;
    if (status_filter == JobFilter::Rejected && st != "rejected") continue;
    if (!q.empty()) {
      const bool hit = to_lower(item.id).find(q) != std::string::npos ||
                       to_lower(item.asset_id).find(q) != std::string::npos ||
                       to_lower(item.workflow).find(q) != std::string::npos ||
                       to_lower(item.prompt).find(q) != std::string::npos ||
                       to_lower(item.image_sha256).find(q) != std::string::npos;
      if (!hit) continue;
    }
    out.push_back(item);
  }
  return out;
}

std::string format_showing_count(std::size_t shown, std::size_t total) {
  return "Showing " + std::to_string(shown) + " of " + std::to_string(total);
}

std::string build_create_job_payload(const std::string& workflow,
                                     const std::string& prompt,
                                     int64_t seed,
                                     const std::string& asset_id) {
  Value obj = Value::object({
      {"workflow", Value::string(workflow)},
      {"prompt", Value::string(prompt)},
      {"seed", Value::integer(std::max<int64_t>(0, seed))},
  });
  const std::string clean_asset = trim(asset_id);
  if (!clean_asset.empty()) {
    obj.obj_val.emplace_back("asset_id", Value::string(clean_asset));
  }
  return json_lite::dump(obj);
}

std::string build_edit_job_payload(const CropEditParams& params) {
  Value obj = Value::object();
  if (params.w.has_value() && params.h.has_value() && *params.w > 0 && *params.h > 0) {
    obj.obj_val.emplace_back("x", Value::integer(params.x.value_or(0)));
    obj.obj_val.emplace_back("y", Value::integer(params.y.value_or(0)));
    obj.obj_val.emplace_back("w", Value::integer(*params.w));
    obj.obj_val.emplace_back("h", Value::integer(*params.h));
  }
  if (params.rotate.has_value()) {
    obj.obj_val.emplace_back("rotate", Value::integer(*params.rotate));
  }
  return json_lite::dump(obj);
}

std::string build_rating_payload(int overseer_rating, const std::string& note) {
  const int clamped = std::clamp(overseer_rating, 1, 5);
  return json_lite::dump(Value::object({
      {"overseer_rating", Value::integer(clamped)},
      {"note", Value::string(note)},
  }));
}

std::string build_decision_payload(const std::string& decision, const std::string& note) {
  return json_lite::dump(Value::object({
      {"decision", Value::string(decision)},
      {"note", Value::string(note)},
  }));
}

bool parse_workbench_jobs_json(std::string_view json,
                               std::vector<WorkbenchJobRecord>& out,
                               std::string* error_out) {
  Value root;
  if (!json_lite::parse(json, root) || !root.is_object()) {
    if (error_out) *error_out = "Invalid JSON for /workbench/runs";
    return false;
  }
  const Value* runs = root.find("runs");
  if (runs == nullptr || !runs->is_array()) {
    if (error_out) *error_out = "Missing 'runs' array";
    return false;
  }
  out.clear();
  for (const Value& item : runs->arr_val) {
    WorkbenchJobRecord rec;
    if (parse_wb_record_value(item, rec)) {
      out.push_back(std::move(rec));
    }
  }
  return true;
}

bool parse_workbench_job_detail_json(std::string_view json,
                                     WorkbenchJobRecord& out,
                                     WorkbenchJobStream& stream_out,
                                     std::string* error_out) {
  Value root;
  if (!json_lite::parse(json, root) || !parse_wb_record_value(root, out)) {
    if (error_out) *error_out = "Invalid JSON for workbench run detail";
    return false;
  }
  stream_out = WorkbenchJobStream{};
  stream_out.next_log_seq = static_cast<int>(root.int_or("next_log_seq", 0));
  stream_out.next_metric_seq = static_cast<int>(root.int_or("next_metric_seq", 0));
  stream_out.next_checkpoint_seq = static_cast<int>(root.int_or("next_checkpoint_seq", 0));
  if (const Value* logs = root.find("logs"); logs != nullptr && logs->is_array()) {
    for (const Value& row : logs->arr_val) {
      if (row.is_object()) stream_out.log_lines.push_back(row.string_or("line"));
    }
  }
  if (const Value* metrics = root.find("metrics"); metrics != nullptr && metrics->is_array()) {
    for (const Value& row : metrics->arr_val) {
      if (!row.is_object()) continue;
      std::string line;
      const int64_t step = row.int_or("step", -1);
      if (step >= 0) {
        line += "step " + std::to_string(step) + ": ";
      }
      if (const Value* vals = row.find("values"); vals != nullptr && vals->is_object()) {
        bool first = true;
        for (const auto& [k, v] : vals->obj_val) {
          if (!first) line += "  ";
          first = false;
          line += k + "=" + json_lite::dump(v);
        }
      }
      stream_out.metric_lines.push_back(std::move(line));
    }
  }
  if (const Value* ckpts = root.find("checkpoints"); ckpts != nullptr && ckpts->is_array()) {
    for (const Value& row : ckpts->arr_val) {
      if (row.is_object()) stream_out.checkpoint_paths.push_back(row.string_or("path"));
    }
  }
  return true;
}

std::string build_workbench_job_payload(const std::string& kind,
                                        const std::string& name,
                                        bool gpu,
                                        int gpu_slot,
                                        bool dry_run,
                                        const std::vector<std::string>& overrides) {
  Value obj = Value::object({
      {"kind", Value::string(kind)},
      {"name", Value::string(name)},
      {"gpu", Value::boolean(gpu)},
      {"dry_run", Value::boolean(dry_run)},
  });
  if (gpu) {
    obj.obj_val.emplace_back("gpu_slot", Value::integer(gpu_slot));
  }
  Value arr = Value::array();
  for (const std::string& ov : overrides) {
    if (!ov.empty()) arr.arr_val.push_back(Value::string(ov));
  }
  obj.obj_val.emplace_back("overrides", std::move(arr));
  return json_lite::dump(obj);
}

std::vector<UnifiedJobRecord> unified_from_artlab(const std::vector<JobRecord>& jobs) {
  std::vector<UnifiedJobRecord> out;
  out.reserve(jobs.size());
  for (const JobRecord& j : jobs) {
    if (!j.id.empty()) out.push_back(from_artlab_record(j));
  }
  return out;
}

std::vector<UnifiedJobRecord> unified_from_workbench(const std::vector<WorkbenchJobRecord>& runs) {
  std::vector<UnifiedJobRecord> out;
  out.reserve(runs.size());
  for (const WorkbenchJobRecord& r : runs) {
    if (!r.id.empty()) out.push_back(from_workbench_record(r));
  }
  return out;
}

bool parse_artlab_unified_json(std::string_view json,
                               std::vector<UnifiedJobRecord>& out,
                               std::string* error_out) {
  std::vector<JobRecord> jobs;
  if (!parse_jobs_list_json(json, jobs, error_out)) return false;
  out = unified_from_artlab(jobs);
  return true;
}

bool parse_workbench_unified_json(std::string_view json,
                                  std::vector<UnifiedJobRecord>& out,
                                  std::string* error_out) {
  std::vector<WorkbenchJobRecord> runs;
  if (!parse_workbench_jobs_json(json, runs, error_out)) return false;
  out = unified_from_workbench(runs);
  return true;
}

bool parse_pipeline_unified_json(std::string_view json,
                                 std::vector<UnifiedJobRecord>& out,
                                 std::string* error_out) {
  Value root;
  if (!json_lite::parse(json, root) || !root.is_object()) {
    if (error_out) *error_out = "Invalid JSON for /jobs/pipeline";
    return false;
  }
  const Value* arr = root.find("jobs");
  if (arr == nullptr || !arr->is_array()) {
    if (error_out) *error_out = "Missing 'jobs' array for /jobs/pipeline";
    return false;
  }
  out.clear();
  for (const Value& item : arr->arr_val) {
    if (!item.is_object()) continue;
    UnifiedJobRecord u;
    u.provider = "pipeline";
    u.native_id = item.string_or("id");
    if (u.native_id.empty()) continue;
    u.kind = to_lower(item.string_or("kind", "pipeline"));
    u.title = u.kind;
    if (!u.title.empty()) {
      u.title[0] = static_cast<char>(std::toupper(static_cast<unsigned char>(u.title[0])));
    }
    u.native_status = to_lower(item.string_or("state", "queued"));
    if (u.native_status == "succeeded") {
      u.normalized_state = "done";
    } else if (u.native_status == "failed" || u.native_status == "cancelled" ||
               u.native_status == "queued") {
      u.normalized_state = u.native_status;
    } else if (u.native_status == "canceled") {
      u.normalized_state = "cancelled";
    } else if (u.native_status == "interrupted") {
      u.normalized_state = "waiting_for_history";
    } else if (u.native_status == "running" || u.native_status == "cancelling") {
      u.normalized_state = "running";
    } else {
      u.normalized_state = "queued";
    }
    const bool terminal = (u.native_status == "succeeded" || u.native_status == "failed" ||
                           u.native_status == "cancelled" || u.native_status == "canceled" ||
                           u.native_status == "interrupted");
    u.can_cancel = !terminal && u.normalized_state != "waiting_for_history";
    u.can_retry = false;
    if (u.can_cancel) {
      u.cancel_endpoint = "/jobs/pipeline/" + u.native_id + "/cancel";
    }
    const Value* gpu_req = item.find("gpu_request");
    const Value* gpu_lease = item.find("gpu_lease");
    u.gpu = (gpu_req != nullptr && !gpu_req->is_null()) ||
            (gpu_lease != nullptr && !gpu_lease->is_null());
    if (gpu_lease != nullptr && gpu_lease->is_object()) {
      if (const Value* devs = gpu_lease->find("device_ids"); devs && devs->is_array() && !devs->arr_val.empty()) {
        if (devs->arr_val[0].is_number()) u.gpu_slot = static_cast<int>(devs->arr_val[0].int_val);
      }
    }
    if (const Value* prog = item.find("progress"); prog != nullptr && prog->is_number()) {
      u.progress = std::clamp(prog->double_val, 0.0, 1.0);
    }
    u.created_at = item.string_or("created");
    u.updated_at = item.string_or("finished");
    if (u.updated_at.empty()) u.updated_at = item.string_or("started");
    if (u.updated_at.empty()) u.updated_at = u.created_at;
    u.detail = item.string_or("status_text");
    u.error = item.string_or("error");
    u.suspect = item.bool_or("suspect", false);
    out.push_back(std::move(u));
  }
  return true;
}

bool parse_research_unified_json(std::string_view json,
                                 std::vector<UnifiedJobRecord>& out,
                                 std::string* error_out) {
  Value root;
  if (!json_lite::parse(json, root) || !root.is_object()) {
    if (error_out) *error_out = "Invalid JSON for /research/runs/jobs";
    return false;
  }
  const Value* arr = root.find("jobs");
  if (arr == nullptr || !arr->is_array()) {
    if (error_out) *error_out = "Missing 'jobs' array for /research/runs/jobs";
    return false;
  }
  out.clear();
  for (const Value& item : arr->arr_val) {
    if (!item.is_object()) continue;
    UnifiedJobRecord u;
    u.provider = "research";
    u.native_id = item.string_or("id");
    if (u.native_id.empty()) continue;
    const Value* req = item.find("request");
    std::string req_kind = "style_lab";
    std::string req_run;
    std::string req_shots;
    if (req != nullptr && req->is_object()) {
      req_kind = to_lower(req->string_or("kind", "style_lab"));
      req_run = req->string_or("run");
      req_shots = req->string_or("shots");
    }
    u.kind = req_kind;
    u.title = item.string_or("name");
    if (u.title.empty()) u.title = !req_run.empty() ? req_run : u.native_id;
    u.native_status = to_lower(item.string_or("status", "queued"));
    if (u.native_status == "done" || u.native_status == "failed" ||
        u.native_status == "cancelled" || u.native_status == "queued" ||
        u.native_status == "waiting_gpu" || u.native_status == "waiting_for_history" ||
        u.native_status == "lost") {
      u.normalized_state = u.native_status;
    } else if (u.native_status == "canceled") {
      u.normalized_state = "cancelled";
    } else if (u.native_status == "interrupted") {
      u.normalized_state = "waiting_for_history";
    } else if (u.native_status == "running" || u.native_status == "scoring") {
      u.normalized_state = "running";
    } else {
      u.normalized_state = "queued";
    }
    u.can_cancel = !u.is_terminal() && u.normalized_state != "waiting_for_history";
    u.can_retry = false;
    if (u.can_cancel) {
      u.cancel_endpoint = "/research/runs/jobs/" + u.native_id + "/cancel";
    }
    u.gpu = true;
    if (const Value* slot_obj = item.find("slot"); slot_obj && slot_obj->is_object()) {
      u.gpu_slot = static_cast<int>(slot_obj->int_or("index", -1));
    }
    u.detail = !req_shots.empty() ? req_shots : u.kind;
    u.error = item.string_or("error");
    out.push_back(std::move(u));
  }
  return true;
}

bool parse_unified_jobs_json(std::string_view json,
                             std::vector<UnifiedJobRecord>& out,
                             std::string* error_out) {
  Value root;
  if (!json_lite::parse(json, root) || !root.is_object()) {
    if (error_out) *error_out = "Invalid JSON for unified jobs";
    return false;
  }
  const Value* arr = root.find("jobs");
  if (arr == nullptr || !arr->is_array()) {
    if (error_out) *error_out = "Missing 'jobs' array";
    return false;
  }
  out.clear();
  for (const Value& item : arr->arr_val) {
    if (!item.is_object()) continue;
    UnifiedJobRecord u;
    u.provider = to_lower(item.string_or("provider"));
    u.native_id = item.string_or("native_id");
    if (u.provider.empty() || u.native_id.empty()) continue;
    u.kind = to_lower(item.string_or("kind"));
    u.title = item.string_or("title");
    u.native_status = to_lower(item.string_or("native_status"));
    u.normalized_state = to_lower(item.string_or("state"));
    u.can_cancel = item.bool_or("can_cancel", false);
    u.can_retry = item.bool_or("can_retry", false);
    u.cancel_endpoint = item.string_or("cancel_endpoint");
    u.retry_endpoint = item.string_or("retry_endpoint");
    u.gpu = item.bool_or("gpu", false);
    u.gpu_slot = static_cast<int>(item.int_or("gpu_slot", -1));
    if (const Value* prog = item.find("progress"); prog && prog->is_number()) {
      u.progress = prog->double_val;
    }
    u.created_at = item.string_or("created_at");
    u.updated_at = item.string_or("updated_at");
    u.detail = item.string_or("detail");
    u.error = item.string_or("error");
    u.suspect = item.bool_or("suspect", false);
    u.history_polls_waited = static_cast<int>(item.int_or("history_polls_waited", 0));
    u.reconciled_from_history = item.bool_or("reconciled_from_history", false);
    if (const Value* est_v = item.find("resource_estimate"); est_v && est_v->is_object()) {
      ResourceEstimate est;
      est.visible = est_v->bool_or("visible", false);
      est.advisory = est_v->bool_or("advisory", true);
      est.calibrated = est_v->bool_or("calibrated", false);
      est.within_2x = est_v->bool_or("within_2x", false);
      est.sample_count = static_cast<int>(est_v->int_or("sample_count", 0));
      if (const Value* vram = est_v->find("estimated_vram_mib"); vram && vram->is_number()) {
        est.estimated_vram_mib = vram->double_val;
      }
      if (const Value* dur = est_v->find("estimated_duration_s"); dur && dur->is_number()) {
        est.estimated_duration_s = dur->double_val;
      }
      if (const Value* mr = est_v->find("max_ratio"); mr && mr->is_number()) {
        est.max_ratio = mr->double_val;
      }
      est.removed_reason = est_v->string_or("removed_reason");
      if (est.visible) u.resource_estimate = est;
    }
    out.push_back(std::move(u));
  }
  return true;
}

ResourceEstimate calibrate_resource_estimate(std::string_view kind,
                                             const std::vector<PeakRunSample>& samples) {
  const std::string target_kind = to_lower(trim(kind));
  std::vector<PeakRunSample> matched;
  for (const PeakRunSample& s : samples) {
    const std::string rk = to_lower(trim(s.kind));
    if (!target_kind.empty() && !rk.empty() && rk != target_kind) continue;
    if (!std::isfinite(s.peak_vram_mib) || s.peak_vram_mib <= 0.0) continue;
    matched.push_back(s);
  }

  ResourceEstimate out;
  out.sample_count = static_cast<int>(matched.size());
  if (static_cast<int>(matched.size()) < kMinCalibrationRuns) {
    out.visible = false;
    out.calibrated = false;
    out.within_2x = false;
    out.removed_reason = "fewer than " + std::to_string(kMinCalibrationRuns) +
                         " logged peak runs (" + std::to_string(matched.size()) + "/" +
                         std::to_string(kMinCalibrationRuns) + ")";
    return out;
  }

  std::vector<double> peaks;
  std::vector<double> durations;
  peaks.reserve(matched.size());
  for (const PeakRunSample& s : matched) {
    peaks.push_back(s.peak_vram_mib);
    if (std::isfinite(s.duration_s) && s.duration_s > 0.0) {
      durations.push_back(s.duration_s);
    }
  }
  const double median_vram = median_of(peaks);
  const double median_dur = durations.empty() ? 0.0 : median_of(durations);

  const std::size_t start_idx =
      matched.size() > static_cast<std::size_t>(kEvalWindowRuns)
          ? matched.size() - static_cast<std::size_t>(kEvalWindowRuns)
          : 0;
  double max_ratio = 1.0;
  for (std::size_t i = start_idx; i < matched.size(); ++i) {
    const double actual = matched[i].peak_vram_mib;
    const double pred = (std::isfinite(matched[i].estimated_vram_mib) &&
                         matched[i].estimated_vram_mib > 0.0)
                            ? matched[i].estimated_vram_mib
                            : median_vram;
    const double ratio = std::max(pred / actual, actual / pred);
    if (ratio > max_ratio) max_ratio = ratio;
  }

  out.calibrated = true;
  out.max_ratio = max_ratio;
  out.within_2x = (max_ratio <= kMaxEstimateFactor);
  if (!out.within_2x) {
    out.visible = false;
    out.estimated_vram_mib = 0.0;
    out.estimated_duration_s = 0.0;
    out.removed_reason = "estimate outside 2x factor over 5 runs";
    return out;
  }

  out.visible = true;
  out.estimated_vram_mib = median_vram;
  out.estimated_duration_s = median_dur;
  return out;
}

std::vector<UnifiedJobRecord> join_and_reconcile_jobs(
    const std::vector<UnifiedJobRecord>& prior,
    const std::vector<UnifiedJobRecord>& incoming,
    const std::vector<HistoryEntry>& history_entries,
    const std::vector<PeakRunSample>& peak_samples,
    const std::vector<std::string>& offline_providers,
    int max_wait_polls) {
  std::map<std::string, UnifiedJobRecord> joined;
  for (const UnifiedJobRecord& raw : incoming) {
    if (raw.provider.empty() || raw.native_id.empty()) continue;
    const std::string key = raw.composite_key();
    auto it = joined.find(key);
    if (it == joined.end()) {
      joined.emplace(key, raw);
    } else {
      it->second = merge_same_unified_job(it->second, raw);
    }
  }

  std::map<std::string, UnifiedJobRecord> prior_map;
  for (const UnifiedJobRecord& p : prior) {
    if (!p.provider.empty() && !p.native_id.empty()) {
      prior_map[p.composite_key()] = p;
    }
  }

  std::map<std::string, HistoryEntry> history_map;
  for (const HistoryEntry& h : history_entries) {
    if (!h.provider.empty() && !h.native_id.empty()) {
      history_map[h.provider + ":" + h.native_id] = h;
    }
  }

  std::set<std::string> offline;
  for (const std::string& p : offline_providers) offline.insert(to_lower(p));

  const int wait_limit = std::max(1, max_wait_polls);

  for (auto& [key, cur] : joined) {
    auto hist_it = history_map.find(key);
    if (cur.normalized_state == "waiting_for_history") {
      if (hist_it != history_map.end()) {
        const std::string hs = to_lower(hist_it->second.status);
        cur.native_status = hs.empty() ? std::string("done") : hs;
        cur.normalized_state =
            (cur.native_status == "done" || cur.native_status == "succeeded" ||
             cur.native_status == "kept")
                ? "done"
                : "failed";
        cur.can_cancel = false;
        cur.can_retry = (cur.provider == "workbench" && cur.normalized_state == "failed");
        cur.cancel_endpoint.clear();
        cur.retry_endpoint = cur.can_retry ? "/workbench/runs" : "";
        cur.reconciled_from_history = true;
        cur.error = hist_it->second.error;
      } else {
        auto p_it = prior_map.find(key);
        const int prev_waited = (p_it != prior_map.end()) ? p_it->second.history_polls_waited : 0;
        const int waited = std::max(cur.history_polls_waited, prev_waited + 1);
        cur.history_polls_waited = waited;
        cur.can_cancel = false;
        cur.cancel_endpoint.clear();
        if (waited >= wait_limit) {
          cur.normalized_state = "lost";
          cur.can_retry = (cur.provider == "workbench");
          cur.retry_endpoint = cur.can_retry ? "/workbench/runs" : "";
          if (cur.error.empty()) cur.error = "history did not arrive within grace window";
        } else {
          cur.can_retry = false;
          cur.retry_endpoint.clear();
        }
      }
    } else if (auto p_it = prior_map.find(key);
               p_it != prior_map.end() &&
               p_it->second.normalized_state == "waiting_for_history" &&
               (cur.normalized_state == "done" || cur.normalized_state == "failed" ||
                cur.normalized_state == "cancelled")) {
      cur.reconciled_from_history = true;
      cur.history_polls_waited = p_it->second.history_polls_waited;
    }
  }

  for (const auto& [key, prev] : prior_map) {
    if (joined.find(key) != joined.end()) continue;
    const bool was_active = (prev.normalized_state == "running" ||
                             prev.normalized_state == "waiting_gpu" ||
                             prev.normalized_state == "waiting_for_history");
    if (!was_active) continue;

    auto hist_it = history_map.find(key);
    if (hist_it != history_map.end()) {
      UnifiedJobRecord resolved = prev;
      const std::string hs = to_lower(hist_it->second.status);
      resolved.native_status = hs.empty() ? std::string("done") : hs;
      resolved.normalized_state =
          (resolved.native_status == "done" || resolved.native_status == "succeeded" ||
           resolved.native_status == "kept")
              ? "done"
              : "failed";
      resolved.can_cancel = false;
      resolved.can_retry = (resolved.provider == "workbench" && resolved.normalized_state == "failed");
      resolved.cancel_endpoint.clear();
      resolved.retry_endpoint = resolved.can_retry ? "/workbench/runs" : "";
      resolved.reconciled_from_history = true;
      resolved.error = hist_it->second.error;
      joined.emplace(key, std::move(resolved));
      continue;
    }

    UnifiedJobRecord held = prev;
    held.history_polls_waited = prev.history_polls_waited + 1;
    held.can_cancel = false;
    held.cancel_endpoint.clear();
    if (held.history_polls_waited >= wait_limit) {
      held.normalized_state = "lost";
      held.can_retry = (held.provider == "workbench");
      held.retry_endpoint = held.can_retry ? "/workbench/runs" : "";
      if (held.error.empty()) held.error = "history did not arrive within grace window";
    } else {
      held.normalized_state = "waiting_for_history";
      held.can_retry = false;
      held.retry_endpoint.clear();
      if (offline.count(held.provider) > 0) {
        held.detail = (held.detail.empty() ? held.kind : held.detail) + " (provider offline; waiting for history)";
      }
    }
    joined.emplace(key, std::move(held));
  }

  std::map<std::string, ResourceEstimate> est_cache;
  std::vector<UnifiedJobRecord> out;
  out.reserve(joined.size());
  for (auto& [key, row] : joined) {
    (void)key;
    if (row.gpu && row.is_pre_gpu()) {
      auto it = est_cache.find(row.kind);
      if (it == est_cache.end()) {
        it = est_cache.emplace(row.kind, calibrate_resource_estimate(row.kind, peak_samples)).first;
      }
      if (it->second.visible) {
        row.resource_estimate = it->second;
      } else {
        row.resource_estimate.reset();
      }
    } else {
      row.resource_estimate.reset();
    }
    out.push_back(std::move(row));
  }

  std::stable_sort(out.begin(), out.end(), [](const UnifiedJobRecord& a, const UnifiedJobRecord& b) {
    if (a.created_at != b.created_at) return a.created_at > b.created_at;
    return a.composite_key() < b.composite_key();
  });
  return out;
}

std::vector<UnifiedJobRecord> filter_unified_jobs(const std::vector<UnifiedJobRecord>& jobs,
                                                  std::string_view provider_filter,
                                                  std::string_view state_filter,
                                                  std::string_view query) {
  const std::string pf = to_lower(trim(provider_filter));
  const std::string sf = to_lower(trim(state_filter));
  const std::string q = to_lower(trim(query));
  std::vector<UnifiedJobRecord> out;
  for (const UnifiedJobRecord& j : jobs) {
    if (!pf.empty() && pf != "all" && to_lower(j.provider) != pf) continue;
    if (!sf.empty() && sf != "all") {
      if (sf == "active") {
        if (j.is_terminal()) continue;
      } else if (sf == "failed_lost") {
        if (j.normalized_state != "failed" && j.normalized_state != "lost" &&
            j.normalized_state != "cancelled") {
          continue;
        }
      } else if (to_lower(j.normalized_state) != sf) {
        continue;
      }
    }
    if (!q.empty()) {
      const bool hit = to_lower(j.provider).find(q) != std::string::npos ||
                       to_lower(j.native_id).find(q) != std::string::npos ||
                       to_lower(j.title).find(q) != std::string::npos ||
                       to_lower(j.kind).find(q) != std::string::npos ||
                       to_lower(j.native_status).find(q) != std::string::npos ||
                       to_lower(j.normalized_state).find(q) != std::string::npos;
      if (!hit) continue;
    }
    out.push_back(j);
  }
  return out;
}

}  // namespace rp::dashboard::jobs
