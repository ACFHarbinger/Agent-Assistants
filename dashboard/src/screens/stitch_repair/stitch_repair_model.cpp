#include "stitch_repair_model.hpp"

#include "core/json/json_lite.hpp"

#include <algorithm>
#include <cmath>
#include <sstream>

namespace rp::dashboard::stitch_repair {
namespace {

using json_lite::Value;

const char* kForbidden[] = {"auto_seam",     "suggested_seam", "solver",
                            "auto_mask",     "placed_seam",    "graph_cut",
                            "min_cut",       "dp_seam",        "auto_place"};

bool has_forbidden(const Value& obj, std::string* reason) {
  if (!obj.is_object()) return false;
  for (const char* key : kForbidden) {
    if (obj.find(key) != nullptr) {
      if (reason) *reason = std::string("refused auto-place field: ") + key;
      return true;
    }
  }
  return false;
}

int as_int(const Value& v, int fallback = 0) {
  if (v.is_int()) return static_cast<int>(v.int_val);
  if (v.is_number()) return static_cast<int>(std::llround(v.double_val));
  return fallback;
}

}  // namespace

void ensure_mask(RepairDoc& doc) {
  if (doc.width < 0) doc.width = 0;
  if (doc.height < 0) doc.height = 0;
  const auto need = static_cast<size_t>(doc.width) * static_cast<size_t>(doc.height);
  if (doc.mask.size() != need) doc.mask.assign(need, 0);
}

void add_seam_point(RepairDoc& doc, int x, int y) {
  doc.placed_by = kPlacedByHuman;
  doc.seam.push_back(Point{x, y});
}

void paint_mask(RepairDoc& doc, int x, int y, int radius, bool erase) {
  ensure_mask(doc);
  if (doc.width <= 0 || doc.height <= 0) return;
  if (radius < 0) radius = 0;
  doc.placed_by = kPlacedByHuman;
  const int r2 = radius * radius;
  for (int yy = y - radius; yy <= y + radius; ++yy) {
    if (yy < 0 || yy >= doc.height) continue;
    for (int xx = x - radius; xx <= x + radius; ++xx) {
      if (xx < 0 || xx >= doc.width) continue;
      const int dx = xx - x;
      const int dy = yy - y;
      if (dx * dx + dy * dy > r2) continue;
      doc.mask[static_cast<size_t>(yy) * static_cast<size_t>(doc.width) +
               static_cast<size_t>(xx)] = erase ? 0 : 1;
    }
  }
}

double seam_length(const RepairDoc& doc) {
  double length = 0;
  for (size_t i = 1; i < doc.seam.size(); ++i) {
    const double dx = static_cast<double>(doc.seam[i].x - doc.seam[i - 1].x);
    const double dy = static_cast<double>(doc.seam[i].y - doc.seam[i - 1].y);
    length += std::sqrt(dx * dx + dy * dy);
  }
  return length;
}

int mask_pixels(const RepairDoc& doc) {
  int n = 0;
  for (std::uint8_t bit : doc.mask) n += bit ? 1 : 0;
  return n;
}

Measure measure(const RepairDoc& doc) {
  Measure out;
  out.seam_length_px = seam_length(doc);
  out.seam_points = static_cast<int>(doc.seam.size());
  out.mask_pixels = mask_pixels(doc);
  std::ostringstream hint;
  hint << "Hand-placed seam: " << out.seam_points << " points, " << out.seam_length_px
       << " px. Mask covers " << out.mask_pixels
       << " px. Measurement does not place a seam.";
  out.hint = hint.str();
  return out;
}

bool payload_requests_auto_place(const std::string& json_text, std::string* reason) {
  Value root;
  if (!json_lite::parse(json_text, root) || !root.is_object()) return false;
  if (has_forbidden(root, reason)) return true;
  const std::string placed = root.string_or("placed_by", kPlacedByHuman);
  if (!placed.empty() && placed != kPlacedByHuman) {
    if (reason) *reason = "placed_by must be human";
    return true;
  }
  return false;
}

bool parse_doc(const std::string& json_text, RepairDoc& out, std::string* error) {
  Value root;
  if (!json_lite::parse(json_text, root) || !root.is_object()) {
    if (error) *error = "stitch repair JSON is not an object";
    return false;
  }
  std::string reason;
  if (payload_requests_auto_place(json_text, &reason)) {
    if (error) *error = reason;
    return false;
  }
  RepairDoc doc;
  doc.schema = root.string_or("schema", kSchema);
  doc.placed_by = root.string_or("placed_by", kPlacedByHuman);
  doc.original = root.string_or("original");
  doc.repair = root.string_or("repair");
  doc.width = static_cast<int>(root.int_or("width"));
  doc.height = static_cast<int>(root.int_or("height"));
  if (const Value* seam = root.find("seam"); seam && seam->is_array()) {
    for (const Value& item : seam->arr_val) {
      Point p;
      if (item.is_array() && item.arr_val.size() >= 2) {
        p.x = as_int(item.arr_val[0]);
        p.y = as_int(item.arr_val[1]);
      } else if (item.is_object()) {
        p.x = static_cast<int>(item.int_or("x"));
        p.y = static_cast<int>(item.int_or("y"));
      } else {
        if (error) *error = "seam points must be [x, y] or {x, y}";
        return false;
      }
      doc.seam.push_back(p);
    }
  }
  ensure_mask(doc);
  if (const Value* mask = root.find("mask"); mask && mask->is_object()) {
    const int mw = static_cast<int>(mask->int_or("width", doc.width));
    const int mh = static_cast<int>(mask->int_or("height", doc.height));
    if (mw > 0 && mh > 0) {
      doc.width = mw;
      doc.height = mh;
      ensure_mask(doc);
    }
    if (const Value* runs = mask->find("runs"); runs && runs->is_array()) {
      for (const Value& run : runs->arr_val) {
        if (!run.is_array() || run.arr_val.size() < 3) continue;
        const int y = as_int(run.arr_val[0]);
        int x0 = as_int(run.arr_val[1]);
        int x1 = as_int(run.arr_val[2]);
        if (y < 0 || y >= doc.height) continue;
        if (x0 > x1) std::swap(x0, x1);
        x0 = std::max(0, x0);
        x1 = std::min(doc.width - 1, x1);
        for (int x = x0; x <= x1; ++x) {
          doc.mask[static_cast<size_t>(y) * static_cast<size_t>(doc.width) +
                   static_cast<size_t>(x)] = 1;
        }
      }
    }
  }
  out = std::move(doc);
  return true;
}

std::string dump_doc(const RepairDoc& doc) {
  std::vector<Value> seam;
  seam.reserve(doc.seam.size());
  for (const Point& p : doc.seam) {
    seam.push_back(Value::array({Value::integer(p.x), Value::integer(p.y)}));
  }
  std::vector<Value> runs;
  if (doc.width > 0 && doc.height > 0 &&
      doc.mask.size() == static_cast<size_t>(doc.width) * static_cast<size_t>(doc.height)) {
    for (int y = 0; y < doc.height; ++y) {
      int x = 0;
      while (x < doc.width) {
        while (x < doc.width &&
               doc.mask[static_cast<size_t>(y) * static_cast<size_t>(doc.width) +
                        static_cast<size_t>(x)] == 0) {
          ++x;
        }
        if (x >= doc.width) break;
        const int x0 = x;
        while (x < doc.width &&
               doc.mask[static_cast<size_t>(y) * static_cast<size_t>(doc.width) +
                        static_cast<size_t>(x)] != 0) {
          ++x;
        }
        runs.push_back(Value::array(
            {Value::integer(y), Value::integer(x0), Value::integer(x - 1)}));
      }
    }
  }
  Value mask = Value::object({
      {"width", Value::integer(doc.width)},
      {"height", Value::integer(doc.height)},
      {"runs", Value::array(std::move(runs))},
  });
  return json_lite::dump(Value::object({
      {"schema", Value::string(doc.schema.empty() ? kSchema : doc.schema)},
      {"placed_by", Value::string(kPlacedByHuman)},
      {"original", Value::string(doc.original)},
      {"repair", Value::string(doc.repair)},
      {"width", Value::integer(doc.width)},
      {"height", Value::integer(doc.height)},
      {"seam", Value::array(std::move(seam))},
      {"mask", std::move(mask)},
  }));
}

}  // namespace rp::dashboard::stitch_repair
