#include "screens/stitch_repair/stitch_repair_model.hpp"

#include <cmath>
#include <iostream>
#include <string>

using namespace rp::dashboard::stitch_repair;

namespace {

int g_checks = 0;
int g_failures = 0;

void check(bool cond, const std::string& label) {
  ++g_checks;
  if (!cond) {
    std::cerr << "FAIL: " << label << "\n";
    ++g_failures;
  }
}

}  // namespace

int main() {
  RepairDoc doc;
  doc.width = 8;
  doc.height = 6;
  ensure_mask(doc);
  add_seam_point(doc, 1, 1);
  add_seam_point(doc, 4, 5);
  paint_mask(doc, 2, 2, 1, false);
  check(doc.seam.size() == 2, "two hand-placed seam points");
  check(mask_pixels(doc) > 0, "hand-painted mask has pixels");
  check(std::abs(seam_length(doc) - 5.0) < 1e-9, "seam length is 5 px");

  const Measure m = measure(doc);
  check(m.seam_points == 2, "measure reports point count");
  check(m.mask_pixels == mask_pixels(doc), "measure reports mask coverage");
  check(m.hint.find("does not place a seam") != std::string::npos, "measure is a hint");
  check(doc.seam.size() == 2, "measure does not add seam points");

  const std::string json = dump_doc(doc);
  check(json.find("\"placed_by\":\"human\"") != std::string::npos, "save marks human placement");
  check(json.find("auto_seam") == std::string::npos, "save writes no auto seam");

  RepairDoc loaded;
  std::string error;
  check(parse_doc(json, loaded, &error), "reload saved document");
  check(loaded.seam.size() == 2 && loaded.seam[1].x == 4 && loaded.seam[1].y == 5,
        "reloaded seam matches");
  check(mask_pixels(loaded) == mask_pixels(doc), "reloaded mask matches");

  RepairDoc refused;
  check(!parse_doc(R"({"placed_by":"human","auto_seam":[[0,0],[1,1]]})", refused, &error),
        "auto_seam payload is refused");
  check(!parse_doc(R"({"placed_by":"solver","seam":[[0,0],[2,2]]})", refused, &error),
        "solver placement is refused");
  std::string reason;
  check(payload_requests_auto_place(R"({"suggested_seam":[[0,0]]})", &reason),
        "suggested_seam is auto-place");

  if (g_failures == 0) {
    std::cout << "stitch_repair_core_test OK (" << g_checks << " checks)\n";
  }
  return g_failures == 0 ? 0 : 1;
}
