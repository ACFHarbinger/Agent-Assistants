// M-UX-30 (#60) findings cards, verdict history and review-time store.
#include "dataset_aids.hpp"

#include "core/json/json.hpp"
#include "dataset_model.hpp"

#include <chrono>
#include <cstdio>
#include <ctime>
#include <filesystem>
#include <fstream>
#include <sstream>

namespace rp::dashboard::dataset {

namespace {

using rp::dashboard::json::JsonValue;
using rp::dashboard::json::json_parse;
using rp::dashboard::json::json_stringify;

std::string store_file(const std::string& data_root, const char* name) {
  return dataset_store_dir(data_root) + "/" + name;
}

bool ensure_store_dir(const std::string& data_root) {
  std::error_code ec;
  std::filesystem::create_directories(dataset_store_dir(data_root), ec);
  return !ec;
}

std::string iso_date_prefix(const std::string& iso) {
  return iso.size() >= 10 ? iso.substr(0, 10) : iso;
}

// Days since 1970-01-01 for a YYYY-MM-DD date, or nullopt if the date is bad.
std::optional<long long> ymd_to_days(const std::string& ymd) {
  if (ymd.size() < 10 || ymd[4] != '-' || ymd[7] != '-') return std::nullopt;
  int year = 0, month = 0, day = 0;
  if (std::sscanf(ymd.c_str(), "%d-%d-%d", &year, &month, &day) != 3) return std::nullopt;
  if (month < 1 || month > 12 || day < 1 || day > 31) return std::nullopt;
  year -= month <= 2;
  const int era = (year >= 0 ? year : year - 399) / 400;
  const unsigned yoe = static_cast<unsigned>(year - era * 400);
  const unsigned doy = (153u * static_cast<unsigned>(month + (month > 2 ? -3 : 9)) + 2u) / 5u +
                       static_cast<unsigned>(day) - 1u;
  const unsigned doe = yoe * 365u + yoe / 4u - yoe / 100u + doy;
  return static_cast<long long>(era) * 146097LL + static_cast<long long>(doe) - 719468LL;
}

JsonValue verdict_to_json(const VerdictRecord& record) {
  JsonValue obj = JsonValue::make_object();
  obj.object["id"] = JsonValue::make_string(record.id);
  obj.object["asset"] = JsonValue::make_string(record.change.asset);
  obj.object["field"] = JsonValue::make_string(record.change.field);
  obj.object["old_value"] = JsonValue::make_string(record.change.old_value);
  obj.object["new_value"] = JsonValue::make_string(record.change.new_value);
  obj.object["expected_effect"] = JsonValue::make_string(record.change.expected_effect);
  obj.object["verdict"] = JsonValue::make_string(verdict_word(record.verdict));
  obj.object["recorded_at"] = JsonValue::make_string(record.recorded_at);
  return obj;
}

bool verdict_from_json(const JsonValue& obj, VerdictRecord& out) {
  if (!obj.is_object()) return false;
  const auto parsed = parse_verdict(obj.at("verdict").as_string());
  if (!parsed.has_value()) return false;
  out.id = obj.at("id").as_string();
  out.change.asset = obj.at("asset").as_string();
  out.change.field = obj.at("field").as_string();
  out.change.old_value = obj.at("old_value").as_string();
  out.change.new_value = obj.at("new_value").as_string();
  out.change.expected_effect = obj.at("expected_effect").as_string();
  out.verdict = *parsed;
  out.recorded_at = obj.at("recorded_at").as_string();
  return !out.change.field.empty();
}

JsonValue span_to_json(const ReviewSpan& span) {
  JsonValue obj = JsonValue::make_object();
  obj.object["asset"] = JsonValue::make_string(span.asset);
  obj.object["started_at"] = JsonValue::make_string(span.started_at);
  obj.object["ended_at"] = JsonValue::make_string(span.ended_at);
  obj.object["duration_ms"] = JsonValue::make_number(static_cast<double>(span.duration_ms));
  return obj;
}

bool span_from_json(const JsonValue& obj, ReviewSpan& out) {
  if (!obj.is_object()) return false;
  out.asset = obj.at("asset").as_string();
  out.started_at = obj.at("started_at").as_string();
  out.ended_at = obj.at("ended_at").as_string();
  out.duration_ms = obj.at("duration_ms").as_int();
  return !out.asset.empty();
}

template <typename T, typename Parse>
std::vector<T> load_jsonl(const std::string& path, Parse parse) {
  std::vector<T> out;
  std::ifstream in(path);
  if (!in) return out;
  std::string line;
  while (std::getline(in, line)) {
    if (line.empty()) continue;
    JsonValue root;
    if (!json_parse(line, root)) continue;
    T item;
    if (parse(root, item)) out.push_back(std::move(item));
  }
  return out;
}

bool append_jsonl(const std::string& data_root, const char* name, const JsonValue& obj) {
  if (data_root.empty() || !ensure_store_dir(data_root)) return false;
  std::ofstream out(store_file(data_root, name), std::ios::app);
  if (!out) return false;
  out << json_stringify(obj) << '\n';
  return static_cast<bool>(out);
}

}  // namespace

std::vector<SetWarning> warnings_from_json(const std::string& body) {
  std::vector<SetWarning> out;
  JsonValue root;
  if (!json_parse(body, root) || !root.is_object()) return out;
  const JsonValue& warnings = root.at("warnings");
  if (!warnings.is_array()) return out;
  for (const JsonValue& item : warnings.array) {
    SetWarning warning;
    warning.image = item.at("image").as_string();
    warning.bucket = item.at("bucket").as_string();
    warning.code = item.at("code").as_string();
    warning.message = item.at("message").as_string();
    out.push_back(std::move(warning));
  }
  return out;
}

std::vector<FindingCard> finding_cards(const std::vector<SetWarning>& warnings) {
  std::vector<FindingCard> out;
  out.reserve(warnings.size());
  for (const SetWarning& warning : warnings) {
    FindingCard card;
    card.warning = warning;
    if (!warning.image.empty()) {
      card.action = "select";
      card.select_images.push_back(warning.image);
    }
    out.push_back(std::move(card));
  }
  return out;
}

std::string set_warnings_url(const std::string& set_id) {
  return "/sets/" + url_encode(set_id) + "/warnings";
}

std::string sets_list_url() { return "/sets"; }

std::string verdict_word(EditVerdict verdict) {
  switch (verdict) {
    case EditVerdict::Better:
      return "Better";
    case EditVerdict::Same:
      return "Same";
    case EditVerdict::Worse:
      return "Worse";
    case EditVerdict::Unsure:
      return "Unsure";
  }
  return "Unsure";
}

std::optional<EditVerdict> parse_verdict(const std::string& word) {
  if (word == "Better") return EditVerdict::Better;
  if (word == "Same") return EditVerdict::Same;
  if (word == "Worse") return EditVerdict::Worse;
  if (word == "Unsure") return EditVerdict::Unsure;
  return std::nullopt;
}

std::string dataset_store_dir(const std::string& data_root) {
  return data_root + "/dashboard/dataset";
}

std::string utc_now_iso() {
  const auto now = std::chrono::system_clock::now();
  const std::time_t t = std::chrono::system_clock::to_time_t(now);
  std::tm tm{};
  gmtime_r(&t, &tm);
  char buf[32];
  std::strftime(buf, sizeof(buf), "%Y-%m-%dT%H:%M:%SZ", &tm);
  return buf;
}

bool append_verdict(const std::string& data_root, const VerdictRecord& record) {
  if (record.change.field.empty()) return false;
  return append_jsonl(data_root, "verdicts.jsonl", verdict_to_json(record));
}

std::vector<VerdictRecord> load_verdicts(const std::string& data_root) {
  if (data_root.empty()) return {};
  return load_jsonl<VerdictRecord>(store_file(data_root, "verdicts.jsonl"), verdict_from_json);
}

std::optional<std::string> structural_suggestion(const std::vector<VerdictRecord>& history,
                                                 const std::string& field) {
  int consecutive_same = 0;
  for (auto it = history.rbegin(); it != history.rend(); ++it) {
    if (it->change.field != field) continue;
    if (it->verdict == EditVerdict::Same) {
      ++consecutive_same;
      if (consecutive_same >= 2) {
        return "Repeated Same on " + field +
               ": try a structural change (set composition, caption scheme or split), "
               "not another single-field nudge.";
      }
    } else {
      break;
    }
  }
  return std::nullopt;
}

std::string verdict_history_citation(const std::vector<VerdictRecord>& history) {
  if (history.empty()) return "verdict history: none";
  std::ostringstream out;
  out << "verdict history:";
  for (const VerdictRecord& record : history) {
    out << ' ' << record.change.field << '=' << verdict_word(record.verdict);
  }
  return out.str();
}

std::string journal_row_citing_history(const std::string& row_id,
                                       const std::vector<VerdictRecord>& history) {
  const std::string citation = verdict_history_citation(history);
  return "| " + row_id + " | dataset | 1 | " + citation + " | — | — | pending | — |";
}

bool append_review_span(const std::string& data_root, const ReviewSpan& span) {
  if (span.asset.empty() || span.duration_ms < 0) return false;
  return append_jsonl(data_root, "review_time.jsonl", span_to_json(span));
}

std::vector<ReviewSpan> load_review_spans(const std::string& data_root) {
  if (data_root.empty()) return {};
  return load_jsonl<ReviewSpan>(store_file(data_root, "review_time.jsonl"), span_from_json);
}

std::map<std::string, long long> sum_review_ms_for_week(const std::vector<ReviewSpan>& spans,
                                                        const std::string& week_end_yyyy_mm_dd) {
  std::map<std::string, long long> out;
  const auto end_days = ymd_to_days(week_end_yyyy_mm_dd);
  if (!end_days.has_value()) return out;
  const long long start_days = *end_days - 6;
  for (const ReviewSpan& span : spans) {
    const auto day = ymd_to_days(iso_date_prefix(span.ended_at));
    if (!day.has_value()) continue;
    if (*day < start_days || *day > *end_days) continue;
    out[span.asset] += span.duration_ms;
  }
  return out;
}

void PassiveReviewTimer::start(const std::string& asset, const std::string& started_at) {
  running_ = !asset.empty();
  asset_ = asset;
  started_at_ = started_at;
}

std::optional<ReviewSpan> PassiveReviewTimer::stop(const std::string& ended_at, long long duration_ms) {
  if (!running_) return std::nullopt;
  ReviewSpan span;
  span.asset = asset_;
  span.started_at = started_at_;
  span.ended_at = ended_at;
  span.duration_ms = duration_ms < 0 ? 0 : duration_ms;
  running_ = false;
  asset_.clear();
  started_at_.clear();
  return span;
}

}  // namespace rp::dashboard::dataset
