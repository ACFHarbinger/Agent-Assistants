#include "screens/figure_lab/screen/register.hpp"

#include "screens/figure_lab/screen/figure_lab_screen.hpp"

namespace rp::dashboard::figure_lab {

std::unique_ptr<rp::dashboard::Screen> create_figure_lab_screen(QWidget* parent) {
  return std::make_unique<FigureLabScreen>(parent);
}

}  // namespace rp::dashboard::figure_lab
