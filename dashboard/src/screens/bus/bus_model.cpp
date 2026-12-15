#include "bus_model.hpp"

#include <cctype>
#include <cstddef>

namespace rp::dashboard::bus {

namespace {

void parse_int_array(const json_lite::Value* arr, std::vector<int>& out) {
  if (!arr || !arr->is_array()) return;
  for (const auto& id : arr->arr_val) {
    if (id.is_number()) out.push_back(static_cast<int>(id.int_val));
  }
}

void parse_string_array(const json_lite::Value* arr, std::vector<std::string>& out) {
  if (!arr || !arr->is_array()) return;
  for (const auto& v : arr->arr_val) {
    if (v.is_string()) out.push_back(v.str_val);
  }
}

std::string canonical_handle(const std::string& raw) {
  std::string out;
  out.reserve(raw.size());
  for (unsigned char ch : raw) {
    if (std::isalnum(ch)) {
      out.push_back(static_cast<char>(std::tolower(ch)));
    }
  }
  return out;
}

Claim parse_claim(const json_lite::Value& v) {
  Claim c;
  c.id = v.string_or("id");
  c.line = v.int_or("line");
  c.ts = v.string_or("ts");
  c.agent = v.string_or("agent");
  c.agent_label = v.string_or("agent_label");
  c.title = v.string_or("title");
  c.task = v.string_or("task");
  c.age_minutes = v.opt_int("age_minutes").value_or(-1);
  c.time_known = v.bool_or("time_known", true);
  c.stale = v.bool_or("stale");
  parse_string_array(v.find("files"), c.files);
  // Support both legacy Markdown key ("gpu_slots") and JSONL key ("gpu_slot_ids").
  if (const auto* ids = v.find("gpu_slots")) {
    parse_int_array(ids, c.gpu_slot_ids);
  } else if (const auto* ids_jsonl = v.find("gpu_slot_ids")) {
    parse_int_array(ids_jsonl, c.gpu_slot_ids);
  }
  return c;
}

void parse_claims(const json_lite::Value& root, const char* key, std::vector<Claim>& out) {
  const auto* arr = root.find(key);
  if (!arr || !arr->is_array()) return;
  for (const auto& v : arr->arr_val) {
    if (v.is_object()) out.push_back(parse_claim(v));
  }
}

}  // namespace

bool parse_report(const json_lite::Value& root, Report& out) {
  if (!root.is_object() || !root.find("open_claims")) return false;
  out = Report{};
  out.bus_path_name = root.string_or("bus_path_name");
  out.posts = root.int_or("posts");
  out.stale_after_minutes = root.int_or("stale_after_minutes", 120);
  parse_claims(root, "open_claims", out.open_claims);
  parse_claims(root, "stale", out.stale);
  if (const auto* gpu = root.find("gpu_slots")) {
    if (gpu->is_array()) {
      for (const auto& v : gpu->arr_val) {
        if (!v.is_object()) continue;
        GpuSlot s;
        s.slot = static_cast<int>(v.int_or("slot"));
        s.held = v.string_or("state") == "held";
        s.holder = v.string_or("holder");
        s.since = v.string_or("since");
        s.title = v.string_or("title");
        s.age_minutes = v.opt_int("age_minutes").value_or(-1);
        s.stale = v.bool_or("stale");
        out.gpu_slots.push_back(s);
      }
    }
  }
  return true;
}

bool parse_board_report(const json_lite::Value& root, BoardReport& out) {
  if (!root.is_object()) return false;
  const auto* arr = root.find("board");
  if (!arr || !arr->is_array()) return false;
  out = BoardReport{};
  out.bus_path_name = root.string_or("bus_path_name");
  out.posts = root.int_or("posts");
  for (const auto& v : arr->arr_val) {
    if (!v.is_object()) continue;
    BoardItem item;
    item.task = v.string_or("task");
    item.title = v.string_or("title");
    item.status = v.string_or("status", "open");
    item.assignee = v.string_or("assignee");
    item.from = v.string_or("from");
    item.updated_at = v.string_or("updated_at");
    item.last_event_id = v.string_or("last_event_id");
    if (const auto* refs = v.find("refs")) {
      if (refs->is_object()) {
        item.branch = refs->string_or("branch");
      }
    }
    out.items.push_back(std::move(item));
  }
  return true;
}

bool parse_questions_report(const json_lite::Value& root, QuestionsReport& out) {
  if (!root.is_object()) return false;
  const auto* arr = root.find("questions");
  if (!arr || !arr->is_array()) return false;
  out = QuestionsReport{};
  out.bus_path_name = root.string_or("bus_path_name");
  out.posts = root.int_or("posts");
  out.all_count = root.int_or("all_count", static_cast<int64_t>(arr->arr_val.size()));
  out.waiting_count = root.int_or("waiting_for_overseer_count", root.int_or("waiting_count", -1));
  int64_t computed_waiting = 0;
  for (const auto& v : arr->arr_val) {
    if (!v.is_object()) continue;
    Question q;
    q.id = v.string_or("id");
    q.ts = v.string_or("ts");
    q.from = v.string_or("from");
    q.task = v.string_or("task");
    q.title = v.string_or("title");
    q.body = v.string_or("body");
    q.answered = v.bool_or("answered");
    if (const auto* to_val = v.find("to")) {
      if (to_val->is_array()) {
        parse_string_array(to_val, q.to);
      } else if (to_val->is_string() && !to_val->str_val.empty()) {
        q.to.push_back(to_val->str_val);
      }
    }
    if (const auto* ato = v.find("addressed_to_overseer"); ato && ato->is_bool()) {
      q.addressed_to_overseer = ato->bool_val;
    } else {
      q.addressed_to_overseer = is_addressed_to_overseer(q.to);
    }
    if (!q.answered && q.addressed_to_overseer) ++computed_waiting;
    if (const auto* opts = v.find("options")) {
      if (opts->is_array()) {
        for (const auto& o : opts->arr_val) {
          if (!o.is_object()) continue;
          QuestionOption opt;
          opt.key = o.string_or("key");
          opt.label = o.string_or("label");
          if (!opt.key.empty() || !opt.label.empty()) q.options.push_back(std::move(opt));
        }
      }
    }
    if (const auto* ans = v.find("answers")) {
      if (ans->is_array()) {
        for (const auto& a : ans->arr_val) {
          if (!a.is_object()) continue;
          QuestionAnswer qa;
          qa.id = a.string_or("id");
          qa.ts = a.string_or("ts");
          qa.from = a.string_or("from");
          qa.body = a.string_or("body");
          q.answers.push_back(std::move(qa));
        }
      }
    }
    out.questions.push_back(std::move(q));
  }
  if (out.waiting_count < 0) out.waiting_count = computed_waiting;
  return true;
}

bool parse_feed_report(const json_lite::Value& root, FeedReport& out) {
  if (!root.is_object()) return false;
  const auto* arr = root.find("events");
  if (!arr || !arr->is_array()) return false;
  out = FeedReport{};
  out.bus_path_name = root.string_or("bus_path_name");
  out.posts = root.int_or("posts");
  for (const auto& v : arr->arr_val) {
    if (!v.is_object()) continue;
    FeedEvent ev;
    ev.id = v.string_or("id");
    ev.line = v.int_or("line");
    ev.when = v.string_or("when");
    if (ev.when.empty()) ev.when = v.string_or("ts");
    ev.agent = v.string_or("agent");
    if (ev.agent.empty()) ev.agent = v.string_or("from");
    ev.kind = v.string_or("kind");
    if (ev.kind.empty()) ev.kind = v.string_or("type");
    ev.task = v.string_or("task");
    ev.status = v.string_or("status");
    ev.title = v.string_or("title");
    ev.body = v.string_or("body");
    ev.time_known = v.bool_or("time_known", true);
    out.events.push_back(std::move(ev));
  }
  return true;
}

std::string format_age(int64_t minutes) {
  if (minutes < 0) return "?";
  if (minutes < 60) return std::to_string(minutes) + "m";
  const int64_t m = minutes % 60;
  return std::to_string(minutes / 60) + "h" + (m < 10 ? "0" : "") + std::to_string(m);
}

std::string slot_line(const GpuSlot& slot) {
  std::string s = "slot " + std::to_string(slot.slot) + ": ";
  if (!slot.held) return s + "free";
  s += "held by " + (slot.holder.empty() ? std::string("?") : slot.holder);
  if (!slot.since.empty()) {
    std::string when = slot.since;
    const auto t = when.find('T');
    if (t != std::string::npos) when[t] = ' ';
    s += " since " + when;
  }
  s += " (" + format_age(slot.age_minutes) + ")";
  if (slot.stale) s += " STALE";
  if (!slot.title.empty()) s += " - " + slot.title;
  return s;
}

std::string slots_text(const std::vector<int>& ids) {
  if (ids.empty()) return "";
  std::string s = "slot ";
  for (size_t i = 0; i < ids.size(); ++i) {
    if (i) s += ", ";
    s += std::to_string(ids[i]);
  }
  return s;
}

std::string summary_line(const Report& report) {
  size_t held = 0;
  for (const auto& s : report.gpu_slots) held += s.held ? 1 : 0;
  const size_t n = report.open_claims.size();
  return std::to_string(n) + (n == 1 ? " open claim, " : " open claims, ") +
         std::to_string(report.stale.size()) + " stale; GPU: " + std::to_string(held) + " held, " +
         std::to_string(report.gpu_slots.size() - held) + " free";
}

std::string board_summary_line(const BoardReport& board) {
  size_t open_n = 0;
  size_t prog_n = 0;
  size_t blocked_n = 0;
  size_t review_n = 0;
  size_t done_n = 0;
  for (const auto& item : board.items) {
    if (item.status == "open") {
      ++open_n;
    } else if (item.status == "in_progress") {
      ++prog_n;
    } else if (item.status == "blocked") {
      ++blocked_n;
    } else if (item.status == "review") {
      ++review_n;
    } else if (item.status == "done") {
      ++done_n;
    }
  }
  const size_t total = board.items.size();
  std::string out = std::to_string(total) + (total == 1 ? " task" : " tasks");
  if (total == 0) return out;
  std::vector<std::string> parts;
  if (open_n) parts.push_back(std::to_string(open_n) + " open");
  if (prog_n) parts.push_back(std::to_string(prog_n) + " in_progress");
  if (blocked_n) parts.push_back(std::to_string(blocked_n) + " blocked");
  if (review_n) parts.push_back(std::to_string(review_n) + " review");
  if (done_n) parts.push_back(std::to_string(done_n) + " done");
  if (parts.empty()) return out;
  out += " (";
  for (size_t i = 0; i < parts.size(); ++i) {
    if (i) out += ", ";
    out += parts[i];
  }
  out += ")";
  return out;
}

bool is_addressed_to_overseer(const std::vector<std::string>& to) {
  if (to.empty()) return true;
  for (const auto& recipient : to) {
    const std::string key = canonical_handle(recipient);
    if (key == "overseer" || key == "cross" || key == "overseercross") {
      return true;
    }
  }
  return false;
}

int waiting_on_cross_count(const BusState& state) {
  int count = 0;
  for (const auto& q : state.questions) {
    if (!q.answered && q.addressed_to_overseer) ++count;
  }
  return count;
}

const Question* newest_waiting_question(const BusState& state) {
  const Question* best = nullptr;
  for (const auto& q : state.questions) {
    if (q.answered || !q.addressed_to_overseer) continue;
    if (!best || q.ts >= best->ts) {
      best = &q;
    }
  }
  return best;
}

const Question* oldest_waiting_question(const BusState& state) {
  const Question* best = nullptr;
  for (const auto& q : state.questions) {
    if (q.answered || !q.addressed_to_overseer) continue;
    if (!best) {
      best = &q;
      continue;
    }
    if (best->ts.empty() && !q.ts.empty()) {
      best = &q;
    } else if (!q.ts.empty() && q.ts < best->ts) {
      best = &q;
    }
  }
  return best;
}

std::string format_waiting_age(int64_t minutes) {
  if (minutes < 0) return "?";
  if (minutes == 0) return "<1m";
  if (minutes < 60) return std::to_string(minutes) + "m";
  const int64_t hours = minutes / 60;
  const int64_t rem_m = minutes % 60;
  if (hours < 24) {
    if (rem_m == 0) return std::to_string(hours) + "h";
    return std::to_string(hours) + "h " + std::to_string(rem_m) + "m";
  }
  const int64_t days = hours / 24;
  const int64_t rem_h = hours % 24;
  if (rem_h == 0) return std::to_string(days) + "d";
  return std::to_string(days) + "d " + std::to_string(rem_h) + "h";
}

namespace {

int64_t days_from_civil(int64_t y, unsigned m, unsigned d) {
  y -= m <= 2 ? 1 : 0;
  const int64_t era = (y >= 0 ? y : y - 399) / 400;
  const unsigned yoe = static_cast<unsigned>(y - era * 400);
  const unsigned doy = (153 * (m + (m > 2 ? -3 : 9)) + 2) / 5 + d - 1;
  const unsigned doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
  return era * 146097 + static_cast<int64_t>(doe) - 719468;
}

bool parse_iso_utc_epoch(const std::string& iso, int64_t& out_secs) {
  // Accepts "YYYY-MM-DDTHH:MM", "YYYY-MM-DDTHH:MM:SS", with optional fractional
  // seconds and trailing 'Z' or "+HH:MM" / "-HH:MM" offset.
  if (iso.size() < 16) return false;
  auto digits = [&](size_t pos, size_t len, int& val) -> bool {
    if (pos + len > iso.size()) return false;
    int v = 0;
    for (size_t i = 0; i < len; ++i) {
      const char ch = iso[pos + i];
      if (ch < '0' || ch > '9') return false;
      v = v * 10 + (ch - '0');
    }
    val = v;
    return true;
  };
  int year = 0, mon = 0, day = 0, hour = 0, min = 0, sec = 0;
  if (iso[4] != '-' || iso[7] != '-' || (iso[10] != 'T' && iso[10] != ' ') || iso[13] != ':') {
    return false;
  }
  if (!digits(0, 4, year) || !digits(5, 2, mon) || !digits(8, 2, day) ||
      !digits(11, 2, hour) || !digits(14, 2, min)) {
    return false;
  }
  size_t pos = 16;
  if (pos < iso.size() && iso[pos] == ':') {
    if (!digits(pos + 1, 2, sec)) return false;
    pos += 3;
  }
  if (pos < iso.size() && iso[pos] == '.') {
    ++pos;
    while (pos < iso.size() && iso[pos] >= '0' && iso[pos] <= '9') ++pos;
  }
  int64_t tz_offset_secs = 0;
  if (pos < iso.size() && (iso[pos] == '+' || iso[pos] == '-')) {
    const int sign = (iso[pos] == '+') ? 1 : -1;
    int tzh = 0, tzm = 0;
    if (digits(pos + 1, 2, tzh)) {
      size_t mpos = pos + 3;
      if (mpos < iso.size() && iso[mpos] == ':') ++mpos;
      digits(mpos, 2, tzm);
      tz_offset_secs = sign * (static_cast<int64_t>(tzh) * 3600 + static_cast<int64_t>(tzm) * 60);
    }
  }
  if (mon < 1 || mon > 12 || day < 1 || day > 31 || hour > 23 || min > 59 || sec > 60) {
    return false;
  }
  const int64_t days = days_from_civil(year, static_cast<unsigned>(mon), static_cast<unsigned>(day));
  out_secs = days * 86400 + static_cast<int64_t>(hour) * 3600 + static_cast<int64_t>(min) * 60 +
             static_cast<int64_t>(sec) - tz_offset_secs;
  return true;
}

}  // namespace

int64_t oldest_waiting_age_minutes(const BusState& state, int64_t now_utc_secs) {
  if (now_utc_secs <= 0) return -1;
  const Question* oldest = oldest_waiting_question(state);
  if (!oldest || oldest->ts.empty()) return -1;
  int64_t ts_secs = 0;
  if (!parse_iso_utc_epoch(oldest->ts, ts_secs)) return -1;
  const int64_t diff = now_utc_secs - ts_secs;
  if (diff <= 0) return 0;
  return diff / 60;
}

std::string questions_summary_line(const QuestionsReport& report) {
  const int64_t waiting =
      report.questions.empty() ? report.waiting_count : waiting_on_cross_count(report);
  return std::to_string(waiting) + " waiting on Cross (" +
         std::to_string(report.all_count) + " total)";
}

std::string feed_summary_line(const FeedReport& feed) {
  const size_t n = feed.events.size();
  return std::to_string(n) + (n == 1 ? " event" : " events");
}

}  // namespace rp::dashboard::bus
