#include "stitch_model.hpp"

#include <algorithm>
#include <cctype>
#include <set>

#include "stitch_model_detail.hpp"

namespace rp::dashboard::stitch {

bool is_supported_stitch_image_path(const std::string& path) {
    return is_synthetic_image_ext(path);
}

ParsedStitchInputs parse_stitch_inputs_param(const std::string& raw_or_hash) {
    ParsedStitchInputs out;
    std::string inputs_raw = trim(raw_or_hash);
    if (inputs_raw.empty()) return out;

    auto try_parse_json_inputs = [&](const std::string& text) -> bool {
        if (text.empty()) return false;
        if (text.front() == '[') {
            JsonValue parsed;
            if (!rp::dashboard::json_util::json_parse(text, parsed) || !parsed.is_array()) return false;
            out.explicit_selection = true;
            for (const auto& elem : *parsed.as_array()) {
                if (elem.is_string() && !trim(elem.as_string()).empty()) {
                    out.direct_paths.push_back(trim(elem.as_string()));
                }
            }
            return true;
        }
        if (text.front() == '{' && text.find("rp.selection_manifest.v1") != std::string::npos) {
            out.manifest_json = text;
            out.explicit_selection = true;
            return true;
        }
        return false;
    };

    if (try_parse_json_inputs(inputs_raw)) return out;

    if (inputs_raw.find('?') != std::string::npos || inputs_raw.rfind("inputs=", 0) == 0 ||
        inputs_raw.rfind("manifest_path=", 0) == 0 || inputs_raw.rfind("manifest_json=", 0) == 0) {
        const size_t q = inputs_raw.find('?');
        const std::string qs = (q == std::string::npos) ? inputs_raw : inputs_raw.substr(q + 1);
        inputs_raw.clear();
        size_t pos = 0;
        while (pos <= qs.size()) {
            size_t amp = qs.find('&', pos);
            std::string kv = (amp == std::string::npos) ? qs.substr(pos) : qs.substr(pos, amp - pos);
            size_t eq = kv.find('=');
            if (eq != std::string::npos) {
                const std::string key = to_lower(rp::dashboard::json_util::url_decode(kv.substr(0, eq)));
                const std::string val = rp::dashboard::json_util::url_decode(kv.substr(eq + 1));
                if (key == "inputs") inputs_raw = trim(val);
                else if (key == "manifest_path") { out.manifest_path = trim(val); out.explicit_selection = true; }
                else if (key == "manifest_json") { out.manifest_json = trim(val); out.explicit_selection = true; }
                else if (key == "mode") {
                    const std::string low_val = to_lower(trim(val));
                    if (low_val == "append" || low_val == "replace") {
                        out.append = (low_val == "append");
                    } else {
                        out.mode = parse_stitch_mode(val);
                    }
                } else if (key == "input_mode" || key == "append") {
                    if (auto app = parse_append_flag(val)) out.append = *app;
                } else if (key == "replace") {
                    if (auto rep = parse_append_flag(val)) out.append = !*rep;
                }
            }
            if (amp == std::string::npos) break;
            pos = amp + 1;
        }
    }

    if (!out.manifest_path.empty() || !out.manifest_json.empty()) return out;
    if (inputs_raw.empty() || try_parse_json_inputs(inputs_raw)) return out;

    const size_t colon = inputs_raw.find(':');
    if (colon != std::string::npos && colon > 1) {
        const std::string left = trim(inputs_raw.substr(0, colon));
        const std::string right = trim(inputs_raw.substr(colon + 1));
        if (is_run_id_token(left)) {
            out.extract_run_id = left;
            size_t start = 0;
            while (start <= right.size()) {
                size_t comma = right.find(',', start);
                std::string tok = trim((comma == std::string::npos) ? right.substr(start)
                                                                    : right.substr(start, comma - start));
                if (!tok.empty() && tok != "*") out.frame_ids.push_back(tok);
                if (comma == std::string::npos) break;
                start = comma + 1;
            }
            out.explicit_selection = !out.frame_ids.empty();
            return out;
        }
    }

    size_t start = 0;
    while (start <= inputs_raw.size()) {
        size_t comma = inputs_raw.find(',', start);
        std::string p = trim((comma == std::string::npos) ? inputs_raw.substr(start)
                                                          : inputs_raw.substr(start, comma - start));
        if (!p.empty() && is_supported_stitch_image_path(p)) out.direct_paths.push_back(p);
        if (comma == std::string::npos) break;
        start = comma + 1;
    }
    return out;
}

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
    JsonArray frame_metadata;
    for (const auto& item : state.inputs) {
        const std::string clean = trim(item.path);
        if (clean.empty() || !item.role_registration) continue;
        inputs.emplace_back(clean);
        JsonObject meta;
        meta["path"] = clean;
        meta["shot_id"] = item.shot_id;
        meta["hold_id"] = item.hold_id;
        meta["cut_barrier"] = item.cut_barrier;
        meta["registration"] = item.role_registration;
        meta["composite"] = item.role_composite;
        meta["bridge"] = item.role_registration && !item.role_composite;
        frame_metadata.emplace_back(JsonValue(std::move(meta)));
    }
    payload["inputs"] = JsonValue(std::move(inputs));
    payload["frame_metadata"] = JsonValue(std::move(frame_metadata));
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
