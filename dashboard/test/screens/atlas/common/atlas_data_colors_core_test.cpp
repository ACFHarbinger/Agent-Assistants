// The Atlas's data colours (screens/atlas/common/atlas_data_colors.hpp): which word of a record
// is which level, and the three sets of confidence colours, which this table took over from
// three places without changing one of them. A value changed here is a change every theme,
// the map's legend and the exported pictures show.

#include <cstdio>
#include <string>

#include "screens/atlas/common/atlas_data_colors.hpp"

using namespace rp::dashboard::atlas;

namespace {

int g_failures = 0;

void check(bool ok, const std::string& what) {
  if (ok) return;
  ++g_failures;
  std::fprintf(stderr, "FAIL: %s\n", what.c_str());
}

void same(const std::string& got, const std::string& want, const std::string& what) {
  check(got == want, what + ": got " + got + ", want " + want);
}

std::string rgba(DataColor c) {
  return std::to_string(c.r) + "," + std::to_string(c.g) + "," + std::to_string(c.b) + "," + std::to_string(c.a);
}

void test_words() {
  check(confidence_of("overseer") == Confidence::Overseer, "overseer");
  check(confidence_of("overseer_reviewed") == Confidence::Overseer, "overseer_reviewed is the overseer's level");
  check(confidence_of("doc") == Confidence::Doc, "doc");
  check(confidence_of("drafted") == Confidence::Drafted, "drafted");
  check(confidence_of("inferred") == Confidence::Inferred, "inferred");
  check(confidence_of("Overseer_Reviewed") == Confidence::Overseer, "case is ignored");
  check(confidence_of("DRAFTED") == Confidence::Drafted, "case is ignored for every word");
  check(confidence_of("open") == Confidence::Open, "open");
  check(confidence_of("") == Confidence::Open, "no word is open");
  check(confidence_of("untyped") == Confidence::Open, "an unknown word is open");
  check(confidence_of(" drafted") == Confidence::Open, "a blank is not ignored");
  check(confidence_of("overseer_") == Confidence::Open, "a longer word is not the word");
}

void test_hex() {
  same(data_hex(data_rgb(0x0a0b0c)), "#0a0b0c", "small parts keep their zero");
  same(data_hex(data_rgb(0xF6D37B)), "#f6d37b", "lower case");
  same(data_hex(DataColor{224, 122, 95, 210}), "#e07a5f", "the alpha is not written");
  same(rgba(data_rgb(0x123456)), "18,52,86,255", "0xRRGGBB, opaque");
}

void test_chips() {
  struct Row {
    Confidence level;
    const char* fill;
    const char* text;
    const char* border;
    bool dashed;
  };
  const Row rows[] = {
      {Confidence::Overseer, "#3a2b12", "#f6d37b", "#d9a74a", false},
      {Confidence::Doc, "#18332a", "#8ae6c1", "#3e9b78", false},
      {Confidence::Drafted, "#152d36", "#8ee2f7", "#48b6d4", true},
      {Confidence::Inferred, "#3b2312", "#f7ba74", "#e38b3b", true},
      {Confidence::Open, "#2d2220", "#d4c3b3", "#8c7565", true},
  };
  for (const Row& row : rows) {
    const ChipColors c = confidence_chip(row.level);
    const std::string name = std::string("chip of ") + row.text;
    same(data_hex(c.fill), row.fill, name + " fill");
    same(data_hex(c.text), row.text, name + " text");
    same(data_hex(c.border), row.border, name + " border");
    check(c.dashed == row.dashed, name + ": dashed only for what nobody has decided");
    check(c.fill.a == 255 && c.text.a == 255 && c.border.a == 255, name + " is opaque");
  }
}

void test_rims() {
  same(data_hex(confidence_rim(Confidence::Overseer)), "#e5b254", "overseer rim");
  same(data_hex(confidence_rim(Confidence::Doc)), "#5ed4a4", "doc rim");
  same(data_hex(confidence_rim(Confidence::Drafted)), "#5ac6e4", "drafted rim");
  same(data_hex(confidence_rim(Confidence::Inferred)), "#ee9442", "inferred rim");
  same(data_hex(confidence_rim(Confidence::Open)), "#9e9084", "open rim");
}

void test_pins() {
  same(rgba(pin::kOverseerFill), "227,184,87,255", "overseer fill");
  same(rgba(pin::kOverseerRim), "28,22,16,255", "overseer rim");
  same(rgba(pin::kDocRim), "86,196,146,255", "doc rim");
  same(rgba(pin::kDraftedRing), "126,214,232,255", "drafted ring");
  same(rgba(pin::kInferredFill), "224,122,95,210", "inferred fill lets the art through");
  same(rgba(pin::kInferredRim), "246,173,120,255", "inferred rim");
  same(rgba(pin::kOpenFill), "156,136,214,220", "open fill lets the art through");
}

}  // namespace

int main() {
  test_words();
  test_hex();
  test_chips();
  test_rims();
  test_pins();
  if (g_failures != 0) {
    std::fprintf(stderr, "%d check(s) failed\n", g_failures);
    return 1;
  }
  std::printf("atlas_data_colors_core_tests: ok\n");
  return 0;
}
