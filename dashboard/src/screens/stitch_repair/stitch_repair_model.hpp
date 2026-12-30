#pragma once

// Qt-free manual stitch repair document (#652). Cross places every seam point
// and mask pixel. This model stores, loads and measures that hand work. It
// never invents a seam.

#include <cstdint>
#include <string>
#include <vector>

namespace rp::dashboard::stitch_repair {

inline constexpr const char* kSchema = "rp.stitch_repair.v1";
inline constexpr const char* kPlacedByHuman = "human";

struct Point {
  int x = 0;
  int y = 0;
};

struct RepairDoc {
  std::string schema = kSchema;
  std::string placed_by = kPlacedByHuman;
  std::string original;
  std::string repair;
  int width = 0;
  int height = 0;
  std::vector<Point> seam;
  std::vector<std::uint8_t> mask;  // width * height, 0 or 1
};

struct Measure {
  double seam_length_px = 0;
  int seam_points = 0;
  int mask_pixels = 0;
  std::string hint;
};

void ensure_mask(RepairDoc& doc);
void add_seam_point(RepairDoc& doc, int x, int y);
void paint_mask(RepairDoc& doc, int x, int y, int radius, bool erase);
double seam_length(const RepairDoc& doc);
int mask_pixels(const RepairDoc& doc);
Measure measure(const RepairDoc& doc);

// True when the JSON asks this code to place a seam or names a solver.
bool payload_requests_auto_place(const std::string& json_text, std::string* reason);

bool parse_doc(const std::string& json_text, RepairDoc& out, std::string* error);
std::string dump_doc(const RepairDoc& doc);

}  // namespace rp::dashboard::stitch_repair
