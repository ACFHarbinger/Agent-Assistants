#include "blind_model.hpp"

#include <cstdio>
#include <iomanip>
#include <locale>
#include <sstream>
#include <string_view>

namespace rp::dashboard::blind {

const std::vector<Choice> kChoices = {Choice::Left, Choice::Right, Choice::Neither,
                                      Choice::CannotTell};

Choice parse_choice(const std::string& s) {
  if (s == "left") return Choice::Left;
  if (s == "right") return Choice::Right;
  if (s == "neither") return Choice::Neither;
  return Choice::CannotTell;
}

std::string choice_label(Choice c) {
  switch (c) {
    case Choice::Left: return "Left";
    case Choice::Right: return "Right";
    case Choice::Neither: return "Neither";
    case Choice::CannotTell: return "Cannot tell";
  }
  return "Cannot tell";
}

std::string choice_value(Choice c) {
  switch (c) {
    case Choice::Left: return "left";
    case Choice::Right: return "right";
    case Choice::Neither: return "neither";
    case Choice::CannotTell: return "cannot_tell";
  }
  return "cannot_tell";
}

bool parse_pack_list(const json_lite::Value& root, std::vector<std::string>& packs_out) {
  const auto* packs = root.find("packs");
  if (!packs || !packs->is_array()) return false;
  packs_out.clear();
  for (const auto& p : packs->arr_val) {
    if (p.is_string()) packs_out.push_back(p.str_val);
  }
  return true;
}

bool parse_pack_info(const json_lite::Value& root, PackInfo& out) {
  if (!root.is_object()) return false;
  out = PackInfo{};
  out.pack = root.string_or("pack");
  auto read_strs = [](const json_lite::Value* a, std::vector<std::string>& dst) {
    if (a && a->is_array()) {
      for (const auto& s : a->arr_val) {
        if (s.is_string()) dst.push_back(s.str_val);
      }
    }
  };
  read_strs(root.find("pairs"), out.pairs);
  read_strs(root.find("choices"), out.choices);
  if (const auto* rev = root.find("reviewers")) {
    if (rev->is_array()) {
      for (const auto& r : rev->arr_val) {
        out.reviewers.push_back({r.string_or("name"), r.bool_or("submitted")});
      }
    }
  }
  out.revealed = root.bool_or("revealed");
  return true;
}

bool parse_review(const json_lite::Value& root, ReviewDraft& out) {
  if (!root.is_object()) return false;
  out = ReviewDraft{};
  out.exists = root.bool_or("exists");
  out.submitted = root.bool_or("submitted");
  if (const auto* c = root.find("criteria")) {
    if (c->is_array()) {
      for (const auto& s : c->arr_val) {
        if (s.is_string()) out.criteria.push_back(s.str_val);
      }
    }
  }
  if (const auto* picks = root.find("picks")) {
    if (picks->is_object()) {
      for (const auto& kv : picks->obj_val) {
        Pick p;
        p.choice = parse_choice(kv.second.string_or("choice"));
        p.note = kv.second.string_or("note");
        p.sha256 = kv.second.string_or("sha256");
        p.wrong_for_character = kv.second.bool_or("wrong_for_character");
        if (const auto* crit = kv.second.find("criteria")) {
          if (crit->is_object()) {
            for (const auto& ck : crit->obj_val) {
              if (ck.second.is_string()) p.criteria[ck.first] = parse_choice(ck.second.str_val);
            }
          }
        }
        out.picks[kv.first] = std::move(p);
      }
    }
  }
  return true;
}

bool parse_reveal(const json_lite::Value& root, Reveal& out) {
  if (!root.is_object()) return false;
  out = Reveal{};
  if (const auto* pairs = root.find("pairs")) {
    if (pairs->is_array()) {
      for (const auto& p : pairs->arr_val) {
        out.pairs.push_back({p.string_or("pair"), p.string_or("left_is"), p.string_or("variant"),
                             p.string_or("seed")});
      }
    }
  }
  auto read_counts = [](const json_lite::Value* v,
                        std::map<std::string, std::map<std::string, int64_t>>& dst) {
    if (!v || !v->is_object()) return;
    for (const auto& choice_kv : v->obj_val) {
      if (!choice_kv.second.is_object()) continue;
      for (const auto& pair_kv : choice_kv.second.obj_val) {
        if (pair_kv.second.is_number()) dst[choice_kv.first][pair_kv.first] = pair_kv.second.int_val;
      }
    }
  };
  read_counts(root.find("counts"), out.counts);
  if (const auto* rev = root.find("reviewers")) {
    if (rev->is_array()) {
      for (const auto& r : rev->arr_val) {
        if (r.is_string()) out.reviewers.push_back(r.str_val);
      }
    }
  }
  out.csv = root.string_or("csv");
  out.note = root.string_or("note");
  return true;
}

json_lite::Value build_review_payload(const std::string& reviewer,
                                      const std::vector<std::string>& criteria,
                                      const std::map<std::string, Pick>& picks,
                                      bool submit) {
  std::vector<json_lite::Value> crit;
  for (const auto& c : criteria) crit.push_back(json_lite::Value::string(c));
  std::vector<std::pair<std::string, json_lite::Value>> pick_fields;
  for (const auto& [pair, pick] : picks) {
    std::vector<std::pair<std::string, json_lite::Value>> crit_fields;
    for (const auto& [k, v] : pick.criteria) {
      crit_fields.emplace_back(k, json_lite::Value::string(choice_value(v)));
    }
    pick_fields.emplace_back(
        pair, json_lite::Value::object({
                  {"choice", json_lite::Value::string(choice_value(pick.choice))},
                  {"note", json_lite::Value::string(pick.note)},
                  {"sha256", json_lite::Value::string(pick.sha256)},
                  {"wrong_for_character", json_lite::Value::boolean(pick.wrong_for_character)},
                  {"criteria", json_lite::Value::object(std::move(crit_fields))},
              }));
  }
  return json_lite::Value::object({
      {"reviewer", json_lite::Value::string(reviewer)},
      {"criteria", json_lite::Value::array(std::move(crit))},
      {"picks", json_lite::Value::object(std::move(pick_fields))},
      {"submit", json_lite::Value::boolean(submit)},
  });
}

namespace {

double as_double(const json_lite::Value& v, double fallback = 0.0) {
  if (v.type == json_lite::Value::Type::Int) return static_cast<double>(v.int_val);
  if (v.type == json_lite::Value::Type::Double) return v.double_val;
  return fallback;
}

double field_double(const json_lite::Value& obj, std::string_view key, double fallback = 0.0) {
  const auto* v = obj.find(key);
  return v ? as_double(*v, fallback) : fallback;
}

std::string format_rating(double value) {
  std::ostringstream out;
  out.imbue(std::locale::classic());
  out << std::fixed << std::setprecision(2) << value;
  return out.str();
}

}  // namespace

bool parse_leaderboard(const json_lite::Value& root, Leaderboard& out) {
  if (!root.is_object()) return false;
  const auto* rows = root.find("leaderboard");
  if (!rows || !rows->is_array()) return false;
  out = Leaderboard{};
  out.pack = root.string_or("pack");
  out.revealed = root.bool_or("revealed");
  out.connected = root.bool_or("connected");
  out.mle_exists = root.bool_or("mle_exists");
  out.n_outcomes = root.int_or("n_outcomes");
  out.ties = root.int_or("ties");
  out.pairs = root.int_or("pairs");
  if (const auto* reviewers = root.find("reviewers")) {
    if (reviewers->is_array()) {
      for (const auto& r : reviewers->arr_val) {
        if (r.is_string()) out.reviewers.push_back(r.str_val);
      }
    }
  }
  for (const auto& row : rows->arr_val) {
    if (!row.is_object()) return false;
    LeaderboardRow item;
    item.item = row.string_or("item");
    if (item.item.empty()) return false;
    item.rating = field_double(row, "rating");
    item.wins = row.int_or("wins");
    item.losses = row.int_or("losses");
    item.estimable = row.bool_or("estimable");
    if (const auto* ci = row.find("ci95")) {
      if (!ci->is_array() || ci->arr_val.size() != 2) return false;
      item.ci_lo = as_double(ci->arr_val[0]);
      item.ci_hi = as_double(ci->arr_val[1]);
    }
    out.rows.push_back(std::move(item));
  }
  return !out.pack.empty();
}

bool parse_verdict_summary(const json_lite::Value& root, VerdictSummary& out) {
  if (!root.is_object()) return false;
  const auto* counts = root.find("verdicts");
  if (!counts || !counts->is_object()) return false;
  out = VerdictSummary{};
  out.files = root.int_or("files");
  out.lines = root.int_or("lines");
  out.keep = counts->int_or("keep");
  out.maybe = counts->int_or("maybe");
  out.reject = counts->int_or("reject");
  out.scored = root.int_or("scored");
  if (const auto* mean = root.find("mean_score")) {
    if (mean->is_number()) out.mean_score = as_double(*mean);
  }
  return true;
}

bool parse_next_pair(const json_lite::Value& root, NextPair& out) {
  if (!root.is_object()) return false;
  out = NextPair{};
  out.pack = root.string_or("pack");
  const auto* next = root.find("next_pair");
  if (!next || next->is_null()) return !out.pack.empty();
  if (!next->is_object()) return false;
  out.left = next->string_or("left");
  out.right = next->string_or("right");
  out.gain = field_double(*next, "gain");
  out.reason = next->string_or("reason");
  out.has_pair = !out.left.empty() && !out.right.empty();
  return !out.pack.empty();
}

std::string format_pooled_results(bool revealed, const Leaderboard* board,
                                  const VerdictSummary* verdicts, const NextPair* next) {
  if (!revealed) return "Pooled results stay hidden until reveal.";
  std::ostringstream out;
  if (!board) {
    out << "Pooled results unavailable.\n";
  } else if (board->n_outcomes == 0 || board->rows.empty()) {
    out << "No pooled comparisons yet.\n";
    for (const auto& row : board->rows) {
      out << row.item << " · " << row.wins << " wins, " << row.losses
          << " losses · Not enough comparisons\n";
    }
  } else {
    out << "Pooled results · " << board->n_outcomes << " comparisons";
    if (board->ties) out << " · " << board->ties << " ties";
    out << "\n";
    if (!board->connected) out << "Separate groups cannot be ranked together.\n";
    for (const auto& row : board->rows) {
      out << row.item << " · " << row.wins << " wins, " << row.losses << " losses · ";
      if (row.estimable && board->connected) {
        out << format_rating(row.rating) << " [" << format_rating(row.ci_lo) << ", "
            << format_rating(row.ci_hi) << "]";
      } else {
        out << "Not enough comparisons";
      }
      out << "\n";
    }
  }
  if (!next) {
    out << "Suggested comparison unavailable.\n";
  } else if (!next->has_pair) {
    out << "No further comparison suggested.\n";
  } else {
    out << "Suggested comparison · " << next->left << " vs " << next->right << "\n";
  }
  if (!verdicts) {
    out << "Library verdicts unavailable.\n";
  } else if (verdicts->files == 0) {
    out << "No library verdicts yet.\n";
  } else {
    out << "Library verdicts · " << verdicts->files << " files · keep " << verdicts->keep
        << " · maybe " << verdicts->maybe << " · reject " << verdicts->reject;
    if (verdicts->mean_score) {
      out << " · mean score " << format_rating(*verdicts->mean_score);
    }
    out << "\n";
  }
  return out.str();
}

std::string url_encode(const std::string& raw) {
  std::string out;
  for (unsigned char c : raw) {
    if ((c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') ||
        c == '-' || c == '_' || c == '.' || c == '~') {
      out.push_back(static_cast<char>(c));
    } else {
      char buf[4];
      std::snprintf(buf, sizeof(buf), "%%%02X", c);
      out += buf;
    }
  }
  return out;
}

}  // namespace rp::dashboard::blind
