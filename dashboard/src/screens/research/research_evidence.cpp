#include "research_evidence.hpp"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <set>
#include "research_evidence_detail.hpp"



namespace rp::dashboard::research {
using namespace detail_research_evidence;



// ---------------------------------------------------------------------------
// Noise floor: colouring and the chip
// ---------------------------------------------------------------------------

DeltaTone noise_aware_tone(std::optional<double> delta, SigLabel split_label) {
  if (!delta) return DeltaTone::None;
  if (split_label == SigLabel::Noise) return DeltaTone::Neutral;
  return delta_tone(delta);
}

DeltaTone noise_aware_metric_tone(std::string_view metric, std::optional<double> delta,
                                  SigLabel split_label) {
  if (!delta) return DeltaTone::None;
  if (split_label == SigLabel::Noise) return DeltaTone::Neutral;
  if (lower_is_better_metric(metric)) delta = -*delta;
  return delta_tone(delta);
}

std::string sig_chip_text(SigLabel label) {
  const char* key = sig_label_key(label);
  return *key ? std::string(key) : std::string("–");
}

const char* sig_chip_hex(SigLabel label) {
  switch (label) {
    case SigLabel::Real: return "#3d8fe0";
    case SigLabel::Noise: return "#8f9bb3";
    case SigLabel::Mixed: return "#f39c12";
    case SigLabel::None: break;
  }
  return "";
}

std::string sig_chip_tip(SigLabel sig, SigLabel dev, SigLabel eval) {
  switch (sig) {
    case SigLabel::Real:
      return "Real: the delta clears the noise floor on every split that was scored.";
    case SigLabel::Noise:
      return "Within noise: seeds alone move the score this much. The composite does not decide this run.";
    case SigLabel::Mixed: {
      std::string real;
      std::string noise;
      if (dev == SigLabel::Real) real = "DEV";
      if (eval == SigLabel::Real) real = real.empty() ? "EVAL" : real + " and EVAL";
      if (dev == SigLabel::Noise) noise = "DEV";
      if (eval == SigLabel::Noise) noise = noise.empty() ? "EVAL" : noise + " and EVAL";
      if (real.empty() || noise.empty()) return "Mixed: real on one split, within noise on the other.";
      return "Mixed: real on " + real + ", within noise on " + noise + ".";
    }
    case SigLabel::None: break;
  }
  return "Not analysed: the run has no significance.json, so its deltas were not checked against the noise floor.";
}

const std::vector<std::string>& sig_filter_choices() {
  static const std::vector<std::string> v = {"real", "mixed", "noise", "(none)"};
  return v;
}

// ---------------------------------------------------------------------------
// Significance in plain language
// ---------------------------------------------------------------------------

std::string short_shot(std::string_view shot) {
  const size_t us = shot.find('_');
  return std::string(us == std::string_view::npos || us == 0 ? shot : shot.substr(0, us));
}

std::string ci_text(const SigMetric& m, int decimals) {
  if (!m.ci_lo || !m.ci_hi) return {};
  return "[" + signed_text(*m.ci_lo, decimals) + ", " + signed_text(*m.ci_hi, decimals) + "]";
}

std::string carries_text(const SigMetric& m) {
  if (!m.one_shot_carries || m.top_shot.empty() || !m.delta || *m.delta == 0.0 || !m.top_shot_contrib) {
    return {};
  }
  const std::string who = "one shot (" + short_shot(m.top_shot) + ")";
  const double share = *m.top_shot_contrib / *m.delta;
  const int pct = static_cast<int>(std::lround(share * 100.0));
  if (pct > 0 && pct < 100) return who + " carries " + std::to_string(pct) + "% of this";
  std::string out = who + " carries all of this";
  if (m.delta_without_top_shot) out += " (without it: " + format_delta(*m.delta_without_top_shot) + ")";
  return out;
}

std::string significance_headline(const Significance& sig) {
  if (!sig.present) return {};
  std::vector<std::string> real;
  std::vector<std::string> noise;
  for (const char* name : {"dev", "eval"}) {
    const SigSplit& s = sig.split(name);
    if (!s.present) continue;
    if (s.label == SigLabel::Real) real.push_back(upper(name));
    else if (s.label == SigLabel::Noise) noise.push_back(upper(name));
  }
  if (real.empty() && noise.empty()) return "Not judged against the noise floor.";
  if (real.empty()) {
    return "Within noise on " + join(noise, " and ") + ": the composite does not decide this run.";
  }
  if (noise.empty()) return "Real on " + join(real, " and ") + ": the delta clears the noise floor.";
  return "Real on " + join(real, " and ") + ", within noise on " + join(noise, " and ") + ".";
}

std::string significance_split_line(const Significance& sig, std::string_view split) {
  const SigSplit& s = sig.split(split);
  if (!sig.present || !s.present) return {};
  const SigMetric* c = s.metric("composite");
  const std::string name = upper(split);
  if (!c || !c->present) return name + ": no paired composite";
  std::string out = name;
  if (*label_words(s.label)) out += std::string(" ") + label_words(s.label);
  out += ": " + format_delta(*c->delta);
  const std::string ci = ci_text(*c);
  if (!ci.empty()) out += " [95% CI " + ci.substr(1, ci.size() - 2) + "]";
  if (s.floor95) out += ", floor ±" + format_score(*s.floor95);
  if (s.n_changed == 0 && s.n_images > 0) {
    out += " · no image changed";
  } else if (c->n_shots > 0) {
    out += " · shots ↑" + std::to_string(c->shots_improved) + " ↓" + std::to_string(c->shots_worsened);
    if (c->shots_unchanged > 0) out += " =" + std::to_string(c->shots_unchanged);
  }
  const std::string carries = carries_text(*c);
  if (!carries.empty()) out += " · " + carries;
  return out;
}

std::vector<std::string> significance_lines(const Significance& sig) {
  std::vector<std::string> out;
  if (!sig.present) return out;
  out.push_back(significance_headline(sig));
  for (const char* name : {"dev", "eval"}) {
    const std::string line = significance_split_line(sig, name);
    if (!line.empty()) out.push_back(line);
  }
  return out;
}

std::string significance_footer(const Significance& sig) {
  if (!sig.present) return {};
  std::vector<std::string> floors;
  for (const char* name : {"dev", "eval"}) {
    const SigSplit& s = sig.split(name);
    if (s.present && s.floor95) floors.push_back(upper(name) + " ±" + format_score(*s.floor95));
  }
  std::vector<std::string> parts;
  if (!floors.empty()) parts.push_back("Minimum detectable Δ (95%): " + join(floors, " · "));
  const SigSplit& any = sig.dev.present ? sig.dev : sig.eval;
  if (any.present && any.n_images > 0) {
    parts.push_back(std::to_string(any.n_changed) + " of " + plural(any.n_images, "image", "images") + " changed");
  }
  if (!sig.base.empty()) parts.push_back("against " + sig.base);
  return join(parts, " · ");
}

std::vector<SigRow> significance_rows(const Significance& sig) {
  std::vector<SigRow> rows;
  if (!sig.present) return rows;
  std::vector<std::string> names;
  for (const SigSplit* s : {&sig.dev, &sig.eval}) {
    for (const auto& kv : s->metrics) {
      if (!has(names, kv.first)) names.push_back(kv.first);
    }
  }
  auto cell = [](const SigSplit& s, const std::string& name) {
    SigCell c;
    const SigMetric* m = s.present ? s.metric(name) : nullptr;
    if (!m || !m->present) return c;
    c.present = true;
    c.delta = format_delta(*m->delta);
    c.ci = ci_text(*m);
    c.tone = noise_aware_metric_tone(name, m->delta, s.label);
    return c;
  };
  for (const auto& name : names) {
    SigRow r;
    r.metric = name;
    r.dev = cell(sig.dev, name);
    r.eval = cell(sig.eval, name);
    rows.push_back(std::move(r));
  }
  return rows;
}

// ---------------------------------------------------------------------------
// Extra diagnostics
// ---------------------------------------------------------------------------

std::string extra_metric_label(std::string_view name) {
  static const std::vector<std::pair<std::string, std::string>> labels = {
      {"csd_cos", "CSD style"},
      {"csd_cos_pair", "CSD style (pair)"},
      {"dreamsim_set", "DreamSim (set)"},
      {"dreamsim_pair", "DreamSim (pair)"},
      {"gram_set", "Gram (set)"},
      {"gram_pair", "Gram (pair)"},
      {"face_dino_set", "Face-crop DINO (set)"},
      {"face_dino_pair", "Face-crop DINO (pair)"},
      {"edge_f1_pair", "Lineart edge F1"},
      {"edge_precision_pair", "Lineart edge precision"},
      {"edge_recall_pair", "Lineart edge recall"},
      {"edge_chamfer_pair", "Lineart edge chamfer"},
      {"ccip_set", "CCIP identity (set)"},
      {"aesthetic", "Aesthetic"},
      {"face_area", "Face area"},
  };
  for (const auto& kv : labels) {
    if (kv.first == name) return kv.second;
  }
  return std::string(name);
}

DeltaTone extra_delta_tone(std::optional<double> delta, bool lower_is_better) {
  if (!delta) return DeltaTone::None;
  return delta_tone(lower_is_better ? -*delta : *delta);
}

std::vector<ExtraRow> extra_rows(const ExtraDiagnostics& extra) {
  std::vector<ExtraRow> rows;
  if (!extra.present) return rows;
  static const std::vector<std::string> first = {
      "csd_cos",       "csd_cos_pair",   "dreamsim_set", "dreamsim_pair",       "gram_set",
      "gram_pair",     "face_dino_set",  "face_dino_pair", "edge_f1_pair",      "edge_precision_pair",
      "edge_recall_pair", "edge_chamfer_pair"};
  static const std::set<std::string> in_main_table = {
      "composite_v1", "journal_composite", "composite_score", "dino_style_cos",
      "dino_cos",     "siglip_cos",        "cel_low_z",       "cel_low_zdist"};
  std::set<std::string> present;
  for (const ExtraSplit* s : {&extra.dev, &extra.eval}) {
    for (const auto& m : s->metrics) {
      if (!in_main_table.count(m.name)) present.insert(m.name);
    }
  }
  std::vector<std::string> order;
  for (const auto& n : first) {
    if (present.count(n)) order.push_back(n);
  }
  for (const auto& n : present) {  // the rest by name
    if (!has(order, n)) order.push_back(n);
  }
  auto cell = [](const ExtraSplit& s, const std::string& name, bool lower) {
    ExtraCell c;
    const ExtraMetric* m = s.present ? s.find(name) : nullptr;
    if (!m) return c;
    c.base = m->base;
    c.value = m->value ? m->value : m->mean;
    if (m->base && m->value) c.delta = *m->value - *m->base;
    c.tone = extra_delta_tone(c.delta, lower);
    return c;
  };
  for (const auto& name : order) {
    ExtraRow r;
    r.name = name;
    r.label = extra_metric_label(name);
    for (const ExtraSplit* s : {&extra.dev, &extra.eval}) {
      const ExtraMetric* m = s->find(name);
      r.lower_is_better = r.lower_is_better || (m && m->lower_is_better);
    }
    r.dev = cell(extra.dev, name, r.lower_is_better);
    r.eval = cell(extra.eval, name, r.lower_is_better);
    rows.push_back(std::move(r));
  }
  return rows;
}

// ---------------------------------------------------------------------------
// Slots
// ---------------------------------------------------------------------------

std::string slot_badge(const SlotInfo& slot) {
  if (!slot.known) return {};
  return slot.index ? "slot " + std::to_string(*slot.index) : std::string("slot ?");
}

std::string slot_tip(const SlotInfo& slot) {
  if (!slot.known) return "slot not recorded";
  std::vector<std::string> parts = {slot_badge(slot)};
  if (!slot.url.empty()) parts.push_back(slot.url);
  if (!slot.cuda.empty()) parts.push_back("cuda " + slot.cuda);
  if (!slot.render_mode.empty()) parts.push_back(slot.render_mode);
  return join(parts, " · ");
}

bool same_slot(const SlotInfo& a, const SlotInfo& b) {
  if (!a.known || !b.known || a.url.empty() || b.url.empty()) return false;
  if (!a.render_mode.empty() && !b.render_mode.empty() && a.render_mode != b.render_mode) return false;
  auto strip = [](std::string u) {
    while (!u.empty() && u.back() == '/') u.pop_back();
    return u;
  };
  return strip(a.url) == strip(b.url);
}

SlotCompare slot_compare(const SlotInfo& slot, const SlotInfo& base_slot, std::string_view slot_warning,
                         std::string_view base_rebased) {
  if (!base_rebased.empty()) return SlotCompare::Rebased;
  if (!slot_warning.empty()) return SlotCompare::Mismatch;
  // Without a recorded warning, only two known slots can be told apart: a run whose base
  // has no slot record (it predates the record) is not flagged.
  if (!slot.known || !base_slot.known) return SlotCompare::Unknown;
  return same_slot(slot, base_slot) ? SlotCompare::Same : SlotCompare::Mismatch;
}

SlotCompare slot_compare(const RunSummary& run) {
  // A run without a base has nothing to be mismatched against.
  if (run.base.empty() && run.slot_warning.empty() && run.base_rebased.empty()) {
    return run.slot.known ? SlotCompare::Same : SlotCompare::Unknown;
  }
  return slot_compare(run.slot, run.base_slot, run.slot_warning, run.base_rebased);
}

SlotCompare slot_compare(const RunDetail& run) {
  if (run.base.empty() && run.slot_warning.empty() && run.base_rebased.empty()) {
    return run.slot.known ? SlotCompare::Same : SlotCompare::Unknown;
  }
  return slot_compare(run.slot, run.base_slot, run.slot_warning, run.base_rebased);
}

SlotCompare slot_compare(const LineageNode& node) {
  // Lineage nodes carry no base slot: only the recorded warning and rebase.
  if (!node.base_rebased.empty()) return SlotCompare::Rebased;
  if (!node.slot_warning.empty()) return SlotCompare::Mismatch;
  return node.slot.known ? SlotCompare::Same : SlotCompare::Unknown;
}

std::string slot_warning_text(const RunDetail& run) {
  if (slot_compare(run) != SlotCompare::Mismatch) return {};
  const std::string mine = run.slot.known ? slot_badge(run.slot) : std::string("an unknown slot");
  const std::string theirs = run.base_slot.known ? slot_badge(run.base_slot) : std::string("an unknown slot");
  return "Base from a different slot, not rebased: this run rendered on " + mine + ", its base on " +
         theirs + ". One prompt renders differently depending on a ComfyUI instance's load state, so "
         "a small delta here can be that offset and not the change. Launch it again with “Rebase” "
         "to compare on one slot.";
}

std::string slot_rebased_text(const RunDetail& run) {
  if (slot_compare(run) != SlotCompare::Rebased) return {};
  return "Rebased: compared against a re-render of the base on this run's slot (" + run.base_rebased + ").";
}

std::string base_text(const RunDetail& run) {
  if (run.base.empty()) return "Base: (none recorded)";
  std::string out = "Base: " + run.base;
  if (run.base_via == "journal") out += " (resolved through the journal)";
  return out;
}


std::vector<SlotStatus> slot_statuses(const GpuLockState& state, const std::vector<LaunchJob>& jobs) {
  std::vector<SlotStatus> out;
  std::vector<SlotLock> slots = state.pool;
  const bool single = slots.empty();
  if (single) {
    if (state.lock.empty()) return out;
    SlotLock only;
    only.lock = state.lock;
    slots.push_back(only);
  }
  for (const auto& sl : slots) {
    SlotStatus st;
    st.slot = sl.slot;
    st.lock = sl.lock;
    for (const auto& j : jobs) {
      const bool mine = single ? (!job_is_terminal(j.status) && j.status != "queued" && j.status != "waiting_gpu")
                               : job_on_slot(j, sl.slot);
      if (mine) {
        st.job = j.name.empty() ? j.id : j.name;
        st.job_status = j.status;
        break;
      }
    }
    const std::string name = single ? std::string("GPU lock") : slot_name(sl.slot);
    if (!st.job.empty()) {
      st.tone = SlotTone::Job;
      st.text = name + ": " + st.job_status + " " + run_short_id(st.job);
    } else if (sl.lock == "held") {
      st.tone = SlotTone::Held;
      st.text = name + ": held, not by a job of this launcher (another render or score)";
    } else if (sl.lock == "free") {
      st.tone = SlotTone::Free;
      st.text = name + ": free";
    } else {
      st.tone = SlotTone::Unknown;
      st.text = name + ": lock state unknown";
    }
    out.push_back(std::move(st));
  }
  return out;
}

int jobs_waiting(const std::vector<LaunchJob>& jobs) {
  int n = 0;
  for (const auto& j : jobs) n += (j.status == "queued" || j.status == "waiting_gpu") ? 1 : 0;
  return n;
}

std::string slot_summary_text(const std::vector<SlotStatus>& slots, const std::vector<LaunchJob>& jobs) {
  if (slots.empty()) return "lock state unknown";
  int busy = 0;
  int free = 0;
  for (const auto& s : slots) {
    if (s.tone == SlotTone::Free) ++free;
    else if (s.tone == SlotTone::Job || s.tone == SlotTone::Held) ++busy;
  }
  std::string out = plural(static_cast<int>(slots.size()), "slot", "slots") + ": " + std::to_string(busy) +
                    " busy, " + std::to_string(free) + " free";
  const int waiting = jobs_waiting(jobs);
  if (waiting > 0) out += " · " + plural(waiting, "job", "jobs") + " waiting for a slot";
  return out;
}

}  // namespace rp::dashboard::research
