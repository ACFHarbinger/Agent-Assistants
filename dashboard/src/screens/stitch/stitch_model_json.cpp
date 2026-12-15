#include "stitch_model.hpp"

#include <algorithm>
#include <cctype>
#include <set>

#include "stitch_model_detail.hpp"

namespace rp::dashboard::stitch {

StitchResult StitchResult::from_json(const JsonValue& v) {
    StitchResult r;
    if (const auto* f = v.find("output_path")) r.output_path = f->as_string();
    if (const auto* f = v.find("n")) r.n = static_cast<int>(f->as_int(0));
    if (const auto* f = v.find("poses_path")) r.poses_path = f->as_string();
    if (const auto* f = v.find("match_graph_path")) r.match_graph_path = f->as_string();
    if (const auto* f = v.find("adjustments_path")) r.adjustments_path = f->as_string();
    if (const auto* f = v.find("engine_used")) r.engine_used = f->as_string();
    if (const auto* f = v.find("mode")) r.mode = f->as_string();
    if (const auto* f = v.find("width")) r.width = static_cast<int>(f->as_int(0));
    if (const auto* f = v.find("height")) r.height = static_cast<int>(f->as_int(0));
    if (const auto* f = v.find("input_count")) r.input_count = static_cast<int>(f->as_int(0));
    return r;
}

bool StitchJobRecord::is_terminal() const {
    const std::string s = to_lower(state);
    return s == "succeeded" || s == "failed" || s == "cancelled" || s == "interrupted";
}

StitchJobRecord StitchJobRecord::from_json(const JsonValue& v) {
    StitchJobRecord rec;
    if (const auto* f = v.find("id")) rec.id = f->as_string();
    if (const auto* f = v.find("kind")) rec.kind = f->as_string();
    if (const auto* f = v.find("state")) rec.state = f->as_string();
    if (const auto* f = v.find("created")) rec.created = f->as_string();
    if (const auto* f = v.find("started")) rec.started = f->as_string();
    if (const auto* f = v.find("finished")) rec.finished = f->as_string();
    if (const auto* f = v.find("error")) rec.error = f->as_string();
    if (const auto* f = v.find("progress"); f && f->is_number()) rec.progress = f->as_double(-1.0);
    if (const auto* f = v.find("status_text")) rec.status_text = f->as_string();
    if (const auto* res = v.find("result"); res && res->is_object()) {
        StitchResult sr = StitchResult::from_json(*res);
        if (!sr.output_path.empty()) rec.result = std::move(sr);
    }
    return rec;
}

JsonValue build_stitch_job_body(const StitchFormState& state) {
    JsonObject payload;
    JsonArray inputs;
    for (const auto& item : state.inputs) {
        const std::string clean = trim(item.path);
        if (!clean.empty()) inputs.emplace_back(clean);
    }
    payload["inputs"] = JsonValue(std::move(inputs));
    payload["mode"] = to_string(state.mode);
    payload["spacing"] = std::max(0, state.spacing);
    payload["alignment"] = to_string(state.alignment);
    payload["gif_ms"] = std::max(10, state.gif_ms);
    payload["pan_engine"] = to_string(state.pan_engine);
    payload["pan_mode"] = to_string(state.pan_mode);
    if (is_default_out_dir_placeholder(state.out_dir)) {
        payload["out_dir"] = nullptr;
    } else {
        payload["out_dir"] = trim(state.out_dir);
    }
    payload["stem"] = sanitize_stem(state.stem);
    payload["catalog"] = state.catalog;
    payload["content_tier"] = to_string(state.content_tier);

    if (state.mode == StitchMode::Grid) {
        if (state.grid_rows.has_value() && *state.grid_rows > 0) {
            payload["grid_rows"] = *state.grid_rows;
        }
        if (state.grid_cols.has_value() && *state.grid_cols > 0) {
            payload["grid_cols"] = *state.grid_cols;
        }
    }

    JsonObject body;
    body["kind"] = "stitch";
    body["payload"] = JsonValue(std::move(payload));
    return JsonValue(std::move(body));
}

}  // namespace rp::dashboard::stitch
