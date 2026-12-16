// ca-ops core: the Wakes and Scorecard tabs.

#include "ca_ops_core.hpp"

#include <algorithm>
#include <charconv>
#include <cmath>
#include "ca_ops_core_detail.hpp"

namespace rp::dashboard::ca_overview_ops {

using json_util::JsonArray;
using json_util::JsonObject;
using json_util::JsonValue;

using detail_ca_ops_core::body_array;

namespace {

JsonValue text_or_null(const std::string& text) {
  return text.empty() ? JsonValue(nullptr) : JsonValue(text);
}

Figure parse_figure(const JsonValue& parent, const std::string& key) {
  Figure f;
  const JsonValue* value = parent.find(key);
  if (!value || !value->is_object()) {
    f.provenance = "unknown";
    return f;
  }
  f.value = opt_num_at(*value, "value");
  f.provenance = str_at(*value, "provenance", "unknown");
  f.unit = str_at(*value, "unit");
  if (const JsonValue* cov = value->find("coverage"); cov && cov->is_object()) {
    f.measured_requests = int_at(*cov, "measured_requests", -1);
    f.total_requests = int_at(*cov, "total_requests", -1);
  }
  return f;
}
std::string chars_fixed(double value, int decimals) {
  char buf[512];
  const auto res = std::to_chars(buf, buf + sizeof(buf), value, std::chars_format::fixed, decimals);
  return res.ec == std::errc() ? std::string(buf, res.ptr) : std::string();
}

// Cuts the decimal string `digits` ("1234.5678", no sign) to `decimals` decimals, rounding
// half away from zero on the digits as written.
std::string round_decimal(const std::string& digits, int decimals) {
  const size_t dot = digits.find('.');
  const size_t keep = static_cast<size_t>(decimals);
  if (dot == std::string::npos || digits.size() - dot - 1 <= keep) return digits;
  std::string out = digits.substr(0, keep == 0 ? dot : dot + 1 + keep);
  if (digits[dot + 1 + keep] >= '5') {
    for (size_t i = out.size(); i-- > 0;) {  // add one unit in the last kept place
      if (out[i] == '.') continue;
      if (out[i] != '9') {
        ++out[i];
        break;
      }
      out[i] = '0';
      if (i == 0) out.insert(out.begin(), '1');
    }
  }
  return out;
}

std::string with_sign(double value, const std::string& magnitude) {
  const bool zero = magnitude.find_first_not_of("0.") == std::string::npos;
  return (value < 0 && !zero ? "-" : "") + magnitude;  // never "-0"
}

// JavaScript's Number.prototype.toFixed: the exact binary value, rounded to nearest with an
// exact tie away from zero (std::to_chars alone breaks ties to even).
std::string js_to_fixed(double value, int decimals) {
  if (!std::isfinite(value)) return "-";
  // 60 more decimals hold the exact expansion of any tie at `decimals` (a tie is k / 2*10^d).
  return with_sign(value, round_decimal(chars_fixed(std::fabs(value), decimals + 60), decimals));
}

// Intl / toLocaleString: the shortest decimal that reads back as `value`, rounded half away
// from zero at `decimals` (so 1.005 gives 1.01, where toFixed(2) gives 1.00).
std::string js_locale_fixed(double value, int decimals) {
  if (!std::isfinite(value)) return "-";
  char buf[512];
  const auto res = std::to_chars(buf, buf + sizeof(buf), std::fabs(value), std::chars_format::fixed);
  if (res.ec != std::errc()) return "-";
  return with_sign(value, round_decimal(std::string(buf, res.ptr), decimals));
}

}  // namespace

// ---- Wakes ---------------------------------------------------------------------------------

bool parse_wakes(const std::string& body, std::vector<WakeRow>& out) {
  out.clear();
  JsonValue root;
  const auto* rows = body_array(body, root);
  if (!rows) return false;
  for (const auto& w : *rows) {
    if (!w.is_object()) continue;
    out.push_back({str_at(w, "id"), str_at(w, "target_agent"), str_at(w, "message_id"),
                   str_at(w, "reason"), str_at(w, "status"), bool_at(w, "requires_human_gate"),
                   str_at(w, "created_at")});
  }
  return true;
}

bool parse_wake_policy(const std::string& body, WakePolicy& out) {
  out = {};
  JsonValue root;
  if (!parse_json(body, root) || !root.is_object()) return false;
  out.default_requires_human_gate = bool_at(root, "default_requires_human_gate", true);
  out.allow_auto_wake = bool_at(root, "allow_auto_wake", true);
  return true;
}

Tone wake_tone(const std::string& status) {
  if (status == "pending") return Tone::kWarn;
  if (status == "delivered") return Tone::kOk;
  return Tone::kMuted;
}

std::string request_wake_body(const std::string& target, const std::string& reason) {
  // React sends `wakeReason || null`: only an empty reason becomes null.
  return json_util::json_stringify(JsonValue(JsonObject{{"target", target},
                                                        {"reason", text_or_null(reason)},
                                                        {"message_id", nullptr},
                                                        {"human_gate", true}}));
}

std::string resolve_wake_path(const std::string& wake_id) {
  return "/ca/wakes/" + path_segment(wake_id) + "/resolve";
}

std::string resolve_wake_body(const std::string& status) {
  return json_util::json_stringify(JsonValue(JsonObject{{"status", status}}));
}

std::string wake_policy_body(const WakePolicy& policy) {
  return json_util::json_stringify(JsonValue(JsonObject{
      {"policy", JsonValue(JsonObject{{"default_requires_human_gate", policy.default_requires_human_gate},
                                      {"allow_auto_wake", policy.allow_auto_wake}})}}));
}

// ---- Scorecard -----------------------------------------------------------------------------

bool parse_scorecard(const std::string& body, Scorecard& out) {
  out = {};
  JsonValue root;
  if (!parse_json(body, root) || !root.is_object()) return false;
  out.generated_at = str_at(root, "generated_at");
  out.aggregation_version = int_at(root, "aggregation_version");
  for (const auto& a : array_at(root, "agents")) {
    if (!a.is_object()) continue;
    ScorecardAgent agent;
    agent.agent_id = str_at(a, "agent_id");
    agent.display_name = str_at(a, "display_name", agent.agent_id);
    agent.oversight_role = str_at(a, "oversight_role");
    agent.tokens = parse_figure(a, "tokens");
    agent.cost = parse_figure(a, "cost");
    agent.task_count = parse_figure(a, "task_count");
    agent.budget_spent = opt_num_at(a, "budget_spent");
    agent.budget_limit = opt_num_at(a, "budget_limit");
    agent.budget_paused = bool_at(a, "budget_paused");
    agent.provenance = str_at(a, "provenance");
    agent.open_security_events = static_cast<int64_t>(array_at(a, "open_security_events").size());
    agent.unresolved_disagreements = int_at(a, "unresolved_disagreements");
    if (const JsonValue* pending = a.find("oldest_pending_human_decision"); pending) {
      if (pending->is_string()) {
        agent.oldest_pending_human_decision = pending->as_string();
      } else if (pending->is_object()) {
        agent.oldest_pending_human_decision =
            str_at(*pending, "created_at", str_at(*pending, "subject", "pending"));
      }
    }
    out.agents.push_back(std::move(agent));
  }
  for (const auto& p : array_at(root, "probes")) {
    if (!p.is_object()) continue;
    out.probes.push_back({str_at(p, "probe"), str_at(p, "subject"), str_at(p, "state"),
                          str_at(p, "reason"), strings_at(p, "linked_agents")});
  }
  for (const auto& h : array_at(root, "harnesses")) {
    if (!h.is_object()) continue;
    out.harnesses.push_back({str_at(h, "harness"), str_at(h, "workspace"), str_at(h, "coverage"),
                             str_at(h, "state"), str_at(h, "linked_agent_id"),
                             parse_figure(h, "session_count")});
  }
  for (const auto& p : array_at(root, "providers")) {
    if (!p.is_object()) continue;
    out.providers.push_back({str_at(p, "provider"), str_at(p, "via_gateway"), parse_figure(p, "tokens"),
                             parse_figure(p, "cost"), parse_figure(p, "request_count")});
  }
  for (const auto& r : array_at(root, "reviewers")) {
    if (!r.is_object()) continue;
    ScorecardReviewer reviewer;
    reviewer.reviewer_id = str_at(r, "reviewer_id");
    reviewer.display_name = str_at(r, "display_name", reviewer.reviewer_id);
    reviewer.findings_recorded = parse_figure(r, "findings_recorded");
    reviewer.findings_corrected_by_owner = parse_figure(r, "findings_corrected_by_owner");
    reviewer.findings_per_task = parse_figure(r, "findings_per_task");
    reviewer.owner_override_reversal_rate = parse_figure(r, "owner_override_reversal_rate");
    reviewer.zero_evidence_approvals = parse_figure(r, "zero_evidence_approvals");
    reviewer.review_dwell = parse_figure(r, "review_dwell");
    out.reviewers.push_back(std::move(reviewer));
  }
  if (const JsonValue* digest = root.find("digest"); digest && digest->is_object()) {
    out.has_digest = true;
    out.digest_window_days = int_at(*digest, "window_days");
    if (const JsonValue* summary = digest->find("summary"); summary && summary->is_object()) {
      out.digest_pending = int_at(*summary, "pending_count");
      out.digest_unresolved_findings = int_at(*summary, "unresolved_findings");
      out.digest_oldest_pending_at = str_at(*summary, "oldest_pending_at");
    }
  }
  return true;
}

std::string grouped_number(double value, int max_fraction) {
  std::string text = js_locale_fixed(value, std::max(0, max_fraction));
  if (text == "-") return text;
  if (text.find('.') != std::string::npos) {
    while (text.back() == '0') text.pop_back();
    if (text.back() == '.') text.pop_back();
  }
  if (text == "-0") text = "0";
  const size_t sign = text[0] == '-' ? 1 : 0;
  const size_t dot = std::min(text.find('.'), text.size());
  std::string out = text.substr(0, sign);
  for (size_t i = sign; i < dot; ++i) {
    if (i > sign && (dot - i) % 3 == 0) out.push_back(',');
    out.push_back(text[i]);
  }
  return out + text.substr(dot);
}

std::string figure_value_text(const Figure& figure) {
  if (!figure.value) return "unknown";
  if (figure.unit == "currency") {
    const std::string text = js_to_fixed(*figure.value, 4);
    return text == "-" ? text : "$" + text;
  }
  return grouped_number(*figure.value, 2);
}

std::string figure_text(const Figure& figure) {
  if (!figure.value) return "unknown";
  std::string text = figure_value_text(figure);
  if (!figure.unit.empty() && figure.unit != "currency") text += " " + figure.unit;
  std::string meta = figure.provenance;
  if (figure.total_requests > 0) {
    meta += (meta.empty() ? "" : ", ") + std::to_string(std::max<int64_t>(0, figure.measured_requests)) +
            "/" + std::to_string(figure.total_requests) + " requests";
  }
  if (!meta.empty()) text += " (" + meta + ")";
  return text;
}

std::string coverage_text(const Figure& figure) {
  if (figure.total_requests < 0 || figure.measured_requests < 0 ||
      figure.measured_requests >= figure.total_requests) {
    return {};
  }
  return "Partial: " + std::to_string(figure.measured_requests) + "/" + std::to_string(figure.total_requests) +
         " requests fully measured";
}

std::string provider_title(const ScorecardProvider& provider) {
  return provider.via_gateway.empty() ? provider.provider : provider.provider + " via " + provider.via_gateway;
}

std::string scorecard_budget_text(const ScorecardAgent& agent) {
  if (!agent.budget_limit && !agent.budget_spent) return "-";
  std::string text = format_number(agent.budget_spent.value_or(0), 2) + " / " +
                     (agent.budget_limit ? format_number(*agent.budget_limit, 2) : std::string("?")) +
                     " units";
  if (agent.budget_paused) text += " (paused)";
  return text;
}

Tone probe_tone(const std::string& state) {
  if (state == "disagreement") return Tone::kError;
  if (state == "ok") return Tone::kOk;
  return Tone::kMuted;
}

}  // namespace rp::dashboard::ca_overview_ops
