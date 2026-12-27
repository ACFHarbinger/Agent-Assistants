// The sizes a theme hands out, next to its colours (resolved_palette() in theme.hpp).
//
//   text      fs_micro 10, fs_caption 11, fs_small 12, fs_body 13, fs_title 16, fs_display 22
//             at 100%; they follow the text scale and nothing else does
//   spacing   space_xxs 2, space_xs 4, space_sm 6, space_md 8, space_lg 10, space_xl 12,
//             space_xxl 16, space_xxxl 24 at Comfortable: layout gaps and margins, by density
//             (Compact 1 2 3 4 5 6 8 12, Spacious 3 6 9 12 15 18 24 36); gap_percent 100 is what
//             the density makes of any other gap (Compact 50, Spacious 150)
//   controls  row_height, btn_pad_v, btn_pad_h, input_pad_v, input_pad_h, card_pad: by density
//   corners   radius_xs, radius_sm, radius_md: by density, or from the corner choice
//   focus     focus_width
//
// All but gap_percent are whole device-independent pixels. The stylesheet is built from this table
// (theme_stylesheet.cpp), and a widget reads it with ui::theme_px() (ui/theme/theme_metrics.hpp),
// so what a screen lays out and what the sheet draws cannot drift apart. Qt-free.
#pragma once

#include <map>
#include <string>
#include <vector>

#include "core/theme.hpp"

namespace rp::dashboard {

std::map<std::string, int> resolved_metrics(const ThemeOptions& options);

// What a density makes of a gap drawn for Comfortable, in percent: the one place that says how
// far apart the densities are.
int gap_percent(UiDensity density);

// A gap of `px` at Comfortable, at that percentage: to the nearest pixel, and never less than
// one. No gap (0) stays none, and so does Qt's "not set" (-1).
int density_gap(int px, int percent);

// Every name resolved_metrics() returns, in the order of the list above.
const std::vector<std::string>& metric_names();

}  // namespace rp::dashboard
