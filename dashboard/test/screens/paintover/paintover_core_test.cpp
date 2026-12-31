#include "screens/paintover/paintover_model.hpp"

#include <iostream>
#include <string>

using namespace rp::dashboard::paintover;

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
  PaintDoc doc;
  doc.width = 8;
  doc.height = 6;
  doc.still = "still.png";
  ensure_layer(doc);
  begin_stroke(doc, 0, "#c04040", 0, false);
  add_stroke_point(doc, 0, 1, 1);
  add_stroke_point(doc, 0, 2, 1);
  check(doc.layers.size() == 1, "one hand-painted layer");
  check(doc.layers[0].strokes.size() == 1, "one hand-painted stroke");
  check(painted_pixels(doc) == 2, "two painted pixels");

  const Measure m = measure(doc);
  check(m.layer_count == 1, "measure reports layer count");
  check(m.stroke_count == 1, "measure reports stroke count");
  check(m.painted_pixels == 2, "measure reports painted pixels");
  check(m.hint.find("does not inpaint") != std::string::npos, "measure is a hint");
  check(doc.layers[0].strokes[0].points.size() == 2, "measure does not add strokes");

  const std::string json = dump_doc(doc);
  check(json.find("\"painted_by\":\"cross\"") != std::string::npos, "save marks Cross paint");
  check(json.find("inpaint") == std::string::npos, "save writes no inpaint");
  check(json.find("auto_fix") == std::string::npos, "save writes no auto-fix");

  PaintDoc loaded;
  std::string error;
  check(parse_doc(json, loaded, &error), "reload saved document");
  check(loaded.layers.size() == 1, "reloaded layer count");
  check(loaded.layers[0].strokes[0].points.size() == 2, "reloaded stroke points");
  check(loaded.layers[0].strokes[0].points[1].x == 2, "reloaded point matches");
  check(painted_pixels(loaded) == painted_pixels(doc), "reloaded paint matches");

  PaintDoc refused;
  check(!parse_doc(R"({"painted_by":"cross","inpaint":true,"layers":[]})", refused, &error),
        "inpaint payload is refused");
  check(!parse_doc(R"({"painted_by":"agent","layers":[]})", refused, &error),
        "agent paint is refused");
  std::string reason;
  check(payload_requests_auto_fix(R"({"auto_fix":true})", &reason), "auto_fix is refused");
  check(payload_requests_auto_fix(R"({"heal":true})", &reason), "heal is refused");

  if (g_failures == 0) {
    std::cout << "paintover_core_test OK (" << g_checks << " checks)\n";
  }
  return g_failures == 0 ? 0 : 1;
}
