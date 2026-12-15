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




// ---------------------------------------------------------------------------
// Journals
// ---------------------------------------------------------------------------

const std::vector<std::string>& allowed_verdicts() {
  static const std::vector<std::string> v = {"keep",    "drop",    "candidate", "locked",
                                             "invalid", "pending", "superseded"};
  return v;
}

bool is_allowed_verdict(std::string_view verdict) {
  const auto& v = allowed_verdicts();
  return std::find(v.begin(), v.end(), verdict) != v.end();
}

std::string JournalDetail::front(std::string_view key) const {
  for (const auto& kv : front_matter) {
    if (kv.first == key) return kv.second;
  }
  return {};
}

std::vector<ExperimentRow> JournalDetail::all_rows() const {
  std::vector<ExperimentRow> out;
  for (const auto& s : sessions) {
    for (auto r : s.rows) {
      r.session_date = s.date;
      r.session_title = s.title;
      r.session_anchor = s.anchor;
      out.push_back(std::move(r));
    }
  }
  return out;
}

bool parse_journals_json(std::string_view json, std::vector<JournalSummary>& out,
                         std::string* error) {
  jl::Value root;
  if (!parse_root(json, root, error)) return false;
  const jl::Value* arr = root.is_array() ? &root : root.find("journals");
  if (!arr || !arr->is_array()) {
    if (error) *error = "missing journals array";
    return false;
  }
  out.clear();
  for (const auto& j : arr->arr_val) {
    if (!j.is_object()) continue;
    JournalSummary s;
    s.id = str_or_empty(j, "id");
    if (s.id.empty()) continue;
    s.title = str_or_empty(j, "title");
    s.pipeline = str_or_empty(j, "pipeline");
    s.status = str_or_empty(j, "status");
    s.baseline = str_or_empty(j, "baseline");
    s.candidate = str_or_empty(j, "candidate");
    s.updated = str_or_empty(j, "updated");
    s.path = str_or_empty(j, "path");
    s.rows = static_cast<int>(j.int_or("rows", 0));
    s.errors = static_cast<int>(j.int_or("errors", 0));
    out.push_back(std::move(s));
  }
  return true;
}

bool parse_journal_detail_json(std::string_view json, JournalDetail& out, std::string* error) {
  jl::Value root;
  if (!parse_root(json, root, error)) return false;
  if (!root.is_object()) {
    if (error) *error = "journal is not an object";
    return false;
  }
  out = JournalDetail{};
  out.id = str_or_empty(root, "id");
  out.path = str_or_empty(root, "path");
  if (const auto* fm = root.find("front_matter"); fm && fm->is_object()) {
    for (const auto& kv : fm->obj_val) {
      std::string val;
      if (kv.second.is_string()) val = kv.second.str_val;
      else if (!kv.second.is_null()) val = jl::dump(kv.second);
      out.front_matter.emplace_back(kv.first, val);
    }
  }
  if (const auto* secs = root.find("sections"); secs && secs->is_array()) {
    for (const auto& s : secs->arr_val) {
      if (!s.is_object()) continue;
      JournalSection sec;
      sec.heading = str_or_empty(s, "heading");
      sec.anchor = str_or_empty(s, "anchor");
      sec.level = static_cast<int>(s.int_or("level", 2));
      sec.markdown = str_or_empty(s, "markdown");
      out.sections.push_back(std::move(sec));
    }
  }
  if (const auto* sess = root.find("sessions"); sess && sess->is_array()) {
    for (const auto& s : sess->arr_val) {
      if (!s.is_object()) continue;
      JournalSession js;
      js.date = str_or_empty(s, "date");
      js.title = str_or_empty(s, "title");
      js.anchor = str_or_empty(s, "anchor");
      js.narrative = str_or_empty(s, "narrative");
      if (const auto* rows = s.find("rows"); rows && rows->is_array()) {
        for (const auto& r : rows->arr_val) {
          if (!r.is_object()) continue;
          ExperimentRow row;
          row.id = str_or_empty(r, "id");
          row.base = str_or_empty(r, "base");
          row.shots = str_or_empty(r, "shots");
          row.change = str_or_empty(r, "change");
          row.dev = parse_score_cell(r.find("dev"));
          row.eval = parse_score_cell(r.find("eval"));
          row.verdict = str_or_empty(r, "verdict");
          row.verdict_text = str_or_empty(r, "verdict_text");
          if (row.verdict_text.empty()) row.verdict_text = row.verdict;
          row.run = str_or_empty(r, "run");
          js.rows.push_back(std::move(row));
        }
      }
      out.sessions.push_back(std::move(js));
    }
  }
  if (const auto* errs = root.find("errors"); errs && errs->is_array()) {
    for (const auto& e : errs->arr_val) {
      if (!e.is_object()) continue;
      out.errors.push_back({static_cast<int>(e.int_or("line", 0)), str_or_empty(e, "message")});
    }
  }
  return true;
}

std::string strip_markdown_inline(std::string_view text) {
  std::string out;
  out.reserve(text.size());
  for (size_t i = 0; i < text.size(); ++i) {
    const char c = text[i];
    if (c == '`' || c == '*') continue;
    if (c == '_' && i + 1 < text.size() && text[i + 1] == '_') {
      ++i;
      continue;
    }
    out.push_back(c);
  }
  return trim(out);
}

bool is_bold_cell(std::string_view text) {
  const std::string t = trim(text);
  return t.size() >= 4 && t.compare(0, 2, "**") == 0 && t.compare(t.size() - 2, 2, "**") == 0;
}

bool row_matches(const ExperimentRow& row, const RowFilter& filter) {
  if (!filter.verdict.empty() && lower(row.verdict) != lower(filter.verdict)) return false;
  if (!filter.base.empty() && lower(trim(row.base)) != lower(trim(filter.base))) return false;
  if (!filter.shots.empty()) {
    const std::string want = lower(trim(filter.shots));
    const std::string have = lower(strip_markdown_inline(row.shots));
    if (want == "all") {
      if (have != "all") return false;
    } else if (have.find(want) == std::string::npos) {
      return false;
    }
  }
  if (!filter.text.empty()) {
    const std::string hay = row.id + "\n" + strip_markdown_inline(row.change) + "\n" + row.run +
                            "\n" + row.verdict_text + "\n" + row.session_title + "\n" +
                            row.base + "\n" + row.shots;
    if (!contains_ci(hay, filter.text)) return false;
  }
  return true;
}

std::vector<ExperimentRow> filter_rows(const std::vector<ExperimentRow>& rows,
                                       const RowFilter& filter) {
  std::vector<ExperimentRow> out;
  for (const auto& r : rows) {
    if (row_matches(r, filter)) out.push_back(r);
  }
  return out;
}

const char* row_column_label(RowColumn column) {
  switch (column) {
    case RowColumn::Session: return "Session";
    case RowColumn::Id: return "ID";
    case RowColumn::Base: return "Base";
    case RowColumn::Shots: return "Shots";
    case RowColumn::Change: return "Change";
    case RowColumn::Dev: return "DEV";
    case RowColumn::Eval: return "EVAL";
    case RowColumn::Verdict: return "Verdict";
    case RowColumn::Run: return "Run";
    case RowColumn::Count: break;
  }
  return "";
}

void sort_rows(std::vector<ExperimentRow>& rows, RowColumn column, bool ascending) {
  auto text_key = [column](const ExperimentRow& r) -> std::string {
    switch (column) {
      case RowColumn::Session: return r.session_date;
      case RowColumn::Id: return lower(r.id);
      case RowColumn::Base: return lower(r.base);
      case RowColumn::Shots: return lower(strip_markdown_inline(r.shots));
      case RowColumn::Change: return lower(strip_markdown_inline(r.change));
      case RowColumn::Verdict: return lower(r.verdict.empty() ? r.verdict_text : r.verdict);
      case RowColumn::Run: return lower(r.run);
      default: return {};
    }
  };
  if (column == RowColumn::Dev || column == RowColumn::Eval) {
    const bool dev = column == RowColumn::Dev;
    std::stable_sort(rows.begin(), rows.end(),
                     [dev, ascending](const ExperimentRow& a, const ExperimentRow& b) {
                       const auto& ca = dev ? a.dev : a.eval;
                       const auto& cb = dev ? b.dev : b.eval;
                       if (!ca.value && !cb.value) return false;
                       if (!ca.value) return false;  // missing last
                       if (!cb.value) return true;
                       return ascending ? *ca.value < *cb.value : *ca.value > *cb.value;
                     });
    return;
  }
  std::stable_sort(rows.begin(), rows.end(),
                   [&text_key, ascending](const ExperimentRow& a, const ExperimentRow& b) {
                     const std::string ka = text_key(a);
                     const std::string kb = text_key(b);
                     return ascending ? ka < kb : ka > kb;
                   });
}

std::vector<std::string> distinct_bases(const std::vector<ExperimentRow>& rows) {
  std::vector<std::string> out;
  std::set<std::string> seen;
  for (const auto& r : rows) {
    const std::string b = trim(r.base);
    if (b.empty() || !seen.insert(b).second) continue;
    out.push_back(b);
  }
  return out;
}

DeltaTone delta_tone(std::optional<double> delta) {
  if (!delta) return DeltaTone::None;
  if (*delta > 0.0) return DeltaTone::Positive;
  if (*delta < 0.0) return DeltaTone::Negative;
  return DeltaTone::Neutral;
}

DeltaTone delta_tone(const ScoreCell& cell) {
  if (!cell.present) return DeltaTone::None;
  return delta_tone(cell.delta);
}

RowHighlight row_highlight(std::string_view verdict) {
  const std::string v = lower(verdict);
  if (v == "keep") return RowHighlight::Keep;
  if (v == "candidate") return RowHighlight::Candidate;
  if (v == "locked") return RowHighlight::Locked;
  return RowHighlight::None;
}

StatusTone journal_status_tone(std::string_view status) {
  const std::string s = lower(trim(status));
  if (s == "active") return StatusTone::Active;
  if (s == "paused") return StatusTone::Paused;
  if (s == "closed") return StatusTone::Closed;
  return StatusTone::Other;
}

std::string format_score(double value, int decimals) {
  // Locale-independent: Qt sets LC_NUMERIC from the environment, and a comma
  // decimal (e.g. pt_PT) would break the journal's score format.
  char buf[64];
  const auto res = std::to_chars(buf, buf + sizeof buf, value, std::chars_format::fixed, decimals);
  if (res.ec != std::errc()) return "nan";
  return std::string(buf, res.ptr);
}

std::string format_delta(double delta, int decimals) {
  const double rounded = std::round(delta * std::pow(10.0, decimals)) / std::pow(10.0, decimals);
  std::string mag = format_score(std::fabs(rounded), decimals);
  if (rounded > 0) return "+" + mag;
  if (rounded < 0) return "−" + mag;
  return "±" + mag;
}

// --- append forms --------------------------------------------------------------

std::string validate_add_row(const AddRowForm& form, const std::vector<std::string>& existing_ids) {
  if (trim(form.id).empty()) return "ID is required.";
  // The Change cell may carry a pipe (python edits do): the server escapes it.
  if (trim(form.id).find('|') != std::string::npos ||
      trim(form.base).find('|') != std::string::npos ||
      trim(form.shots).find('|') != std::string::npos ||
      trim(form.run).find('|') != std::string::npos ||
      trim(form.dev).find('|') != std::string::npos ||
      trim(form.eval).find('|') != std::string::npos) {
    return "Only the Change cell can contain '|' (elsewhere it would break the journal table).";
  }
  for (const auto& id : existing_ids) {
    if (lower(id) == lower(trim(form.id))) {
      return "ID '" + trim(form.id) + "' already exists in this journal (IDs are unique).";
    }
  }
  if (trim(form.base).empty()) return "Base is required (the ID or name the change applies to).";
  if (trim(form.shots).empty()) return "Shots is required (`all` or a comma list).";
  if (trim(form.change).empty()) return "Change is required (one atomic change).";
  if (trim(form.verdict).empty()) return "Pick a verdict.";
  if (!is_allowed_verdict(trim(form.verdict))) {
    return "Verdict must be one of keep, drop, candidate, locked, invalid, pending, superseded.";
  }
  if (trim(form.run).empty()) return "Run is required (the run folder).";
  if (form.id.find('\n') != std::string::npos || form.change.find('\n') != std::string::npos) {
    return "Cells must be a single line.";
  }
  return {};
}

std::string add_row_body_json(const AddRowForm& form) {
  std::vector<std::pair<std::string, jl::Value>> f;
  if (!trim(form.session_anchor).empty()) put(f, "session_anchor", trim(form.session_anchor));
  put(f, "id", trim(form.id));
  put(f, "base", trim(form.base));
  put(f, "shots", trim(form.shots));
  put(f, "change", trim(form.change));
  put(f, "dev", trim(form.dev).empty() ? std::string("—") : trim(form.dev));
  put(f, "eval", trim(form.eval).empty() ? std::string("—") : trim(form.eval));
  put(f, "verdict", trim(form.verdict));
  put(f, "run", trim(form.run));
  return jl::dump(jl::Value::object(std::move(f)));
}

std::string validate_new_session(const NewSessionForm& form) {
  static const std::regex date_re("^\\d{4}-\\d{2}-\\d{2}$");
  if (!std::regex_match(trim(form.date), date_re)) return "Date must be YYYY-MM-DD.";
  const std::string t = trim(form.title);
  if (t.empty()) return "Title is required.";
  if (t.find('\n') != std::string::npos) return "Title must be a single line.";
  return {};
}

std::string new_session_body_json(const NewSessionForm& form) {
  std::vector<std::pair<std::string, jl::Value>> f;
  put(f, "date", trim(form.date));
  put(f, "title", trim(form.title));
  put(f, "narrative", form.narrative);
  return jl::dump(jl::Value::object(std::move(f)));
}

std::string server_error_message(std::string_view body) {
  jl::Value root;
  if (body.empty() || !jl::parse(body, root) || !root.is_object()) return {};
  std::string msg = root.string_or("error");
  if (msg.empty()) msg = root.string_or("message");
  if (msg.empty()) msg = root.string_or("detail");
  return msg;
}

// ---------------------------------------------------------------------------
// Runs
// ---------------------------------------------------------------------------

const std::vector<std::string>& dev_shots() {
  static const std::vector<std::string> v = {"dev1_cap",         "dev2_bucket",
                                             "dev3_gym",         "dev4_behind",
                                             "dev5_cheer_stand", "dev6_cheer_shock",
                                             "dev7_bikini_up",   "dev8_closeup"};
  return v;
}

const std::vector<int>& run_seeds() {
  static const std::vector<int> v = {101, 202};
  return v;
}

SigLabel sig_label_from(std::string_view text) {
  if (text == "real") return SigLabel::Real;
  if (text == "noise") return SigLabel::Noise;
  if (text == "mixed") return SigLabel::Mixed;
  return SigLabel::None;
}

const char* sig_label_key(SigLabel label) {
  switch (label) {
    case SigLabel::Real: return "real";
    case SigLabel::Noise: return "noise";
    case SigLabel::Mixed: return "mixed";
    case SigLabel::None: break;
  }
  return "";
}

bool sig_matches(SigLabel label, std::string_view filter) {
  if (filter.empty()) return true;
  if (filter == "(none)") return label == SigLabel::None;
  return label != SigLabel::None && filter == sig_label_key(label);
}

const SigMetric* SigSplit::metric(std::string_view name) const {
  for (const auto& kv : metrics) {
    if (kv.first == name) return &kv.second;
  }
  return nullptr;
}

const ExtraMetric* ExtraSplit::find(std::string_view name) const {
  for (const auto& m : metrics) {
    if (m.name == name) return &m;
  }
  return nullptr;
}

bool parse_runs_json(std::string_view json, std::vector<RunSummary>& out, std::string* root_out,
                     std::string* error) {
  jl::Value root;
  if (!parse_root(json, root, error)) return false;
  const jl::Value* arr = root.is_array() ? &root : root.find("runs");
  if (!arr || !arr->is_array()) {
    if (error) *error = "missing runs array";
    return false;
  }
  if (root_out && root.is_object()) *root_out = str_or_empty(root, "root");
  out.clear();
  for (const auto& r : arr->arr_val) {
    if (!r.is_object()) continue;
    RunSummary s;
    s.name = str_or_empty(r, "name");
    if (s.name.empty()) continue;
    s.agent = str_or_empty(r, "agent");
    s.change = str_or_empty(r, "change");
    s.shots = str_or_empty(r, "shots");
    s.base = str_or_empty(r, "base");
    s.mtime = r.int_or("mtime", 0);
    s.dev = parse_triple(r.find("dev"));
    s.eval = parse_triple(r.find("eval"));
    s.n_images = static_cast<int>(r.int_or("n_images", 0));
    if (const auto* t1 = r.find("t1"); t1 && t1->is_object()) {
      s.t1_checked = static_cast<int>(t1->int_or("checked", 0));
      s.t1_total = static_cast<int>(t1->int_or("total", 0));
    }
    s.has_t1_note = r.bool_or("has_t1_note", false);
    s.sig = sig_label_from(str_or_empty(r, "sig"));
    s.sig_dev = split_label(r.find("sig_splits"), "dev");
    s.sig_eval = split_label(r.find("sig_splits"), "eval");
    s.slot = parse_slot(r.find("slot"));
    s.base_slot = parse_slot(r.find("base_slot"));
    s.slot_warning = str_or_empty(r, "slot_warning");
    s.base_rebased = str_or_empty(r, "base_rebased");
    out.push_back(std::move(s));
  }
  return true;
}

bool run_needs_attention(const RunSummary& run) {
  return run.has_t1_note || run.t1_checked < run.t1_total;
}

}  // namespace rp::dashboard::research
