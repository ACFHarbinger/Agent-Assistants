#pragma once

#include "core/screen.h"
#include <optional>

namespace rp::dashboard {
// Draft fields stay in the mounted Curate widget and never enter a deep link.
struct ArtSelection {
  std::string set, image, bucket, digest;
  NavigationRequest route(std::string screen, bool edited = false) const {
    return {screen, {{"from_curate", "1"}, {"set", set}, {"image", image}, {"bucket", bucket},
                     {"sha256", digest}, {"edited", edited ? "1" : "0"}}};
  }
  static std::optional<ArtSelection> read(const NavigationRequest& route) {
    auto params = route.params;
    if (params["from_curate"] != "1" || params["set"].empty() ||
        params["image"].empty() || params["bucket"].empty()) return {};
    return ArtSelection{params["set"], params["image"], params["bucket"], params["sha256"]};
  }
};
}  // namespace rp::dashboard
