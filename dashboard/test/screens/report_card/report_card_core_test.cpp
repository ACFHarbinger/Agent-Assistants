// Qt-free ctest for the advisory report card core (#553).

#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <sstream>
#include <string>

#include "screens/report_card/report_card_model.hpp"

using namespace rp::dashboard::report_card;

namespace {

void expect(bool cond, const char* msg) {
  if (!cond) {
    std::cerr << "FAIL: " << msg << "\n";
    std::exit(1);
  }
}

std::string read_file(const std::filesystem::path& path) {
  std::ifstream in(path);
  std::ostringstream out;
  out << in.rdbuf();
  return out.str();
}

std::filesystem::path fixture_dir() {
  return std::filesystem::path(__FILE__).parent_path() / "fixtures";
}

ReportCard load_card(const char* name) {
  ReportCard card;
  const auto body = read_file(fixture_dir() / (std::string(name) + ".json"));
  expect(!body.empty(), name);
  expect(parse_report_card_json(body, card), "parse card");
  return card;
}

}  // namespace

int main() {
  const ReportCard toy = load_card("toy");
  expect(toy.answers.size() == 3, "toy has three answers");
  expect(toy.answers[0].answer == "yes" && toy.answers[0].colour == "green", "toy learned");
  expect(toy.answers[1].answer == "no" && toy.answers[1].colour == "green", "toy not overfitting");
  expect(toy.answers[2].answer == "inspect checkpoint samples", "toy next step");
  expect(!toy.answers[0].threshold.empty() && !toy.answers[0].source.empty(), "toy threshold/source");
  expect(!toy.answers[0].evidence.empty(), "toy evidence");
  expect(never_green_without_data(toy), "toy never green without data");
  expect(!toy.picks_winner, "toy does not pick a winner");

  const ReportCard complete = load_card("lora_complete");
  expect(complete.answers[0].answer == "partly" && complete.answers[0].colour == "yellow",
         "complete learned partly");
  expect(complete.answers[1].answer == "no validation loss logged", "complete no val");
  expect(complete.answers[1].colour != "green", "complete overfit not green");
  expect(complete.answers[2].answer == "log validation loss", "complete next");
  expect(never_green_without_data(complete), "complete never green without data");

  const ReportCard partial = load_card("lora_partial");
  expect(partial.answers[0].colour != "green", "partial learn not green");
  expect(partial.answers[1].answer == "no validation loss logged", "partial no val");
  expect(partial.answers[1].colour != "green", "partial overfit not green");
  expect(partial.answers[2].colour != "green", "partial next not green");
  expect(never_green_without_data(partial), "partial never green without data");

  TournamentView view;
  expect(parse_tournament_json(
             R"({"winner":null,"advisory":true,"picks_winner":false,
                 "ranking":{"order":["ckpt-d","ckpt-a"],
                            "leaderboard":[{"item":"ckpt-d","rating":1.2,"ci95":[0.4,2.0]},
                                           {"item":"ckpt-a","rating":-1.2,"ci95":[-2.0,-0.4]}]},
                 "next_pair":{"left":"ckpt-a","right":"ckpt-d"}})",
             view),
         "parse tournament");
  expect(view.winner_is_null && !view.picks_winner, "tournament picks no winner");
  expect(view.order.size() == 2 && view.order[0] == "ckpt-d", "tournament order");
  expect(report_url("toy") == "/research/bench/report/toy", "report url");

  std::cout << "report_card_core_test OK\n";
  return 0;
}
