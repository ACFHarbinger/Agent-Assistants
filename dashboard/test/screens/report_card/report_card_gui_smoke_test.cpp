// Offscreen GUI smoke for the advisory report card screen (#553).

#include <QApplication>
#include <QLabel>
#include <QPushButton>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <sstream>

#include "screens/report_card/register.hpp"
#include "screens/report_card/report_card_screen.hpp"
#include "support/isolated_settings.hpp"

namespace {

std::string read_file(const std::filesystem::path& path) {
  std::ifstream in(path);
  std::ostringstream out;
  out << in.rdbuf();
  return out.str();
}

}  // namespace

int main(int argc, char* argv[]) {
  rp::dashboard::test::IsolatedSettings isolated_settings;
  qputenv("QT_QPA_PLATFORM", "offscreen");
  QApplication app(argc, argv);

  auto screen = rp::dashboard::report_card::create_report_card_screen();
  int failures = 0;
  auto check = [&](bool cond, const char* msg) {
    if (!cond) {
      std::cerr << "GUI SMOKE FAIL: " << msg << "\n";
      ++failures;
    }
  };
  check(screen->descriptor().id == "report_card", "descriptor id");
  auto* widget = dynamic_cast<rp::dashboard::report_card::ReportCardWidget*>(screen->widget());
  check(widget != nullptr, "widget exists");
  if (widget == nullptr) return 1;

  const auto fixtures = std::filesystem::path(__FILE__).parent_path() / "fixtures";
  rp::dashboard::report_card::ReportCard toy;
  check(rp::dashboard::report_card::parse_report_card_json(read_file(fixtures / "toy.json"), toy),
        "parse toy");
  widget->set_card(toy);
  auto* learned = widget->findChild<QLabel*>("reportCardAnswer0");
  auto* overfit = widget->findChild<QLabel*>("reportCardAnswer1");
  check(learned && learned->text().contains("yes"), "toy learned answer");
  check(overfit && overfit->text().contains("no"), "toy overfit answer");
  auto* chip = widget->findChild<QPushButton*>("reportCardChip0_0");
  check(chip != nullptr, "evidence chip");
  if (chip) chip->click();
  check(widget->evidence_text().contains("train_loss"), "clickable evidence");

  rp::dashboard::report_card::ReportCard partial;
  check(rp::dashboard::report_card::parse_report_card_json(read_file(fixtures / "lora_partial.json"),
                                                         partial),
        "parse partial");
  widget->set_card(partial);
  auto* partial_overfit = widget->findChild<QLabel*>("reportCardAnswer1");
  check(partial_overfit && partial_overfit->text().contains("no validation loss logged"),
        "partial says no validation loss logged");
  check(partial_overfit && partial_overfit->property("colour").toString() != "green",
        "partial overfit is not green");
  check(rp::dashboard::report_card::never_green_without_data(partial), "never green without data");

  auto* note = widget->findChild<QLabel*>("reportCardNote");
  check(note && note->text().contains("overseer"), "advisory note");

  if (failures == 0) std::cout << "report_card_gui_smoke_test OK\n";
  return failures == 0 ? 0 : 1;
}
