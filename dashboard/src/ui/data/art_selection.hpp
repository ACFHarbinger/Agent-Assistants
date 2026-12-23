#pragma once

#include "core/screen.h"
#include <optional>
#include <string>

namespace rp::dashboard {
// Draft fields stay in the mounted Curate widget and never enter a deep link.
struct ArtSelection {
  std::string set, image, bucket, digest;
  // `edit` numbers the last edit made on that screen; 0 is none.
  NavigationRequest route(std::string screen, int edit = 0) const {
    return {screen, {{"from_curate", "1"}, {"set", set}, {"image", image}, {"bucket", bucket},
                     {"sha256", digest}, {"edited", std::to_string(edit)}}};
  }
  static std::optional<ArtSelection> read(const NavigationRequest& route) {
    auto params = route.params;
    if (params["from_curate"] != "1" || params["set"].empty() ||
        params["image"].empty() || params["bucket"].empty()) return {};
    return ArtSelection{params["set"], params["image"], params["bucket"], params["sha256"]};
  }
};
}  // namespace rp::dashboard
