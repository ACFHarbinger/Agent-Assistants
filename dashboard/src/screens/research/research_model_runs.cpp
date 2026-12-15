#include "research_model.hpp"

#include <algorithm>
#include <cctype>
#include <charconv>
#include <cmath>
#include <cstdio>
#include <regex>
#include <set>
#include "core/json/json_lite.hpp"
#include "research_model_detail.hpp"




namespace rp::dashboard::research {
namespace jl = rp::dashboard::json_lite;

using namespace detail_research_model;


std::string run_agent_of(const RunSummary& run) {
  if (!trim(run.agent).empty()) return lower(trim(run.agent));
  static const std::string prefix = "_agent_";
  if (run.name.compare(0, prefix.size(), prefix) == 0) {
    const size_t end = run.name.find('_', prefix.size());
    if (end != std::string::npos && end > prefix.size()) {
      return run.name.substr(prefix.size(), end - prefix.size());
    }
  }
  return {};
}

std::vector<std::string> run_agents(const std::vector<RunSummary>& runs) {
  std::set<std::string> agents;
  bool other = false;
  for (const auto& r : runs) {
    const std::string a = run_agent_of(r);
    if (a.empty()) other = true;
    else agents.insert(a);
  }
  std::vector<std::string> out(agents.begin(), agents.end());
  if (other) out.push_back("(other)");
  return out;
}

std::vector<RunSummary> filter_runs(const std::vector<RunSummary>& runs, const RunFilter& filter) {
  std::vector<RunSummary> out;
  for (const auto& r : runs) {
    if (!filter.agent.empty()) {
      const std::string a = run_agent_of(r);
      if (filter.agent == "(other)") {
        if (!a.empty()) continue;
      } else if (a != lower(filter.agent)) {
        continue;
      }
    }
    if (!filter.text.empty() &&
        !contains_ci(r.name + "\n" + r.change + "\n" + r.base, filter.text)) {
      continue;
    }
    if (!sig_matches(r.sig, filter.sig)) continue;
    out.push_back(r);
  }
  return out;
}

void sort_runs_newest_first(std::vector<RunSummary>& runs) {
  std::stable_sort(runs.begin(), runs.end(), [](const RunSummary& a, const RunSummary& b) {
    if (a.mtime != b.mtime) return a.mtime > b.mtime;
    return a.name < b.name;
  });
}

std::optional<MetricPair> RunDetail::metric(std::string_view split, std::string_view name) const {
  auto it = scores.find(std::string(split));
  if (it == scores.end()) return std::nullopt;
  for (const auto& kv : it->second) {
    if (kv.first == name) return kv.second;
  }
  return std::nullopt;
}

std::optional<double> RunDetail::shot_delta(std::string_view split, std::string_view file) const {
  auto it = shot_deltas.find(std::string(split));
  if (it == shot_deltas.end()) return std::nullopt;
  auto f = it->second.find(std::string(file));
  if (f == it->second.end()) return std::nullopt;
  return f->second;
}

bool parse_run_detail_json(std::string_view json, RunDetail& out, std::string* error) {
  jl::Value root;
  if (!parse_root(json, root, error)) return false;
  if (!root.is_object()) {
    if (error) *error = "run is not an object";
    return false;
  }
  out = RunDetail{};
  out.name = str_or_empty(root, "name");
  out.change = str_or_empty(root, "change");
  out.base = str_or_empty(root, "base");
  out.shots = str_or_empty(root, "shots");
  if (const auto* cfg = root.find("config"); cfg && !cfg->is_null()) {
    pretty_into(out.config_json, *cfg, 0);
  }
  if (const auto* sc = root.find("scores"); sc && sc->is_object()) {
    for (const auto& split : sc->obj_val) {
      if (!split.second.is_object()) continue;
      auto& list = out.scores[split.first];
      for (const auto& m : split.second.obj_val) {
        MetricPair p;
        if (m.second.is_array()) {
          if (m.second.arr_val.size() >= 2) {
            p.base = opt_number(&m.second.arr_val[0]);
            p.value = opt_number(&m.second.arr_val[1]);
          } else if (m.second.arr_val.size() == 1) {
            p.value = opt_number(&m.second.arr_val[0]);
          }
        } else if (m.second.is_number()) {
          p.value = m.second.double_val;  // score JSON fallback: no base
        } else {
          continue;
        }
        list.emplace_back(m.first, p);
      }
    }
  }
  if (const auto* sd = root.find("shot_deltas"); sd && sd->is_object()) {
    for (const auto& split : sd->obj_val) {
      if (!split.second.is_object()) continue;
      auto& m = out.shot_deltas[split.first];
      for (const auto& kv : split.second.obj_val) {
        if (kv.second.is_number()) m[kv.first] = kv.second.double_val;
      }
    }
  }
  out.images = string_array(root.find("images"));
  out.full16 = string_array(root.find("full16"));
  out.base_images = string_array(root.find("base_images"));
  if (const auto* og = root.find("og"); og && og->is_object()) {
    for (const auto& kv : og->obj_val) {
      if (kv.second.is_string()) out.og.emplace_back(kv.first, kv.second.str_val);
    }
  }
  if (const auto* t1 = root.find("t1"); t1 && t1->is_object()) {
    for (const auto& kv : t1->obj_val) {
      if (kv.second.is_bool()) out.t1[kv.first] = kv.second.bool_val;
    }
  }
  out.notes = string_array(root.find("notes"));
  out.graphs = string_array(root.find("graphs"));
  out.base_via = str_or_empty(root, "base_via");
  out.significance = parse_significance(root.find("significance"));
  if (const auto* extra = root.find("extra"); extra && extra->is_object()) {
    out.extra.dev = parse_extra_split(extra->find("dev"));
    out.extra.eval = parse_extra_split(extra->find("eval"));
    out.extra.present = out.extra.dev.present || out.extra.eval.present;
  }
  out.slot = parse_slot(root.find("slot"));
  out.base_slot = parse_slot(root.find("base_slot"));
  out.slot_warning = str_or_empty(root, "slot_warning");
  out.base_rebased = str_or_empty(root, "base_rebased");
  out.scored_dev = parse_coverage(root.find("scored"), "dev");
  out.scored_eval = parse_coverage(root.find("scored"), "eval");
  return true;
}

std::vector<std::string> metric_order(const RunDetail& detail) {
  static const std::vector<std::string> known = {"composite_score", "dino_style_cos",
                                                 "dino_cos", "siglip_cos", "cel_low_zdist"};
  std::vector<std::string> out;
  std::set<std::string> present;
  for (const auto& split : detail.scores) {
    for (const auto& kv : split.second) present.insert(kv.first);
  }
  for (const auto& k : known) {
    if (present.count(k)) out.push_back(k);
  }
  for (const auto& split : detail.scores) {
    for (const auto& kv : split.second) {
      if (std::find(out.begin(), out.end(), kv.first) == out.end()) out.push_back(kv.first);
    }
  }
  return out;
}

bool metric_higher_is_better(std::string_view metric) {
  return metric != "cel_low_zdist";
}

DeltaTone metric_delta_tone(std::string_view metric, std::optional<double> delta) {
  if (delta && !metric_higher_is_better(metric)) delta = -*delta;
  return delta_tone(delta);
}

const char* image_set_param(ImageSet set) {
  switch (set) {
    case ImageSet::Run: return "run";
    case ImageSet::Full16: return "full16";
    case ImageSet::Base: return "base";
    case ImageSet::Og: return "og";
    case ImageSet::None: break;
  }
  return "";
}

std::string shot_file(std::string_view shot, int seed) {
  return std::string(shot) + "_s" + std::to_string(seed) + ".png";
}


ImageRef run_image_for(const RunDetail& run, std::string_view shot, int seed) {
  const std::string f = shot_file(shot, seed);
  if (has(run.images, f)) return {ImageSet::Run, f};
  if (has(run.full16, f)) return {ImageSet::Full16, f};
  return {};
}

ImageRef base_image_for(const RunDetail& run, std::string_view shot, int seed) {
  const std::string f = shot_file(shot, seed);
  if (has(run.base_images, f)) return {ImageSet::Base, f};
  return {};
}

ImageRef og_image_for(const RunDetail& run, std::string_view shot) {
  for (const auto& kv : run.og) {
    if (kv.first == shot) return {ImageSet::Og, kv.first};
  }
  return {};
}

std::optional<ShotSeed> parse_shot_file(std::string_view file) {
  static const std::string_view ext = ".png";
  if (file.size() <= ext.size() || file.substr(file.size() - ext.size()) != ext) return std::nullopt;
  const std::string_view stem = file.substr(0, file.size() - ext.size());
  const size_t cut = stem.rfind("_s");
  if (cut == std::string_view::npos || cut == 0) return std::nullopt;
  const std::string_view digits = stem.substr(cut + 2);
  if (digits.empty() || digits.size() > 9) return std::nullopt;
  int seed = 0;
  for (char c : digits) {
    if (c < '0' || c > '9') return std::nullopt;
    seed = seed * 10 + (c - '0');
  }
  return ShotSeed{std::string(stem.substr(0, cut)), seed};
}

std::vector<int> seeds_for(const RunDetail& run) {
  std::set<int> seeds;
  for (const auto* list : {&run.images, &run.full16}) {
    for (const auto& f : *list) {
      if (const auto ss = parse_shot_file(f)) seeds.insert(ss->seed);
    }
  }
  if (seeds.empty()) {
    for (const auto& f : run.base_images) {
      if (const auto ss = parse_shot_file(f)) seeds.insert(ss->seed);
    }
  }
  if (seeds.empty()) return run_seeds();
  return std::vector<int>(seeds.begin(), seeds.end());
}

std::vector<std::string> other_images(const RunDetail& run) {
  std::vector<std::string> out;
  for (const auto* list : {&run.images, &run.full16}) {
    for (const auto& f : *list) {
      if (!parse_shot_file(f) && !has(out, f)) out.push_back(f);
    }
  }
  return out;
}

std::vector<std::string> shots_for(const RunDetail& run) {
  std::vector<std::string> out;
  std::vector<std::string> in_files;  // shots named by any image, first-seen order
  for (const auto* list : {&run.images, &run.full16, &run.base_images}) {
    for (const auto& f : *list) {
      const auto ss = parse_shot_file(f);
      if (ss && !has(in_files, ss->shot)) in_files.push_back(ss->shot);
    }
  }
  auto mentioned = [&run, &in_files](const std::string& shot) {
    for (const auto& kv : run.og) {
      if (kv.first == shot) return true;
    }
    return has(in_files, shot);
  };
  for (const auto& s : dev_shots()) {
    if (mentioned(s)) out.push_back(s);
  }
  for (const auto& kv : run.og) {
    if (std::find(out.begin(), out.end(), kv.first) == out.end()) out.push_back(kv.first);
  }
  std::sort(in_files.begin(), in_files.end());
  for (const auto& s : in_files) {
    if (!has(out, s)) out.push_back(s);
  }
  return out;
}

std::string url_encode_component(std::string_view text) {
  static const char* hex = "0123456789ABCDEF";
  std::string out;
  for (unsigned char c : text) {
    if (std::isalnum(c) || c == '-' || c == '_' || c == '.' || c == '~') {
      out.push_back(static_cast<char>(c));
    } else {
      out.push_back('%');
      out.push_back(hex[c >> 4]);
      out.push_back(hex[c & 15]);
    }
  }
  return out;
}

std::string image_route(std::string_view run_name, const ImageRef& ref) {
  if (ref.set == ImageSet::None || ref.file.empty()) return {};
  return "/research/runs/" + url_encode_component(run_name) +
         "/image?file=" + url_encode_component(ref.file) + "&set=" + image_set_param(ref.set);
}

std::string t1_put_body_json(const std::map<std::string, bool>& checks) {
  std::vector<std::pair<std::string, jl::Value>> f;
  for (const auto& kv : checks) f.emplace_back(kv.first, jl::Value::boolean(kv.second));
  return jl::dump(jl::Value::object(std::move(f)));
}

// --- launch -----------------------------------------------------------------

std::string launch_run_dir(const LaunchForm& form) {
  const std::string agent = lower(trim(form.agent));
  const std::string name = trim(form.name);
  if (agent.empty()) return name;
  return "_agent_" + agent + "_" + name;
}

std::string normalize_shots(std::string_view shots) {
  const std::string t = lower(trim(shots));
  if (t.empty() || t == "all") return "all";
  std::vector<std::string> parts;
  size_t start = 0;
  while (start <= t.size()) {
    size_t comma = t.find(',', start);
    if (comma == std::string::npos) comma = t.size();
    std::string p = trim(std::string_view(t).substr(start, comma - start));
    if (!p.empty() && std::find(parts.begin(), parts.end(), p) == parts.end()) parts.push_back(p);
    start = comma + 1;
  }
  // Canonical shot order.
  std::vector<std::string> out;
  for (const auto& s : dev_shots()) {
    if (std::find(parts.begin(), parts.end(), s) != parts.end()) out.push_back(s);
  }
  for (const auto& p : parts) {
    if (std::find(out.begin(), out.end(), p) == out.end()) out.push_back(p);
  }
  std::string joined;
  for (size_t i = 0; i < out.size(); ++i) {
    if (i) joined += ",";
    joined += out[i];
  }
  return joined;
}

std::string validate_launch(const LaunchForm& form, const std::vector<std::string>& existing_runs) {
  static const std::regex name_re("^[A-Za-z0-9][A-Za-z0-9_-]{0,63}$");
  static const std::regex agent_re("^[a-z][a-z0-9_-]{0,31}$");
  const std::string name = trim(form.name);
  if (name.empty()) return "Name is required (e.g. g_cfg30b).";
  if (!std::regex_match(name, name_re)) {
    return "Name may use letters, digits, '_' and '-' only (max 64), starting with a letter or digit.";
  }
  const std::string agent = lower(trim(form.agent));
  if (agent.empty()) return "Agent is required (e.g. claude).";
  if (!std::regex_match(agent, agent_re)) return "Agent must be lowercase letters, digits, '_' or '-'.";
  if (trim(form.base).empty()) return "Pick a base run.";
  if (trim(form.base) == "_claude_lab") return "_claude_lab is the helper folder, not a run.";
  const std::string shots = normalize_shots(form.shots);
  if (shots != "all") {
    size_t start = 0;
    while (start <= shots.size()) {
      size_t comma = shots.find(',', start);
      if (comma == std::string::npos) comma = shots.size();
      const std::string s = shots.substr(start, comma - start);
      const auto& known = dev_shots();
      if (std::find(known.begin(), known.end(), s) == known.end()) {
        return "Unknown shot '" + s + "'. Use `all` or dev shot names such as dev3_gym.";
      }
      start = comma + 1;
    }
  }
  if (trim(form.edit).empty()) {
    return "Edit expression is required (Python with d, w, add_pos, add_neg, rep).";
  }
  const std::string dir = launch_run_dir(form);
  for (const auto& r : existing_runs) {
    if (r == dir) return "A run named " + dir + " already exists. Pick a new name.";
  }
  return {};
}

std::string launch_body_json(const LaunchForm& form) {
  std::vector<std::pair<std::string, jl::Value>> f;
  put(f, "name", trim(form.name));
  put(f, "agent", lower(trim(form.agent)));
  put(f, "base", trim(form.base));
  put(f, "shots", normalize_shots(form.shots));
  put(f, "edit", trim(form.edit));
  // Optional flags: sent only when ticked, so the body is unchanged otherwise.
  if (form.rebase) f.emplace_back("rebase", jl::Value::boolean(true));
  if (form.extra) f.emplace_back("extra", jl::Value::boolean(true));
  return jl::dump(jl::Value::object(std::move(f)));
}


bool parse_job_json(std::string_view json, LaunchJob& out, std::string* error) {
  jl::Value root;
  if (!parse_root(json, root, error)) return false;
  const jl::Value* j = root.find("job");
  if (!j) j = &root;
  if (!parse_job_value(*j, out)) {
    if (error) *error = "missing job";
    return false;
  }
  return true;
}

bool parse_jobs_json(std::string_view json, std::vector<LaunchJob>& out, std::string* error) {
  jl::Value root;
  if (!parse_root(json, root, error)) return false;
  const jl::Value* arr = root.is_array() ? &root : root.find("jobs");
  if (!arr || !arr->is_array()) {
    if (error) *error = "missing jobs array";
    return false;
  }
  out.clear();
  for (const auto& j : arr->arr_val) {
    LaunchJob job;
    if (parse_job_value(j, job)) out.push_back(std::move(job));
  }
  return true;
}

bool job_is_terminal(std::string_view status) {
  return status == "done" || status == "failed" || status == "cancelled";
}

std::string launch_error_text(int http_status, std::string_view body) {
  const std::string msg = server_error_message(body);
  if (http_status == 503) {
    std::string out = "ComfyUI is down. Start ComfyUI, then launch again.";
    if (!msg.empty()) out += " (" + msg + ")";
    return out;
  }
  if (http_status == 0) {
    return "Control server unreachable" + (msg.empty() ? std::string(".") : ": " + msg);
  }
  if (!msg.empty()) return "HTTP " + std::to_string(http_status) + ": " + msg;
  return "HTTP " + std::to_string(http_status);
}

}  // namespace rp::dashboard::research
