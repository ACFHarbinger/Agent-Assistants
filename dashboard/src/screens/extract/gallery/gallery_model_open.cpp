#include "gallery_model.hpp"

#include "screens/extract/options/options_model.hpp"
#include <algorithm>
#include <cctype>
#include <cmath>
#include <filesystem>
#include <fstream>
#include "gallery_model_detail.hpp"




namespace rp::dashboard::extract {
using namespace detail_gallery_model;


void LightboxState::open(size_t index, size_t count) {
    total_count = count;
    current_index = count == 0 ? 0 : std::min(index, count - 1);
    zoom = 1.0;
    fit_to_view = true;
    rotation_deg = 0;
}

void LightboxState::next() {
    if (total_count == 0) return;
    current_index = (current_index + 1) % total_count;
}

void LightboxState::prev() {
    if (total_count == 0) return;
    current_index = (current_index == 0) ? (total_count - 1) : (current_index - 1);
}

void LightboxState::zoom_in() {
    fit_to_view = false;
    zoom = std::clamp(zoom * 1.25, 0.1, 16.0);
}

void LightboxState::zoom_out() {
    fit_to_view = false;
    zoom = std::clamp(zoom / 1.25, 0.1, 16.0);
}

void LightboxState::zoom_1_to_1() {
    fit_to_view = false;
    zoom = 1.0;
}

void LightboxState::zoom_fit() {
    fit_to_view = true;
    zoom = 1.0;
}

void LightboxState::rotate_cw() {
    rotation_deg = (rotation_deg + 90) % 360;
}

void LightboxState::rotate_ccw() {
    rotation_deg = (rotation_deg + 270) % 360;
}

void LightboxState::toggle_fullscreen() {
    fullscreen = !fullscreen;
}

}  // namespace rp::dashboard::extract
