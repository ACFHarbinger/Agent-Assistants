#include "register.hpp"

#include "report_card_screen.hpp"

namespace rp::dashboard::report_card {

std::unique_ptr<rp::dashboard::Screen> create_report_card_screen(QWidget* parent) {
  return std::make_unique<ReportCardScreen>(parent);
}

}  // namespace rp::dashboard::report_card
