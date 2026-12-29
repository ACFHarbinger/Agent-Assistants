#include "register.hpp"
#include "ballots_screen.hpp"

namespace rp::dashboard::ballots {

std::unique_ptr<rp::dashboard::Screen> create_ballot_hub_screen(QWidget* parent) {
  return std::make_unique<BallotHubScreen>(parent);
}

}  // namespace rp::dashboard::ballots
