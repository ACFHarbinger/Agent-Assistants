#pragma once

#include "research_model.hpp"
#include <algorithm>
#include <cctype>
#include <charconv>
#include <cmath>
#include <cstdio>
#include <regex>
#include <set>
#include "core/json/json_lite.hpp"

namespace rp::dashboard::research {
namespace jl = rp::dashboard::json_lite;

namespace detail_research_model {


inline std::string lower(std::string_view s) {
  std::string out(s);
  std::transform(out.begin(), out.end(), out.begin(),
                 [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
  return out;
}

inline std::string trim(std::string_view s) {
  size_t b = 0;
  size_t e = s.size();
  while (b < e && std::isspace(static_cast<unsigned char>(s[b]))) ++b;
  while (e > b && std::isspace(static_cast<unsigned char>(s[e - 1]))) --e;
  return std::string(s.substr(b, e - b));
}

inline bool contains_ci(std::string_view hay, std::string_view needle) {
  if (needle.empty()) return true;
  return lower(hay).find(lower(needle)) != std::string::npos;
}

inline std::optional<double> opt_number(const jl::Value* v) {
  if (!v || !v->is_number()) return std::nullopt;
  return v->double_val;
}

inline std::optional<double> opt_number(const jl::Value& obj, std::string_view key) {
  return opt_number(obj.find(key));
}

inline std::string str_or_empty(const jl::Value& obj, std::string_view key) {
  const auto* v = obj.find(key);
  if (!v) return {};
  if (v->is_string()) return v->str_val;
  return {};
}

inline bool parse_root(std::string_view json, jl::Value& root, std::string* error) {
  if (!jl::parse(json, root)) {
    if (error) *error = "invalid JSON";
    return false;
  }
  return true;
}

inline ScoreCell parse_score_cell(const jl::Value* v) {
  ScoreCell c;
  if (!v || !v->is_object()) return c;
  c.present = true;
  c.value = opt_number(*v, "value");
  c.delta = opt_number(*v, "delta");
  c.text = str_or_empty(*v, "text");
  return c;
}

inline ScoreTriple parse_triple(const jl::Value* v) {
  ScoreTriple t;
  if (!v || !v->is_object()) return t;
  t.present = true;
  t.base = opt_number(*v, "base");
  t.value = opt_number(*v, "value");
  t.delta = opt_number(*v, "delta");
  if (!t.delta && t.base && t.value) t.delta = *t.value - *t.base;
  return t;
}

inline std::vector<std::string> string_array(const jl::Value* v) {
  std::vector<std::string> out;
  if (!v || !v->is_array()) return out;
  for (const auto& item : v->arr_val) {
    if (item.is_string()) out.push_back(item.str_val);
  }
  return out;
}

inline SlotInfo parse_slot(const jl::Value* v) {
  SlotInfo s;
  if (!v || !v->is_object()) return s;
  if (const auto* i = v->find("index"); i && i->is_number()) s.index = static_cast<int>(i->int_val);
  s.url = str_or_empty(*v, "url");
  if (const auto* c = v->find("cuda")) {
    if (c->is_string()) s.cuda = c->str_val;
    else if (c->is_number()) s.cuda = std::to_string(c->int_val);
  }
  s.render_mode = str_or_empty(*v, "render_mode");
  s.known = s.index.has_value() || !s.url.empty();
  return s;
}

inline SigLabel split_label(const jl::Value* splits, std::string_view split) {
  if (!splits || !splits->is_object()) return SigLabel::None;
  const SigLabel l = sig_label_from(str_or_empty(*splits, split));
  return l == SigLabel::Mixed ? SigLabel::None : l;
}

inline SigMetric parse_sig_metric(const jl::Value* v) {
  SigMetric m;
  if (!v || !v->is_object()) return m;
  m.n_images = static_cast<int>(v->int_or("n_images", 0));
  m.n_shots = static_cast<int>(v->int_or("n_shots", 0));
  m.delta = opt_number(*v, "delta");
  m.present = m.delta.has_value();
  if (const auto* ci = v->find("ci95"); ci && ci->is_array() && ci->arr_val.size() == 2) {
    m.ci_lo = opt_number(&ci->arr_val[0]);
    m.ci_hi = opt_number(&ci->arr_val[1]);
  }
  m.ci_excludes_zero = v->bool_or("ci_excludes_zero", false);
  m.shots_improved = static_cast<int>(v->int_or("shots_improved", 0));
  m.shots_worsened = static_cast<int>(v->int_or("shots_worsened", 0));
  m.shots_unchanged = static_cast<int>(v->int_or("shots_unchanged", 0));
  m.top_shot = str_or_empty(*v, "top_shot");
  m.top_shot_contrib = opt_number(*v, "top_shot_contrib");
  m.delta_without_top_shot = opt_number(*v, "delta_without_top_shot");
  m.one_shot_carries = v->bool_or("one_shot_carries", false);
  return m;
}

inline SigSplit parse_sig_split(const jl::Value* v) {
  SigSplit s;
  if (!v || !v->is_object()) return s;
  s.present = true;
  s.n_images = static_cast<int>(v->int_or("n_images", 0));
  s.n_changed = static_cast<int>(v->int_or("n_changed", 0));
  if (const auto* c = v->find("composite")) s.metrics.emplace_back("composite", parse_sig_metric(c));
  for (const auto& kv : v->obj_val) {
    // A metric block is an object that carries a delta; `noise`, `recon_err` are not.
    if (kv.first == "composite" || kv.first == "noise" || !kv.second.is_object()) continue;
    if (!kv.second.find("delta") && !kv.second.find("ci95")) continue;
    s.metrics.emplace_back(kv.first, parse_sig_metric(&kv.second));
  }
  if (const auto* n = v->find("noise"); n && n->is_object()) {
    const SigLabel l = sig_label_from(str_or_empty(*n, "label"));
    s.label = l == SigLabel::Mixed ? SigLabel::None : l;
    s.floor95 = opt_number(*n, "floor95");
    s.se = opt_number(*n, "se");
    s.z = opt_number(*n, "z");
  }
  s.reported_delta = opt_number(*v, "reported_delta");
  return s;
}

inline Significance parse_significance(const jl::Value* v) {
  Significance s;
  if (!v || !v->is_object()) return s;
  s.present = true;
  s.sig = sig_label_from(str_or_empty(*v, "sig"));
  s.base = str_or_empty(*v, "base");
  s.noise_source = str_or_empty(*v, "noise_source");
  if (const auto* slots = v->find("slots"); slots && slots->is_object()) {
    s.cross_slot_possible = slots->bool_or("cross_slot_possible", false);
  }
  s.dev = parse_sig_split(v->find("dev"));
  s.eval = parse_sig_split(v->find("eval"));
  return s;
}

inline ExtraSplit parse_extra_split(const jl::Value* v) {
  ExtraSplit s;
  if (!v || !v->is_object()) return s;
  s.present = true;
  if (const auto n = v->opt_int("n_images")) s.n_images = static_cast<int>(*n);
  s.image_dir = str_or_empty(*v, "image_dir");
  const std::vector<std::string> lower = string_array(v->find("lower_is_better"));
  auto is_lower = [&lower](const std::string& m) {
    return std::find(lower.begin(), lower.end(), m) != lower.end();
  };
  auto slot_for = [&s, &is_lower](const std::string& name) -> ExtraMetric& {
    for (auto& m : s.metrics) {
      if (m.name == name) return m;
    }
    ExtraMetric m;
    m.name = name;
    m.lower_is_better = is_lower(name);
    s.metrics.push_back(std::move(m));
    return s.metrics.back();
  };
  if (const auto* mean = v->find("mean"); mean && mean->is_object()) {
    for (const auto& kv : mean->obj_val) {
      if (kv.second.is_number()) slot_for(kv.first).mean = kv.second.double_val;
    }
  }
  if (const auto* pairs = v->find("pairs"); pairs && pairs->is_object()) {
    for (const auto& kv : pairs->obj_val) {
      if (!kv.second.is_array() || kv.second.arr_val.size() != 2) continue;
      ExtraMetric& m = slot_for(kv.first);
      m.base = opt_number(&kv.second.arr_val[0]);
      m.value = opt_number(&kv.second.arr_val[1]);
    }
  }
  return s;
}

inline ScoreCoverage parse_coverage(const jl::Value* scored, std::string_view split) {
  ScoreCoverage c;
  const jl::Value* v = scored && scored->is_object() ? scored->find(split) : nullptr;
  if (!v || !v->is_object()) return c;
  if (const auto n = v->opt_int("run")) c.run = static_cast<int>(*n);
  if (const auto n = v->opt_int("base")) c.base = static_cast<int>(*n);
  return c;
}

inline void put(std::vector<std::pair<std::string, jl::Value>>& fields, const char* key,
         const std::string& value) {
  fields.emplace_back(key, jl::Value::string(value));
}

// Pretty JSON dump with two-space indentation (json_lite::dump is compact).
inline void pretty_into(std::string& out, const jl::Value& v, int depth) {
  const std::string pad(static_cast<size_t>(depth) * 2, ' ');
  const std::string pad_in(static_cast<size_t>(depth + 1) * 2, ' ');
  if (v.is_object()) {
    if (v.obj_val.empty()) {
      out += "{}";
      return;
    }
    out += "{\n";
    for (size_t i = 0; i < v.obj_val.size(); ++i) {
      out += pad_in + jl::dump(jl::Value::string(v.obj_val[i].first)) + ": ";
      pretty_into(out, v.obj_val[i].second, depth + 1);
      if (i + 1 < v.obj_val.size()) out += ",";
      out += "\n";
    }
    out += pad + "}";
  } else if (v.is_array()) {
    if (v.arr_val.empty()) {
      out += "[]";
      return;
    }
    out += "[\n";
    for (size_t i = 0; i < v.arr_val.size(); ++i) {
      out += pad_in;
      pretty_into(out, v.arr_val[i], depth + 1);
      if (i + 1 < v.arr_val.size()) out += ",";
      out += "\n";
    }
    out += pad + "]";
  } else {
    out += jl::dump(v);
  }
}

inline bool has(const std::vector<std::string>& v, const std::string& s) {
  return std::find(v.begin(), v.end(), s) != v.end();
}
inline bool parse_job_value(const jl::Value& j, LaunchJob& out) {
  if (!j.is_object()) return false;
  out = LaunchJob{};
  out.id = str_or_empty(j, "id");
  if (out.id.empty()) {
    if (const auto* idv = j.find("id"); idv && idv->is_number()) out.id = std::to_string(idv->int_val);
  }
  out.status = str_or_empty(j, "status");
  out.name = str_or_empty(j, "name");
  out.log_tail = string_array(j.find("log_tail"));
  out.started = j.opt_int("started");
  out.ended = j.opt_int("ended");
  if (const auto* res = j.find("result"); res && res->is_object()) {
    out.has_result = true;
    out.result_dev = parse_triple(res->find("dev"));
    out.result_eval = parse_triple(res->find("eval"));
  }
  out.slot = parse_slot(j.find("slot"));
  if (const auto* req = j.find("request"); req && req->is_object()) {
    out.rebase = req->bool_or("rebase", false);
    out.extra = req->bool_or("extra", false);
  }
  return !out.id.empty();
}

}  // namespace detail_research_model

}  // namespace rp::dashboard::research
