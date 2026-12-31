#pragma once

#include "training_model.hpp"

namespace rp::dashboard::training::detail {

// Keep the visible table and the base-run summary on the same saved occurrences.
struct SliderRows {
  SliderView view;
  std::vector<SamplePair> pairs;
};

SliderRows slider_rows(const SampleRun& left, const SampleRun& right, int step,
                       const std::string& base_id);

}  // namespace rp::dashboard::training::detail
