#pragma once

// Qt-free paintover document (#656). Cross paints every layer over a still.
// Save and reload keep those layers. Measure reports coverage only.

#include <string>
#include <vector>

namespace rp::dashboard::paintover {

inline constexpr const char* kSchema = "rp.paintover.v1";
inline constexpr const char* kPaintedByCross = "cross";

struct Point {
  int x = 0;
  int y = 0;
};

struct Stroke {
  std::string color = "#c04040";
  int radius = 1;
  bool erase = false;
  std::vector<Point> points;
};

struct Layer {
  std::string id;
  std::string name;
  bool visible = true;
  double opacity = 1.0;
  std::vector<Stroke> strokes;
};

struct PaintDoc {
  std::string schema = kSchema;
  std::string painted_by = kPaintedByCross;
  std::string name = "hand";
  std::string still;
  int width = 0;
  int height = 0;
  std::vector<Layer> layers;
};

struct Measure {
  int layer_count = 0;
  int stroke_count = 0;
  int painted_pixels = 0;
  std::string hint;
};

void ensure_layer(PaintDoc& doc);
void add_layer(PaintDoc& doc, const std::string& name);
void begin_stroke(PaintDoc& doc, int layer_index, const std::string& color, int radius,
                  bool erase);
void add_stroke_point(PaintDoc& doc, int layer_index, int x, int y);
int painted_pixels(const PaintDoc& doc);
Measure measure(const PaintDoc& doc);

bool payload_requests_auto_fix(const std::string& json_text, std::string* reason);
bool parse_doc(const std::string& json_text, PaintDoc& out, std::string* error);
std::string dump_doc(const PaintDoc& doc);

}  // namespace rp::dashboard::paintover
