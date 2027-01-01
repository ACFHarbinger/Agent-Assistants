#include <cstdlib>
#include <iostream>

#include "screens/jobs/jobs_model.hpp"
#include "core/json/json_lite.hpp"

using namespace rp::dashboard::jobs;

namespace {

void expect(bool cond, const char* msg) {
  if (!cond) {
    std::cerr << "FAIL: " << msg << "\n";
    std::exit(1);
  }
}

}  // namespace

int main() {
  std::vector<std::string> wfs;
  expect(parse_workflows_json(R"({"workflows":["character_lock.v1","portrait.v1"]})", wfs) &&
             wfs.size() == 2 && wfs[0] == "character_lock.v1",
         "parse /workflows");

  const std::string jobs_json = R"json({
    "jobs": [
      {
        "id": "aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa",
        "workflow": "character_lock.v1",
        "prompt": "charlotte anime portrait",
        "seed": 42,
        "asset_id": "char.charlotte.idle",
        "status": "pending",
        "created": "2026-11-25T12:00:00Z",
        "note": "",
        "edits": [],
        "has_image": false,
        "overseer_rating": null
      },
      {
        "id": "bbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbb",
        "workflow": "portrait.v1",
        "prompt": "scarlett duel stance",
        "seed": 99,
        "asset_id": "char.scarlett.duel",
        "status": "kept",
        "created": "2026-11-25T11:00:00Z",
        "note": "clean hands",
        "edits": [{"rotate": 90}],
        "width": 512,
        "height": 768,
        "image_sha256": "0123456789abcdef0123456789abcdef",
        "has_image": true,
        "overseer_rating": 5,
        "comfy": {"reachable": false, "batch_command": "python3 run_batch.py"}
      }
    ]
  })json";

  std::vector<JobRecord> jobs;
  expect(parse_jobs_list_json(jobs_json, jobs) && jobs.size() == 2, "parse 2 jobs");
  expect(jobs[0].short_id() == "aaaaaaaa", "short_id");
  expect(jobs[1].edit_count == 1 && jobs[1].overseer_rating == 5 && jobs[1].comfy.has_value(),
         "parsed edits, rating, comfy");

  expect(filter_jobs(jobs, JobFilter::All, "").size() == 2, "filter all");
  expect(filter_jobs(jobs, JobFilter::Kept, "").size() == 1, "filter kept");
  expect(filter_jobs(jobs, JobFilter::Pending, "charlotte").size() == 1, "filter query hit");
  expect(filter_jobs(jobs, JobFilter::Rejected, "").empty(), "filter rejected empty");
  expect(filter_jobs(jobs, JobFilter::Pending, "ChArLoTtE").size() == 1, "filter query folds case");
  {
    const std::string pending_id = jobs[0].id;
    const std::string kept_id = jobs[1].id;
    const auto by_hash = filter_jobs(jobs, JobFilter::All, "0123456789abcdef");
    expect(by_hash.size() == 1 && by_hash[0].id == kept_id, "filter hash keeps the job id");
    expect(filter_jobs(jobs, JobFilter::Kept, "  CHARLOTTE  ").empty(),
           "status filter still applies when the query names another job");
    expect(jobs.size() == 2 && jobs[0].id == pending_id && jobs[1].id == kept_id,
           "filter_jobs does not drop source job identity");
  }
  expect(format_showing_count(1, 2) == "Showing 1 of 2", "showing count");
  expect(format_showing_count(0, 0) == "Showing 0 of 0", "showing count empty");

  expect(classify_job_status("kept") == StatusTone::Ok, "kept -> Ok");
  expect(classify_job_status("rejected") == StatusTone::Error, "rejected -> Error");
  expect(classify_job_status("pending") == StatusTone::Warn, "pending -> Warn");

  // Payload builders.
  rp::dashboard::json_lite::Value v;
  expect(rp::dashboard::json_lite::parse(build_create_job_payload("wf", "prompt", 7, ""), v) &&
             v.find("asset_id") == nullptr,
         "empty asset_id omitted");
  expect(rp::dashboard::json_lite::parse(build_create_job_payload("wf", "prompt", 7, "card.1"), v) &&
             v.string_or("asset_id") == "card.1",
         "non-empty asset_id included");
  expect(rp::dashboard::json_lite::parse(build_rating_payload(99, "great"), v) &&
             v.int_or("overseer_rating") == 5,
         "rating clamped to 5");
  expect(rp::dashboard::json_lite::parse(build_decision_payload("keep", "ok"), v) &&
             v.string_or("decision") == "keep" && v.string_or("note") == "ok",
         "keep payload");
  expect(rp::dashboard::json_lite::parse(build_decision_payload("reject", "no"), v) &&
             v.string_or("decision") == "reject" && v.string_or("note") == "no",
         "reject payload");

  CropEditParams ep;
  ep.x = 10;
  ep.y = 20;
  ep.w = 100;
  ep.h = 200;
  ep.rotate = 90;
  expect(rp::dashboard::json_lite::parse(build_edit_job_payload(ep), v) &&
             v.int_or("w") == 100 && v.int_or("rotate") == 90,
         "edit payload");

  // Workbench L2 job list, detail stream, status tones, and launch payload.
  expect(classify_job_status("done") == StatusTone::Ok, "done -> Ok");
  expect(classify_job_status("failed") == StatusTone::Error, "failed -> Error");
  expect(classify_job_status("cancelled") == StatusTone::Error, "cancelled -> Error");
  expect(classify_job_status("waiting_gpu") == StatusTone::Warn, "waiting_gpu -> Warn");

  std::vector<WorkbenchJobRecord> wb_jobs;
  expect(parse_workbench_jobs_json(
             R"({"runs":[{"id":"0123456789abcdef","kind":"solver","name":"alns_1",
                          "status":"running","gpu":false,"gpu_slot":null,"checkpoint_count":0}]})",
             wb_jobs) &&
             wb_jobs.size() == 1 && wb_jobs[0].kind == "solver" && !wb_jobs[0].is_terminal(),
         "parse workbench jobs list");

  WorkbenchJobRecord wb_detail;
  WorkbenchJobStream wb_stream;
  expect(parse_workbench_job_detail_json(
             R"({"id":"0123456789abcdef","kind":"comfyui","name":"dry_1","status":"done",
                 "gpu":true,"gpu_slot":0,"checkpoint_count":1,
                 "next_log_seq":1,"next_metric_seq":1,"next_checkpoint_seq":1,
                 "logs":[{"seq":1,"stream":"stdout","line":"ok"}],
                 "metrics":[{"seq":1,"step":3,"values":{"score":0.85}}],
                 "checkpoints":[{"seq":1,"path":"/tmp/ckpt.safetensors"}]})",
             wb_detail, wb_stream) &&
             wb_detail.is_terminal() && wb_stream.log_lines.size() == 1 &&
             wb_stream.metric_lines.size() == 1 && wb_stream.checkpoint_paths.size() == 1,
         "parse workbench job detail stream");

  expect(rp::dashboard::json_lite::parse(
             build_workbench_job_payload("solver", "vrp_1", false, 0, true, {"list"}), v) &&
             v.string_or("kind") == "solver" && v.string_or("name") == "vrp_1",
         "workbench job launch payload");

  // M-UX-27 (#557): 4-source unified join on (provider, native_id), capabilities,
  // waiting_for_history reconciliation, and 2x-validated pre-GPU resource estimate.
  {
    const std::string shared_id = "cccccccccccccccccccccccccccccccc";
    std::vector<UnifiedJobRecord> art_u;
    expect(parse_artlab_unified_json(
               R"({"jobs":[
                 {"id":"cccccccccccccccccccccccccccccccc","workflow":"portrait.v1","asset_id":"char.a","status":"pending","created":"2026-12-30T10:00:00Z"},
                 {"id":"cccccccccccccccccccccccccccccccc","workflow":"portrait.v1","asset_id":"char.a","status":"kept","created":"2026-12-30T10:00:00Z"}
               ]})",
               art_u) &&
               art_u.size() == 2,
           "parse artlab unified json");

    std::vector<UnifiedJobRecord> pipe_u;
    expect(parse_pipeline_unified_json(
               R"({"jobs":[
                 {"id":"cccccccccccccccccccccccccccccccc","kind":"extract","state":"running","created":"2026-12-30T10:01:00Z","gpu_request":{"count":1,"vram_gb":8},"progress":0.5,"status_text":"5/10"}
               ]})",
               pipe_u) &&
               pipe_u.size() == 1 && pipe_u[0].can_cancel && !pipe_u[0].can_retry,
           "parse pipeline unified json");

    std::vector<UnifiedJobRecord> wb_u;
    expect(parse_workbench_unified_json(
               R"({"runs":[
                 {"id":"0123456789abcdef","kind":"train","name":"lora_q","status":"waiting_gpu","gpu":true,"gpu_slot":0,"created_at":"2026-12-30T10:02:00Z"},
                 {"id":"fedcba9876543210","kind":"comfyui","name":"hero_c","status":"failed","gpu":true,"gpu_slot":0,"created_at":"2026-12-30T10:03:00Z",
                  "dry_run":false,"workflow":"hero.json","overrides":["seed=41"]}
               ]})",
               wb_u) &&
               wb_u.size() == 2,
           "parse workbench unified json");

    std::vector<UnifiedJobRecord> res_u;
    expect(parse_research_unified_json(
               R"({"jobs":[
                 {"id":"dddddddddddddddddddddddddddddddd","status":"running","name":"exp_1","request":{"kind":"style_lab","run":"exp_1","shots":"t1"}}
               ]})",
               res_u) &&
               res_u.size() == 1 && res_u[0].can_cancel && !res_u[0].can_retry,
           "parse research unified json");

    std::vector<UnifiedJobRecord> all_in;
    all_in.insert(all_in.end(), art_u.begin(), art_u.end());
    all_in.insert(all_in.end(), pipe_u.begin(), pipe_u.end());
    all_in.insert(all_in.end(), wb_u.begin(), wb_u.end());
    all_in.insert(all_in.end(), res_u.begin(), res_u.end());

    // <5 peak samples -> pre-GPU estimate hidden.
    std::vector<PeakRunSample> four_peaks = {
        {"train", 8500.0, 0.0, 30.0},
        {"train", 9000.0, 0.0, 31.0},
        {"train", 9200.0, 0.0, 32.0},
        {"train", 9500.0, 0.0, 33.0},
    };
    const auto joined_under = join_and_reconcile_jobs({}, all_in, {}, four_peaks);
    expect(joined_under.size() == 5,
           "4 sources joined on (provider, native_id) deduplicate artlab dupes and preserve shared_id across providers");
    for (const auto& r : joined_under) {
      if (r.provider == "artlab") {
        expect(r.normalized_state == "done" && !r.can_cancel && !r.can_retry,
               "artlab is read-only and merged kept over pending");
      }
      if (r.native_id == "0123456789abcdef") {
        expect(!r.resource_estimate.has_value(), "estimate hidden when <5 peak runs");
      }
    }

    // >=5 peak samples within 2x -> pre-GPU estimate visible on waiting_gpu job.
    std::vector<PeakRunSample> five_good = four_peaks;
    five_good.push_back({"train", 9800.0, 0.0, 34.0});
    const auto joined_good = join_and_reconcile_jobs({}, all_in, {}, five_good);
    bool saw_est = false;
    for (const auto& r : joined_good) {
      if (r.native_id == "0123456789abcdef") {
        expect(r.resource_estimate.has_value() && r.resource_estimate->visible &&
                   r.resource_estimate->within_2x && r.resource_estimate->sample_count == 5,
               "pre-GPU estimate shown when >=5 runs within 2x");
        saw_est = true;
      } else {
        expect(!r.resource_estimate.has_value(),
               "running/terminal jobs do not show pre-GPU advisory estimate");
      }
    }
    expect(saw_est, "saw pre-GPU advisory estimate");

    // Outside 2x over 5 runs -> automatically removed/hidden.
    std::vector<PeakRunSample> five_bad = {
        {"train", 9000.0, 9000.0, 30.0},
        {"train", 9100.0, 9000.0, 30.0},
        {"train", 9200.0, 9000.0, 30.0},
        {"train", 9300.0, 9000.0, 30.0},
        {"train", 21000.0, 9000.0, 60.0},  // 2.33x > 2.0x
    };
    const auto joined_bad = join_and_reconcile_jobs({}, all_in, {}, five_bad);
    for (const auto& r : joined_bad) {
      if (r.native_id == "0123456789abcdef") {
        expect(!r.resource_estimate.has_value(),
               "estimate removed automatically when outside 2x over 5 runs");
      }
    }

    // waiting_for_history -> late success without duplicate submission.
    UnifiedJobRecord active_gen;
    active_gen.provider = "workbench";
    active_gen.native_id = "1122334455667788";
    active_gen.kind = "comfyui";
    active_gen.title = "gen_1";
    active_gen.native_status = "running";
    active_gen.normalized_state = "running";
    active_gen.can_cancel = true;
    active_gen.cancel_endpoint = "/workbench/runs/1122334455667788/stop";
    active_gen.gpu = true;

    const auto poll1 = join_and_reconcile_jobs({}, {active_gen});
    const auto poll2 = join_and_reconcile_jobs(poll1, {}, {}, {}, {"workbench"}, 3);
    expect(poll2.size() == 1 && poll2[0].normalized_state == "waiting_for_history" &&
               !poll2[0].can_retry && !poll2[0].can_cancel,
           "interrupted/missing active generation enters waiting_for_history with no retry");

    const auto poll3 = join_and_reconcile_jobs(
        poll2, {}, {HistoryEntry{"workbench", "1122334455667788", "done", ""}}, {}, {}, 3);
    expect(poll3.size() == 1 && poll3[0].normalized_state == "done" &&
               poll3[0].reconciled_from_history && !poll3[0].can_retry,
           "late history replaces waiting_for_history in-place with no second submission");

    auto ordinary = poll3[0];
    ordinary.native_id = "ordinary";
    ordinary.reconciled_from_history = false;
    const auto gap = join_and_reconcile_jobs({poll3[0], ordinary}, {});
    expect(gap.size() == 1 && gap[0].native_id == active_gen.native_id &&
               gap[0].normalized_state == "done" && gap[0].reconciled_from_history,
           "only the history-confirmed success survives an empty snapshot");
    const auto after_gap = join_and_reconcile_jobs(gap, poll1);
    expect(after_gap.size() == 1 && after_gap[0].normalized_state == "done" &&
               after_gap[0].reconciled_from_history && !after_gap[0].can_cancel &&
               after_gap[0].cancel_endpoint.empty() && !after_gap[0].can_retry,
           "a stale running refresh after an empty snapshot cannot reopen a successful run");

    const HistoryEntry completed{"workbench", active_gen.native_id, "completed", ""};
    const auto cached = join_and_reconcile_jobs(poll2, poll1);
    const auto delayed = join_and_reconcile_jobs(cached, poll1, {completed});
    expect(delayed.size() == 1 && delayed[0].normalized_state == "done" &&
               delayed[0].reconciled_from_history && !delayed[0].can_cancel,
           "a cached running reply between interruption and history cannot hide success");
    for (const auto& snapshot : {std::vector<UnifiedJobRecord>{}, poll1, poll2}) {
      const auto finished = join_and_reconcile_jobs(poll2, snapshot, {completed});
      expect(finished.size() == 1 && finished[0].normalized_state == "done" &&
                 finished[0].reconciled_from_history && !finished[0].can_retry &&
                 !finished[0].can_cancel && finished[0].cancel_endpoint.empty(),
             "completed history wins over missing, stale running and explicit waiting rows");
    }

    UnifiedJobRecord stale = active_gen;
    stale.can_retry = true;
    stale.retry_endpoint = "/workbench/runs";
    stale.retry_payload_json = R"({"kind":"train","dry_run":true})";
    for (const auto* status : {"failed", "lost"}) {
      stale.normalized_state = stale.native_status = status;
      const auto confirmed = join_and_reconcile_jobs(poll3, {stale});
      expect(confirmed.size() == 1 && confirmed[0].normalized_state == "done" &&
                 confirmed[0].reconciled_from_history && !confirmed[0].can_retry &&
                 confirmed[0].retry_endpoint.empty(),
             "stale terminal states cannot offer Retry for a successful workbench run");
    }

    // The widget rebuilds the entire table for each provider's reply. A cached
    // interruption must not undo the preceding history result on the next rebuild.
    std::vector<UnifiedJobRecord> waiting;
    expect(parse_pipeline_unified_json(R"({"jobs":[
               {"id":"same","state":"waiting_for_history"},
               {"id":"same","state":"running"}
             ]})", waiting) && waiting.size() == 2 &&
               waiting[0].is_waiting_for_history() && !waiting[0].can_cancel &&
               waiting[0].cancel_endpoint.empty(),
           "explicit pipeline history wait has no cancel action");
    const auto held = join_and_reconcile_jobs({}, waiting);
    expect(held.size() == 1 && held[0].is_waiting_for_history(),
           "a duplicate running observation does not override the wait");
    const auto resolved = join_and_reconcile_jobs(
        held, waiting, {HistoryEntry{"pipeline", "same", "succeeded", ""}});
    const auto refreshed = join_and_reconcile_jobs(resolved, waiting);
    expect(refreshed.size() == 1 && refreshed[0].normalized_state == "done" &&
               refreshed[0].reconciled_from_history && !refreshed[0].can_cancel &&
               !refreshed[0].can_retry,
           "cached provider rows cannot reopen a successful generation");

    std::vector<UnifiedJobRecord> final_rows;
    expect(parse_pipeline_unified_json(R"({"jobs":[{"id":"same","state":"done"}]})", final_rows),
           "parse a completed pipeline job");
    const auto late = join_and_reconcile_jobs(held, final_rows);
    expect(late.size() == 1 && late[0].normalized_state == "done" &&
               late[0].reconciled_from_history && !late[0].can_cancel,
           "a direct completion also replaces the waiting row without a cancel button");
    const auto repeated = join_and_reconcile_jobs(late, final_rows);
    const auto after_cached_wait = join_and_reconcile_jobs(repeated, waiting);
    expect(after_cached_wait.size() == 1 && after_cached_wait[0].normalized_state == "done" &&
               after_cached_wait[0].reconciled_from_history &&
               after_cached_wait[0].history_polls_waited == held[0].history_polls_waited,
           "repeated done replies preserve reconciliation across a later cached wait");

    std::vector<UnifiedJobRecord> read_only;
    expect(parse_workbench_unified_json(R"({"runs":[
               {"id":"stopping","status":"stopping"},
               {"id":"unknown","status":"unrecognized"}
             ]})", read_only) && read_only.size() == 2 &&
               !read_only[0].can_cancel && !read_only[1].can_cancel,
           "stopping and unfamiliar states do not advertise cancellation");
    const auto lost = join_and_reconcile_jobs(poll2, {}, {}, {}, {}, 2);
    expect(lost.size() == 1 && lost[0].normalized_state == "lost" &&
               !lost[0].can_retry && lost[0].retry_endpoint.empty(),
           "a disappeared workbench run cannot be retried with an empty submission");
    const auto online_rows = join_and_reconcile_jobs({}, wb_u);
    expect(online_rows.size() == 2 && !online_rows[0].can_retry &&
               online_rows[0].retry_payload_json.empty() && online_rows[0].retry_endpoint.empty() &&
               online_rows[1].can_cancel,
           "workbench summaries retain Cancel without inventing a dry-run retry");
    std::vector<UnifiedJobRecord> aggregate;
    expect(parse_unified_jobs_json(R"({"jobs":[
               {"provider":"workbench","native_id":"abc","state":"failed",
                "can_retry":true,"retry_endpoint":"/workbench/runs"}
             ]})", aggregate) && aggregate.size() == 1 && !aggregate[0].can_retry &&
               aggregate[0].retry_endpoint.empty(),
           "a workbench retry endpoint without a request cannot replay a run");
    expect(parse_unified_jobs_json(R"({"jobs":[
               {"provider":"workbench","native_id":"abc","native_status":"stopping",
                "state":"running","can_cancel":true,"cancel_endpoint":"/workbench/runs/abc/stop"},
               {"provider":"workbench","native_id":"def","native_status":"running",
                "state":"running","can_cancel":true,"cancel_endpoint":"/workbench/runs/def/stop"}
             ]})", aggregate) && aggregate.size() == 2 && !aggregate[0].can_cancel &&
               aggregate[0].cancel_endpoint.empty() && aggregate[1].can_cancel,
           "aggregate cancellation requires a cancellable native state");
    aggregate[0].can_cancel = true;
    aggregate[0].cancel_endpoint = "/workbench/runs/abc/stop";
    const auto joined_aggregate = join_and_reconcile_jobs({}, aggregate);
    expect(joined_aggregate.size() == 2 && !joined_aggregate[0].can_cancel &&
               joined_aggregate[0].cancel_endpoint.empty() && joined_aggregate[1].can_cancel,
           "joining cached capability flags cannot restore Cancel for a stopping workbench run");

    const auto offline_rows = join_and_reconcile_jobs({}, all_in, {}, {}, {"pipeline", "workbench"});
    for (const auto& job : offline_rows) {
      if (job.provider == "pipeline" || job.provider == "workbench") {
        expect(!job.can_cancel && !job.can_retry && job.cancel_endpoint.empty() &&
                   job.retry_endpoint.empty(),
               "cached jobs from an offline provider offer no actions");
      }
    }

    // A prior prediction can be accurate even when the displayed median is not.
    five_bad.back().estimated_vram_mib = five_bad.back().peak_vram_mib;
    expect(!calibrate_resource_estimate("train", five_bad).visible,
           "the displayed estimate itself must be within 2x of each of the five logged peaks");
    five_good.back().kind.clear();
    expect(!calibrate_resource_estimate("train", five_good).visible,
           "an unclassified peak cannot complete a five-run calibration for a specific kind");
  }

  std::cout << "jobs_core_tests: ALL PASS\n";
  return 0;
}
