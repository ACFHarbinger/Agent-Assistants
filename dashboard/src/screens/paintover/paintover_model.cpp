#include "paintover_model.hpp"

#include "core/json/json_lite.hpp"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <sstream>
#include <unordered_set>

namespace rp::dashboard::paintover {
namespace {

using json_lite::Value;

const char* kForbidden[] = {"inpaint",          "heal",         "auto_fix",
                            "autofix",         "auto_heal",    "auto_inpaint",
                            "rewrite",         "rewrite_still", "rewritten_still",
                            "still_bytes",     "replacement_still", "generate",
                            "agent_paint",     "suggested_paint", "fill_hands"};

bool has_forbidden(const Value& obj, std::string* reason) {
  if (!obj.is_object()) return false;
  for (const char* key : kForbidden) {
    if (obj.find(key) != nullptr) {
      if (reason) *reason = std::string("refused auto-fix field: ") + key;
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

double as_double(const Value& v, double fallback = 0.0) {
  if (v.is_number()) return v.double_val;
  return fallback;
}

std::uint64_t pack_xy(int x, int y) {
  return (static_cast<std::uint64_t>(static_cast<std::uint32_t>(x)) << 32) |
         static_cast<std::uint32_t>(y);
}

void paint_disk(std::unordered_set<std::uint64_t>& painted, int x, int y, int radius,
                int width, int height, bool erase) {
  const int r2 = radius * radius;
  for (int yy = y - radius; yy <= y + radius; ++yy) {
    if (yy < 0 || yy >= height) continue;
    for (int xx = x - radius; xx <= x + radius; ++xx) {
      if (xx < 0 || xx >= width) continue;
      const int dx = xx - x;
      const int dy = yy - y;
      if (dx * dx + dy * dy > r2) continue;
      const auto key = pack_xy(xx, yy);
      if (erase) painted.erase(key);
      else painted.insert(key);
    }
  }
}

}  // namespace

void ensure_layer(PaintDoc& doc) {
  if (doc.layers.empty()) {
    Layer layer;
    layer.id = "layer-1";
    layer.name = "paint";
    doc.layers.push_back(std::move(layer));
  }
}

void add_layer(PaintDoc& doc, const std::string& name) {
  Layer layer;
  layer.id = "layer-" + std::to_string(doc.layers.size() + 1);
  layer.name = name.empty() ? layer.id : name;
  doc.layers.push_back(std::move(layer));
  doc.painted_by = kPaintedByCross;
}

void begin_stroke(PaintDoc& doc, int layer_index, const std::string& color, int radius,
                  bool erase) {
  ensure_layer(doc);
  if (layer_index < 0 || layer_index >= static_cast<int>(doc.layers.size())) return;
  Stroke stroke;
  stroke.color = color.empty() ? "#c04040" : color;
  stroke.radius = std::max(0, radius);
  stroke.erase = erase;
  doc.layers[static_cast<size_t>(layer_index)].strokes.push_back(std::move(stroke));
  doc.painted_by = kPaintedByCross;
}

void add_stroke_point(PaintDoc& doc, int layer_index, int x, int y) {
  ensure_layer(doc);
  if (layer_index < 0 || layer_index >= static_cast<int>(doc.layers.size())) return;
  auto& strokes = doc.layers[static_cast<size_t>(layer_index)].strokes;
  if (strokes.empty()) begin_stroke(doc, layer_index, "#c04040", 1, false);
  strokes.back().points.push_back(Point{x, y});
  doc.painted_by = kPaintedByCross;
}

int painted_pixels(const PaintDoc& doc) {
  if (doc.width <= 0 || doc.height <= 0) return 0;
  std::unordered_set<std::uint64_t> united;
  for (const Layer& layer : doc.layers) {
    if (!layer.visible) continue;
    std::unordered_set<std::uint64_t> painted;
    for (const Stroke& stroke : layer.strokes) {
      for (const Point& point : stroke.points) {
        paint_disk(painted, point.x, point.y, stroke.radius, doc.width, doc.height,
                   stroke.erase);
      }
    }
    united.insert(painted.begin(), painted.end());
  }
  return static_cast<int>(united.size());
}

Measure measure(const PaintDoc& doc) {
  Measure out;
  out.layer_count = static_cast<int>(doc.layers.size());
  for (const Layer& layer : doc.layers) {
    out.stroke_count += static_cast<int>(layer.strokes.size());
  }
  out.painted_pixels = painted_pixels(doc);
  std::ostringstream hint;
  hint << "Hand-painted change: " << out.layer_count << " layers, " << out.stroke_count
       << " strokes, " << out.painted_pixels
       << " px. Measurement does not inpaint, heal, or rewrite the still.";
  out.hint = hint.str();
  return out;
}

bool payload_requests_auto_fix(const std::string& json_text, std::string* reason) {
  Value root;
  if (!json_lite::parse(json_text, root) || !root.is_object()) return false;
  if (has_forbidden(root, reason)) return true;
  const std::string painted = root.string_or("painted_by", kPaintedByCross);
  if (!painted.empty() && painted != kPaintedByCross && painted != "human") {
    if (reason) *reason = "painted_by must be cross";
    return true;
  }
  return false;
}

bool parse_doc(const std::string& json_text, PaintDoc& out, std::string* error) {
  Value root;
  if (!json_lite::parse(json_text, root) || !root.is_object()) {
    if (error) *error = "paintover JSON is not an object";
    return false;
  }
  std::string reason;
  if (payload_requests_auto_fix(json_text, &reason)) {
    if (error) *error = reason;
    return false;
  }
  PaintDoc doc;
  doc.schema = root.string_or("schema", kSchema);
  doc.painted_by = root.string_or("painted_by", kPaintedByCross);
  doc.name = root.string_or("name", "hand");
  doc.still = root.string_or("still");
  doc.width = static_cast<int>(root.int_or("width"));
  doc.height = static_cast<int>(root.int_or("height"));
  if (const Value* layers = root.find("layers")) {
    if (!layers->is_array()) {
      if (error) *error = "layers must be a list";
      return false;
    }
    for (const Value& row : layers->arr_val) {
      if (!row.is_object()) {
        if (error) *error = "each layer must be an object";
        return false;
      }
      Layer layer;
      layer.id = row.string_or("id");
      layer.name = row.string_or("name", layer.id);
      layer.visible = row.bool_or("visible", true);
      if (const Value* opacity = row.find("opacity")) layer.opacity = as_double(*opacity, 1.0);
      if (const Value* strokes = row.find("strokes")) {
        if (!strokes->is_array()) {
          if (error) *error = "layer strokes must be a list";
          return false;
        }
        for (const Value& item : strokes->arr_val) {
          if (!item.is_object()) {
            if (error) *error = "each stroke must be an object";
            return false;
          }
          Stroke stroke;
          stroke.color = item.string_or("color", "#c04040");
          stroke.radius = static_cast<int>(item.int_or("radius", 1));
          stroke.erase = item.bool_or("erase", false);
          if (const Value* points = item.find("points"); points && points->is_array()) {
            for (const Value& point : points->arr_val) {
              Point p;
              if (point.is_array() && point.arr_val.size() >= 2) {
                p.x = as_int(point.arr_val[0]);
                p.y = as_int(point.arr_val[1]);
              } else if (point.is_object()) {
                p.x = static_cast<int>(point.int_or("x"));
                p.y = static_cast<int>(point.int_or("y"));
              } else {
                if (error) *error = "stroke points must be [x, y] or {x, y}";
                return false;
              }
              stroke.points.push_back(p);
            }
          }
          layer.strokes.push_back(std::move(stroke));
        }
      }
      doc.layers.push_back(std::move(layer));
    }
  }
  ensure_layer(doc);
  out = std::move(doc);
  return true;
}

std::string dump_doc(const PaintDoc& doc) {
  std::vector<Value> layers;
  for (const Layer& layer : doc.layers) {
    std::vector<Value> strokes;
    for (const Stroke& stroke : layer.strokes) {
      std::vector<Value> points;
      for (const Point& point : stroke.points) {
        points.push_back(Value::array({Value::integer(point.x), Value::integer(point.y)}));
      }
      strokes.push_back(Value::object({
          {"color", Value::string(stroke.color)},
          {"radius", Value::integer(stroke.radius)},
          {"erase", Value::boolean(stroke.erase)},
          {"points", Value::array(std::move(points))},
      }));
    }
    layers.push_back(Value::object({
        {"id", Value::string(layer.id)},
        {"name", Value::string(layer.name)},
        {"visible", Value::boolean(layer.visible)},
        {"opacity", Value::number(layer.opacity)},
        {"strokes", Value::array(std::move(strokes))},
    }));
  }
  return json_lite::dump(Value::object({
      {"schema", Value::string(doc.schema.empty() ? kSchema : doc.schema)},
      {"painted_by", Value::string(kPaintedByCross)},
      {"name", Value::string(doc.name.empty() ? "hand" : doc.name)},
      {"still", Value::string(doc.still)},
      {"width", Value::integer(doc.width)},
      {"height", Value::integer(doc.height)},
      {"layers", Value::array(std::move(layers))},
      {"still_rewritten", Value::boolean(false)},
  }));
}

}  // namespace rp::dashboard::paintover
