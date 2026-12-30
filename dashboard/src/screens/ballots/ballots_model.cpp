#include "ballots_model.hpp"

#include <algorithm>
#include <cctype>

#include "core/json/json_lite.hpp"

namespace rp::dashboard::ballots {

namespace {

using json_lite::Value;

std::string to_lower(std::string_view sv) {
  std::string out(sv);
  std::transform(out.begin(), out.end(), out.begin(),
                 [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
  return out;
}

std::string get_str(const Value& obj, std::string_view key, const std::string& fallback = "") {
  if (!obj.is_object()) return fallback;
  const Value* v = obj.find(key);
  return (v && v->is_string()) ? v->str_val : fallback;
}

int get_int(const Value& obj, std::string_view key, int fallback = 0) {
  if (!obj.is_object()) return fallback;
  const Value* v = obj.find(key);
  return (v && v->is_number()) ? static_cast<int>(v->int_val) : fallback;
}

double get_double(const Value& obj, std::string_view key, double fallback = 0.0) {
  if (!obj.is_object()) return fallback;
  const Value* v = obj.find(key);
  return (v && v->is_number()) ? v->double_val : fallback;
}

bool get_bool(const Value& obj, std::string_view key, bool fallback = false) {
  if (!obj.is_object()) return fallback;
  const Value* v = obj.find(key);
  return (v && v->is_bool()) ? v->bool_val : fallback;
}

std::optional<BallotVote> parse_vote(const Value& v) {
  if (!v.is_object()) return std::nullopt;
  BallotVote out;
  out.ts = get_str(v, "ts");
  out.item_id = get_str(v, "item_id");
  out.choice = get_str(v, "choice");
  out.reviewer = get_str(v, "reviewer");
  out.note = get_str(v, "note");
  if (const Value* rec = v.find("recall"); rec && rec->is_object()) {
    for (const auto& [k, val] : rec->obj_val) {
      if (val.is_string()) out.recall[k] = val.str_val;
    }
  }
  if (const Value* inc = v.find("include_in_draft"); inc && inc->is_bool()) {
    out.include_in_draft = inc->bool_val;
  }
  if (out.choice.empty()) return std::nullopt;
  return out;
}

std::optional<BallotItem> parse_item_object(const Value& row, bool default_answer_first) {
  if (!row.is_object()) return std::nullopt;
  BallotItem item;
  item.item_id = get_str(row, "item_id");
  if (item.item_id.empty()) return std::nullopt;
  item.label = get_str(row, "label");
  item.has_image_a = get_bool(row, "has_image_a");
  item.has_image_b = get_bool(row, "has_image_b");

  item.answer_first = get_bool(row, "answer_first", default_answer_first);
  item.sealed_proposal_count = get_int(row, "sealed_proposal_count", 0);
  item.category = get_str(row, "category");
  item.prompt = get_str(row, "prompt");
  item.context = get_str(row, "context");
  item.human_answer = get_str(row, "human_answer");
  const bool raw_revealed = get_bool(row, "revealed", !item.answer_first);
  item.revealed =
      item.answer_first ? (raw_revealed && has_non_empty_answer(item.human_answer)) : raw_revealed;

  if (!item.answer_first || item.revealed) {
    if (const Value* props = row.find("agent_proposals"); props && props->is_array()) {
      for (const Value& p : props->arr_val) {
        if (!p.is_object()) continue;
        AgentProposal ap;
        ap.option_id = get_str(p, "option_id");
        ap.agent = get_str(p, "agent");
        ap.answer = get_str(p, "answer");
        ap.rationale = get_str(p, "rationale");
        if (!ap.answer.empty() || !ap.rationale.empty()) {
          item.agent_proposals.push_back(std::move(ap));
        }
      }
    }
  }
  if (item.sealed_proposal_count == 0 && !item.agent_proposals.empty()) {
    item.sealed_proposal_count = static_cast<int>(item.agent_proposals.size());
  }

  if (const Value* tgt = row.find("targets"); tgt && tgt->is_object()) {
    item.target_prop = get_str(*tgt, "prop");
    item.target_colour = get_str(*tgt, "colour");
  }
  item.stratum = get_str(row, "stratum");
  item.split = get_str(row, "split");
  item.sheet = get_str(row, "sheet");
  item.view = get_str(row, "view");
  item.lock_sha256 = get_str(row, "lock_sha256");
  item.view_sha256 = get_str(row, "view_sha256");
  item.tag = get_str(row, "tag");
  item.field = get_str(row, "field");
  item.slot = get_str(row, "slot");
  item.score = get_double(row, "score");
  item.checked = get_bool(row, "checked");
  if (const Value* vote = row.find("vote"); vote && vote->is_object()) {
    item.vote = parse_vote(*vote);
  }
  return item;
}

}  // namespace

bool has_non_empty_answer(std::string_view text) {
  return std::any_of(text.begin(), text.end(),
                     [](unsigned char c) { return !std::isspace(c); });
}

bool is_answer_gate_locked(const BallotDetail& detail, const BallotItem& item) {
  const bool af = detail.answer_first || item.answer_first || detail.kind == "answer_first";
  if (!af) return false;
  return !item.revealed || !has_non_empty_answer(item.human_answer);
}

BallotListState parse_ballot_list(const std::string& json_text) {
  BallotListState state;
  Value root;
  if (!json_lite::parse(json_text, root) || !root.is_object()) return state;
  state.total_ballots = get_int(root, "total_ballots", 0);

  if (const Value* fams = root.find("families"); fams && fams->is_array()) {
    for (const Value& f : fams->arr_val) {
      if (!f.is_object()) continue;
      BallotFamilySummary fs;
      fs.kind = get_str(f, "kind");
      fs.label = get_str(f, "label");
      fs.issue = get_str(f, "issue");
      fs.ballots = get_int(f, "ballots");
      fs.total_items = get_int(f, "total_items");
      fs.voted_items = get_int(f, "voted_items");
      state.families.push_back(std::move(fs));
    }
  }

  if (const Value* arr = root.find("ballots"); arr && arr->is_array()) {
    for (const Value& b : arr->arr_val) {
      if (!b.is_object()) continue;
      BallotSummary bs;
      bs.slug = get_str(b, "slug");
      bs.kind = get_str(b, "kind");
      bs.kind_label = get_str(b, "kind_label");
      bs.arm = get_str(b, "arm");
      bs.title = get_str(b, "title");
      bs.issue = get_str(b, "issue");
      bs.total = get_int(b, "total");
      bs.voted = get_int(b, "voted");
      bs.remaining = get_int(b, "remaining");
      bs.status = get_str(b, "status");
      if (!bs.slug.empty()) state.ballots.push_back(std::move(bs));
    }
  }
  return state;
}

BallotDetail parse_ballot_detail(const std::string& json_text) {
  BallotDetail detail;
  Value root;
  if (!json_lite::parse(json_text, root) || !root.is_object()) return detail;

  detail.slug = get_str(root, "slug");
  detail.kind = get_str(root, "kind");
  detail.kind_label = get_str(root, "kind_label");
  detail.arm = get_str(root, "arm");
  detail.sheet_id = get_str(root, "sheet_id");
  detail.title = get_str(root, "title");
  detail.issue = get_str(root, "issue");
  detail.answer_first = get_bool(root, "answer_first", detail.kind == "answer_first");
  detail.total = get_int(root, "total");
  detail.voted = get_int(root, "voted");
  detail.remaining = get_int(root, "remaining");
  detail.status = get_str(root, "status");

  if (const Value* arr = root.find("items"); arr && arr->is_array()) {
    for (const Value& row : arr->arr_val) {
      if (auto item = parse_item_object(row, detail.answer_first); item.has_value()) {
        detail.items.push_back(std::move(*item));
      }
    }
  }
  return detail;
}

std::optional<BallotItem> parse_answer_reply_item(const std::string& json_text,
                                                  bool default_answer_first) {
  Value root;
  if (!json_lite::parse(json_text, root) || !root.is_object()) return std::nullopt;
  const Value* item_val = root.find("item");
  if (!item_val || !item_val->is_object()) return std::nullopt;
  return parse_item_object(*item_val, default_answer_first);
}

std::vector<BallotSummary> filter_ballots(const std::vector<BallotSummary>& items,
                                          const std::string& family_kind,
                                          const std::string& query) {
  const std::string q = to_lower(query);
  std::vector<BallotSummary> out;
  for (const auto& b : items) {
    if (!family_kind.empty() && family_kind != "all" && b.kind != family_kind) continue;
    if (!q.empty()) {
      const bool match = to_lower(b.title).find(q) != std::string::npos ||
                         to_lower(b.slug).find(q) != std::string::npos ||
                         to_lower(b.issue).find(q) != std::string::npos ||
                         to_lower(b.arm).find(q) != std::string::npos ||
                         to_lower(b.kind_label).find(q) != std::string::npos;
      if (!match) continue;
    }
    out.push_back(b);
  }
  return out;
}

int next_unvoted_index(const BallotDetail& detail, int start_index) {
  const int n = static_cast<int>(detail.items.size());
  if (n == 0) return -1;
  const int begin = std::clamp(start_index, 0, n - 1);
  for (int offset = 0; offset < n; ++offset) {
    const int idx = (begin + offset) % n;
    if (!detail.items[static_cast<size_t>(idx)].vote.has_value()) return idx;
  }
  return -1;
}

std::vector<ChoiceOption> choice_options_for_kind(const std::string& kind) {
  if (kind == "card_bakeoff") {
    return {
        {"A", "Pick A", "1"},
        {"B", "Pick B", "2"},
        {"tie", "Tie", "3"},
    };
  }
  if (kind == "tag_proposals") {
    return {
        {"accurate", "Accurate", "1"},
        {"inaccurate", "Inaccurate", "2"},
        {"uncertain", "Uncertain", "3"},
    };
  }
  if (kind == "answer_first") {
    return {
        {"mine", "Keep Mine", "1"},
        {"adopt", "Adopt Agent", "2"},
        {"synthesize", "Synthesize", "3"},
    };
  }
  // identity_pilot and same_char_trial
  return {
      {"same", "Same person", "1"},
      {"different", "Different", "2"},
      {"uncertain", "Uncertain", "3"},
  };
}

std::string build_answer_payload(const BallotItem& item, const std::string& human_answer,
                                 const std::string& reviewer) {
  std::vector<std::pair<std::string, Value>> fields;
  fields.emplace_back("item_id", Value::string(item.item_id));
  fields.emplace_back("action", Value::string("answer"));
  fields.emplace_back("human_answer", Value::string(human_answer));
  fields.emplace_back("reviewer", Value::string(reviewer));
  return json_lite::dump(Value::object(std::move(fields)));
}

std::string build_vote_payload(const BallotDetail& detail, const BallotItem& item,
                               const std::string& choice, const std::string& reviewer,
                               const std::string& note,
                               const std::map<std::string, std::string>& recall,
                               std::optional<bool> include_in_draft) {
  std::vector<std::pair<std::string, Value>> fields;
  fields.emplace_back("item_id", Value::string(item.item_id));
  fields.emplace_back("choice", Value::string(choice));
  fields.emplace_back("reviewer", Value::string(reviewer));
  fields.emplace_back("note", Value::string(note));
  if ((detail.answer_first || item.answer_first || detail.kind == "answer_first") &&
      has_non_empty_answer(item.human_answer)) {
    fields.emplace_back("human_answer", Value::string(item.human_answer));
  }
  if (detail.kind == "card_bakeoff" && detail.arm == "tags") {
    for (const auto& [k, v] : recall) {
      if (v == "yes" || v == "no") fields.emplace_back(k, Value::string(v));
    }
  }
  if (detail.kind == "tag_proposals" && include_in_draft.has_value()) {
    fields.emplace_back("include_in_draft", Value::boolean(*include_in_draft));
  }
  return json_lite::dump(Value::object(std::move(fields)));
}

}  // namespace rp::dashboard::ballots
