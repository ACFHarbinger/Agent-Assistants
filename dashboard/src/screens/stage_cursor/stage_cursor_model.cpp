#include "stage_cursor_model.hpp"

#include <algorithm>
#include <cmath>
#include <limits>

namespace rp::dashboard::stage_cursor {
namespace {

std::optional<double> number(const json_lite::Value* v) {
  if (!v || !v->is_number()) return std::nullopt;
  const double n = v->is_int() ? static_cast<double>(v->int_val) : v->double_val;
  if (!std::isfinite(n)) return std::nullopt;
  return n;
}

std::optional<double> time_ms(const json_lite::Value* v) {
  const auto t = number(v);
  return t && *t >= 0.0 ? t : std::nullopt;
}

void crop_box(const CoordinateRecord& c, double& x, double& y, double& w, double& h) {
  x = c.crop_x;
  y = c.crop_y;
  w = c.crop_w.value_or(static_cast<double>(c.width));
  h = c.crop_h.value_or(static_cast<double>(c.height));
}

bool map_source_to_dest(double sx, double sy, const CoordinateRecord& c, double& dx, double& dy) {
  if (!c.has_transform || !c.scale.has_value() || c.nonlinear) return false;
  const double scale = *c.scale;
  if (c.convention == "pixel_center") {
    dx = (sx + 0.5 - c.crop_x) * scale - 0.5 + c.pad_left;
    dy = (sy + 0.5 - c.crop_y) * scale - 0.5 + c.pad_top;
  } else {
    dx = (sx - c.crop_x) * scale + c.pad_left;
    dy = (sy - c.crop_y) * scale + c.pad_top;
  }
  return std::isfinite(dx) && std::isfinite(dy);
}

bool map_dest_to_source(double dx, double dy, const CoordinateRecord& c, double& sx, double& sy) {
  if (!c.has_transform || !c.scale.has_value() || c.nonlinear) return false;
  const double scale = *c.scale;
  if (scale == 0.0) return false;
  if (c.convention == "pixel_center") {
    sx = (dx - c.pad_left + 0.5) / scale - 0.5 + c.crop_x;
    sy = (dy - c.pad_top + 0.5) / scale - 0.5 + c.crop_y;
  } else {
    sx = (dx - c.pad_left) / scale + c.crop_x;
    sy = (dy - c.pad_top) / scale + c.crop_y;
  }
  return std::isfinite(sx) && std::isfinite(sy);
}

}  // namespace

CoordinateRecord parse_coords(const json_lite::Value& raw) {
  CoordinateRecord c;
  if (!raw.is_object()) return c;
  c.scale = number(raw.find("scale"));
  c.has_transform = raw.find("has_transform") ? raw.bool_or("has_transform") : c.scale.has_value();
  c.nonlinear = raw.find("nonlinear") && raw.bool_or("nonlinear", true);
  c.convention = raw.find("convention") ? raw.string_or("convention") : "edge";
  c.parent_hash = raw.string_or("parent_hash");
  if (const auto* parent = raw.find("parent_hash"); parent && !parent->is_string()) {
    c.has_transform = false;
  }

  // Never round invalid fields or let malformed arrays become default transforms.
  auto pixel = [&](const json_lite::Value* v) {
    if (!v) return 0;
    const auto n = number(v);
    if (!n || *n < 0 || *n > std::numeric_limits<int>::max() || std::trunc(*n) != *n) {
      c.has_transform = false;
      return 0;
    }
    return static_cast<int>(*n);
  };
  c.width = pixel(raw.find("width"));
  c.height = pixel(raw.find("height"));
  const auto* pad = raw.find("padding");
  auto padding = [&](const char* key, size_t i) {
    if (!pad) return pixel(raw.find(key));
    if (pad->is_array() && pad->arr_val.size() == 4) return pixel(&pad->arr_val[i]);
    c.has_transform = false;
    return 0;
  };
  c.pad_left = padding("pad_left", 0);
  c.pad_top = padding("pad_top", 1);
  c.pad_right = padding("pad_right", 2);
  c.pad_bottom = padding("pad_bottom", 3);
  const auto* crop = raw.find("crop");
  auto component = [&](const char* key, size_t i) -> std::optional<double> {
    const auto* v = raw.find(key);
    if (crop) {
      v = crop->is_array() && crop->arr_val.size() == 4 ? &crop->arr_val[i] : nullptr;
    } else if (!v || v->is_null()) {
      return std::nullopt;
    }
    const auto n = number(v);
    if (!n) c.has_transform = false;
    return n;
  };
  c.crop_x = component("crop_x", 0).value_or(0.0);
  c.crop_y = component("crop_y", 1).value_or(0.0);
  c.crop_w = component("crop_w", 2);
  c.crop_h = component("crop_h", 3);
  c.colour_space = raw.string_or("colour_space", "srgb");
  c.dtype = raw.string_or("dtype", "uint8");
  c.value_min = number(raw.find("value_min")).value_or(0.0);
  c.value_max = number(raw.find("value_max")).value_or(255.0);
  return c;
}

bool parse_manifest(const json_lite::Value& root, StageManifest& out) {
  if (!root.is_object()) return false;
  out = StageManifest{};
  out.schema = root.string_or("schema", "rp-stage-manifest@1");
  out.run_id = root.string_or("run_id");
  out.pipeline = root.string_or("pipeline");
  const auto* stages = root.find("stages");
  if (!stages || !stages->is_array()) return true;
  for (const auto& item : stages->arr_val) {
    if (!item.is_object()) continue;
    StageRow row;
    row.stage_id = item.string_or("stage_id");
    row.pipeline = item.string_or("pipeline", out.pipeline);
    row.node_id = item.string_or("node_id");
    row.preview = item.string_or("preview");
    row.parent_id = item.string_or("parent_id");
    row.cached = item.bool_or("cached");
    row.start_ms = time_ms(item.find("start_ms"));
    row.end_ms = time_ms(item.find("end_ms"));
    if (const auto* coords = item.find("coords")) {
      row.coords = parse_coords(*coords);
    } else {
      row.coords = parse_coords(item);
    }
    out.stages.push_back(std::move(row));
  }
  out.samples = parse_samples(root);
  return true;
}

std::vector<double> parse_samples(const json_lite::Value& root) {
  std::vector<double> samples;
  const json_lite::Value* rows = nullptr;
  if (root.is_object()) {
    if (const auto* samples_v = root.find("samples"); samples_v && samples_v->is_array()) {
      rows = samples_v;
    } else if (const auto* times = root.find("sample_times_ms"); times && times->is_array()) {
      rows = times;
    }
  } else if (root.is_array()) {
    rows = &root;
  }
  if (!rows) return samples;
  for (const auto& item : rows->arr_val) {
    if (const auto t = time_ms(item.is_object() ? item.find("t_ms") : &item)) {
      samples.push_back(*t);
    }
  }
  return samples;
}

AlignmentResult alignment_test(const CoordinateRecord& coords) {
  AlignmentResult result;
  if (!coords.has_transform || !coords.scale.has_value()) {
    result.reason = "missing transform";
    return result;
  }
  if (coords.nonlinear) {
    result.reason = "nonlinear warp needs its own mapping";
    return result;
  }
  if (coords.convention != "edge" && coords.convention != "pixel_center") {
    result.reason = "unknown convention";
    return result;
  }
  if (!std::isfinite(*coords.scale) || *coords.scale <= 0.0) {
    result.reason = "scale must be finite and positive";
    return result;
  }
  if (coords.width <= 0 || coords.height <= 0) {
    result.reason = "empty coordinate space";
    return result;
  }
  double crop_x = 0, crop_y = 0, crop_w = 0, crop_h = 0;
  crop_box(coords, crop_x, crop_y, crop_w, crop_h);
  if (!std::isfinite(crop_x) || !std::isfinite(crop_y) || !std::isfinite(crop_w) ||
      !std::isfinite(crop_h) || crop_w <= 0 || crop_h <= 0 || crop_x + crop_w <= crop_x ||
      crop_y + crop_h <= crop_y || coords.pad_left < 0 || coords.pad_top < 0 ||
      coords.pad_right < 0 || coords.pad_bottom < 0) {
    result.reason = "invalid crop or padding";
    return result;
  }
  const double probes[5][2] = {
      {crop_x, crop_y},
      {crop_x + crop_w, crop_y},
      {crop_x, crop_y + crop_h},
      {crop_x + crop_w, crop_y + crop_h},
      {crop_x + crop_w / 2.0, crop_y + crop_h / 2.0},
  };
  double max_error = 0.0;
  for (const auto& probe : probes) {
    double dx = 0, dy = 0, ix = 0, iy = 0;
    if (!map_source_to_dest(probe[0], probe[1], coords, dx, dy) ||
        !map_dest_to_source(dx, dy, coords, ix, iy)) {
      result.reason = "mapping failed";
      return result;
    }
    max_error = std::max(max_error, std::max(std::abs(ix - probe[0]), std::abs(iy - probe[1])));
  }
  result.max_error_px = max_error;
  if (max_error > kAlignTolerancePx) {
    result.reason = "round-trip exceeds one source pixel";
    return result;
  }
  result.ok = true;
  result.reason = "aligned";
  return result;
}

AlignmentResult check_codex_fixture() {
  CoordinateRecord bare;
  bare.width = 256;
  bare.height = 256;
  bare.convention = "edge";
  bare.crop_x = 100.0;
  bare.crop_y = 40.0;
  bare.crop_w = 80.0;
  bare.crop_h = 80.0;
  bare.scale = 0.5;
  bare.has_transform = true;
  double dx = 0, dy = 0;
  if (!map_source_to_dest(120.0, 80.0, bare, dx, dy) || std::abs(dx - 10.0) > 1e-9 ||
      std::abs(dy - 20.0) > 1e-9) {
    AlignmentResult fail;
    fail.reason = "codex map missed (10, 20)";
    return fail;
  }
  CoordinateRecord padded = bare;
  padded.pad_left = 3;
  padded.pad_top = 1;
  padded.pad_right = 7;
  padded.pad_bottom = 5;
  if (!map_source_to_dest(120.0, 80.0, padded, dx, dy)) {
    AlignmentResult fail;
    fail.reason = "codex pad map failed";
    return fail;
  }
  double ix = 0, iy = 0;
  if (!map_dest_to_source(dx, dy, padded, ix, iy) || std::abs(ix - 120.0) > 1.0 ||
      std::abs(iy - 80.0) > 1.0) {
    AlignmentResult fail;
    fail.reason = "codex invert after pad missed the source pixel";
    return fail;
  }
  return alignment_test(padded);
}

std::string overlay_mode(const CoordinateRecord& left, const CoordinateRecord& right) {
  // The viewer blends pixels directly, so the two destination grids must agree.
  if (!alignment_test(left).ok || !alignment_test(right).ok ||
      left.parent_hash != right.parent_hash || left.convention != right.convention ||
      left.width != right.width || left.height != right.height || left.scale != right.scale ||
      left.crop_x != right.crop_x || left.crop_y != right.crop_y ||
      left.crop_w.value_or(left.width) != right.crop_w.value_or(right.width) ||
      left.crop_h.value_or(left.height) != right.crop_h.value_or(right.height) ||
      left.pad_left != right.pad_left || left.pad_top != right.pad_top ||
      left.pad_right != right.pad_right || left.pad_bottom != right.pad_bottom) {
    return "separate";
  }
  return "overlay";
}

TimingMark mark_timing(const StageRow& stage, const std::vector<double>& sample_times_ms) {
  TimingMark mark;
  if (stage.cached) {
    mark.mark = "cached";
    return mark;
  }
  if (!stage.start_ms || !stage.end_ms || !std::isfinite(*stage.start_ms) ||
      !std::isfinite(*stage.end_ms) || *stage.start_ms < 0 || *stage.end_ms < *stage.start_ms) {
    mark.mark = "incomplete";
    return mark;
  }
  mark.mark = "timed";
  mark.duration_ms = *stage.end_ms - *stage.start_ms;
  int count = 0;
  for (double t : sample_times_ms) {
    if (t >= *stage.start_ms && t <= *stage.end_ms) ++count;
  }
  mark.sample_count = count;
  mark.sample_mark = count > 0 ? "sampled" : "unsampled";
  return mark;
}

double RunCursorStore::cursor(const std::string& run_id) const {
  const auto it = cursors_.find(run_id);
  return it == cursors_.end() ? 0.0 : it->second;
}

void RunCursorStore::open_view(const std::string& run_id, const std::string& view_id) {
  views_[run_id][view_id] = cursor(run_id);
}

void RunCursorStore::close_view(const std::string& run_id, const std::string& view_id) {
  auto it = views_.find(run_id);
  if (it != views_.end()) it->second.erase(view_id);
}

void RunCursorStore::move(const std::string& run_id, double t_ms) {
  if (!std::isfinite(t_ms) || t_ms < 0.0) return;
  cursors_[run_id] = t_ms;
  auto& views = views_[run_id];
  for (auto& kv : views) kv.second = t_ms;
}

std::map<std::string, double> RunCursorStore::view_times(const std::string& run_id) const {
  const auto it = views_.find(run_id);
  if (it == views_.end()) return {};
  return it->second;
}

RunCursorStore& shared_cursors() {
  static RunCursorStore store;
  return store;
}

}  // namespace rp::dashboard::stage_cursor
