#include "report_card_model.hpp"

#include "core/json/json_util.hpp"

namespace rp::dashboard::report_card {

namespace {

double number_or(const json_lite::Value& v, double fallback = 0.0) {
  if (v.type == json_lite::Value::Type::Int) return static_cast<double>(v.int_val);
  if (v.type == json_lite::Value::Type::Double) return v.double_val;
  return fallback;
}

EvidenceChip parse_chip(const json_lite::Value& item) {
  EvidenceChip chip;
  chip.id = item.string_or("id");
  chip.label = item.string_or("label");
  chip.source = item.string_or("source");
  if (const auto* step = item.find("step"); step && step->is_number()) {
    chip.has_step = true;
    chip.step = step->type == json_lite::Value::Type::Int ? static_cast<int>(step->int_val)
                                                         : static_cast<int>(step->double_val);
  }
  if (const auto* value = item.find("value"); value && value->is_number()) {
    chip.has_value = true;
    chip.value = number_or(*value);
  }
  return chip;
}

CardAnswer parse_answer(const json_lite::Value& item) {
  CardAnswer answer;
  answer.question = item.string_or("question");
  answer.answer = item.string_or("answer");
  answer.colour = item.string_or("colour");
  answer.threshold = item.string_or("threshold");
  answer.source = item.string_or("source");
  answer.detail = item.string_or("detail");
  if (const auto* evidence = item.find("evidence"); evidence && evidence->is_array()) {
    for (const auto& chip : evidence->arr_val) {
      if (chip.is_object()) answer.evidence.push_back(parse_chip(chip));
    }
  }
  if (answer.colour == "green" && answer.evidence.empty()) answer.colour = "abstain";
  return answer;
}

}  // namespace

bool parse_report_card(const json_lite::Value& root, ReportCard& out) {
  if (!root.is_object()) return false;
  ReportCard card;
  card.name = root.string_or("name");
  card.note = root.string_or("note");
  card.advisory = root.bool_or("advisory", true);
  card.picks_winner = root.bool_or("picks_winner", false);
  const json_lite::Value* answers = root.find("answers");
  if (answers == nullptr || !answers->is_array()) return false;
  for (const auto& item : answers->arr_val) {
    if (item.is_object()) card.answers.push_back(parse_answer(item));
  }
  if (card.answers.size() != 3) return false;
  out = std::move(card);
  return true;
}

bool parse_report_card_json(const std::string& body, ReportCard& out) {
  json_lite::Value root;
  if (!json_lite::parse(body, root)) return false;
  return parse_report_card(root, out);
}

bool parse_tournament(const json_lite::Value& root, TournamentView& out) {
  if (!root.is_object()) return false;
  TournamentView view;
  const json_lite::Value* ranking = root.find("ranking");
  const json_lite::Value& src = (ranking && ranking->is_object()) ? *ranking : root;
  view.note = root.string_or("note", src.string_or("note"));
  view.advisory = root.bool_or("advisory", true);
  view.picks_winner = root.bool_or("picks_winner", false);
  const auto* winner = root.find("winner");
  view.winner_is_null = winner == nullptr || winner->is_null();
  if (const auto* order = src.find("order"); order && order->is_array()) {
    for (const auto& item : order->arr_val) {
      if (item.is_string()) view.order.push_back(item.str_val);
    }
  }
  if (const auto* board = src.find("leaderboard"); board && board->is_array()) {
    for (const auto& row : board->arr_val) {
      if (!row.is_object()) continue;
      RankRow parsed;
      parsed.item = row.string_or("item");
      if (const auto* rating = row.find("rating"); rating && rating->is_number()) {
        parsed.rating = number_or(*rating);
      }
      if (const auto* ci = row.find("ci95"); ci && ci->is_array() && ci->arr_val.size() >= 2) {
        parsed.ci_lo = number_or(ci->arr_val[0]);
        parsed.ci_hi = number_or(ci->arr_val[1]);
      }
      view.leaderboard.push_back(std::move(parsed));
    }
  }
  if (const auto* nxt = root.find("next_pair"); nxt && nxt->is_object()) {
    view.next_left = nxt->string_or("left");
    view.next_right = nxt->string_or("right");
  }
  out = std::move(view);
  return true;
}

bool parse_tournament_json(const std::string& body, TournamentView& out) {
  json_lite::Value root;
  if (!json_lite::parse(body, root)) return false;
  return parse_tournament(root, out);
}

bool never_green_without_data(const ReportCard& card) {
  for (const auto& answer : card.answers) {
    if (answer.colour == "green" && answer.evidence.empty()) return false;
    if (answer.answer == "no validation loss logged" && answer.colour == "green") return false;
  }
  return true;
}

std::string report_url(const std::string& run) {
  return "/research/bench/report/" + rp::dashboard::json_util::url_encode(run);
}

std::string colour_token(const std::string& colour) {
  if (colour == "green" || colour == "yellow" || colour == "red" || colour == "abstain") {
    return colour;
  }
  return "abstain";
}

}  // namespace rp::dashboard::report_card
