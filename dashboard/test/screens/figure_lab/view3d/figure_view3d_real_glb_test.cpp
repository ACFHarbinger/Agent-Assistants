// Reads real character GLBs from the host checkout (game/art/models/characters) in place.
// Nothing is copied or written. Exits 77 (skipped) when the models are not there.
//
// Checks one Tripo model (normalised to 1.0 high) and one Kimi model (metres): height, that
// the whole mesh was read (no 200k truncation), and that the waist is narrower than the
// hips or the bust. Then prints one line per character GLB found, as a survey.

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <filesystem>
#include <iostream>
#include <string>
#include <vector>

#include "screens/figure_lab/view3d/figure_measure.hpp"
#include "screens/figure_lab/view3d/figure_mesh.hpp"
#include "screens/figure_lab/view3d/figure_raster.hpp"

using namespace rp::dashboard::figure_lab;
namespace fs = std::filesystem;

namespace {

int g_failures = 0;

void expect(bool cond, const std::string& msg) {
  if (!cond) {
    std::cerr << "FAIL: " << msg << "\n";
    ++g_failures;
  }
}

double ms_since(std::chrono::steady_clock::time_point t0) {
  return std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
}

const MeshBandReading& at(const MeshBandReadings& r, Band b) { return r[static_cast<std::size_t>(b)]; }

fs::path first_existing(const fs::path& root, const std::vector<std::string>& rel) {
  for (const auto& r : rel) {
    std::error_code ec;
    if (fs::is_regular_file(root / r, ec)) return root / r;
  }
  return {};
}

std::string line_for(const fs::path& path, const FigureMesh& f, const FigureReadings& r) {
  char buf[600];
  const MeshBandReading& b = at(r.original, Band::Bust);
  const MeshBandReading& w = at(r.original, Band::Waist);
  const MeshBandReading& h = at(r.original, Band::Hips);
  std::snprintf(buf, sizeof buf,
                "%-58s tris %7d%s  h %.3f  w/h bust %.3f waist %.3f hips %.3f  (%%H)  spans %d/%d/%d  behind %d/%d/%d  facing %s",
                path.string().c_str(), f.triangle_count(), f.truncated ? " TRUNC" : "", f.height,
                b.m.width_units / f.height * 100, w.m.width_units / f.height * 100,
                h.m.width_units / f.height * 100, b.spans, w.spans, h.spans, b.behind, w.behind, h.behind,
                b.facing_deg ? std::to_string(static_cast<int>(std::lround(*b.facing_deg))).c_str() : "-");
  return buf;
}

// One model: load, measure, check. `lo`/`hi` bound the height in model units.
void check_model(const fs::path& path, const char* label, double lo, double hi) {
  FigureMesh f;
  std::string err;
  const auto t0 = std::chrono::steady_clock::now();
  const bool ok = load_figure_glb(path, f, &err, 400000);
  const double load_ms = ms_since(t0);
  expect(ok, std::string(label) + ": loads (" + err + ")");
  if (!ok) return;
  std::cout << label << ": " << path.filename().string() << " " << f.triangle_count() << " triangles, height "
            << f.height << " units, load " << load_ms << " ms\n";
  expect(!f.truncated, std::string(label) + ": read whole at max_triangles 400000");
  expect(f.height >= lo && f.height <= hi,
         std::string(label) + ": height " + std::to_string(f.height) + " within [" + std::to_string(lo) + ", " +
             std::to_string(hi) + "]");

  FigureProfile p;
  p.band(Band::Hips).width = 1.05;
  auto t1 = std::chrono::steady_clock::now();
  const FigureMesh adj = apply_profile(f, p);
  const double apply_ms = ms_since(t1);
  t1 = std::chrono::steady_clock::now();
  const FigureReadings r = measure_figure(f, adj, p, CardTargets{}, {false, false, false});
  const double measure_ms = ms_since(t1);
  t1 = std::chrono::steady_clock::now();
  const RasterFrame frame = fit_frame(900, 1200, f, 0.0);
  const auto ghost = render_silhouette(f, frame);
  const FigureImage img = render_figure(&adj, &ghost, frame, RenderOptions{});
  const double render_ms = ms_since(t1);
  std::cout << "  apply " << apply_ms << " ms, measure (original + adjusted) " << measure_ms
            << " ms, ghost + render 900x1200 " << render_ms << " ms, covered " << img.covered << " px\n";
  expect(apply_ms + measure_ms + render_ms < 1000.0, std::string(label) + ": re-render under a second");

  const double bust = at(r.original, Band::Bust).m.width_units;
  const double waist = at(r.original, Band::Waist).m.width_units;
  const double hips = at(r.original, Band::Hips).m.width_units;
  std::cout << "  body widths (units): bust " << bust << " waist " << waist << " hips " << hips << "; spans "
            << at(r.original, Band::Bust).spans << "/" << at(r.original, Band::Waist).spans << "/"
            << at(r.original, Band::Hips).spans << "\n";
  for (Band b : kBands) {
    const MeshBandReading& br = at(r.original, b);
    std::cout << "  " << band_name(b) << ": " << confidence_name(br.m.confidence);
    for (const auto& why : br.m.reasons) std::cout << "; " << why;
    std::cout << "\n";
  }
  expect(waist > 0 && waist < std::max(hips, bust),
         std::string(label) + ": waist narrower than hips or bust");
  const double adj_hips = at(r.adjusted, Band::Hips).m.width_units;
  expect(adj_hips > hips, std::string(label) + ": +5 % hips widens the hip reading");
}

}  // namespace

int main() {
  const fs::path repo = FIGLAB_REPO_ROOT;
  const fs::path chars = repo / "game" / "art" / "models" / "characters";
  std::error_code ec;
  if (repo.empty() || !fs::is_directory(chars, ec)) {
    std::cout << "SKIPPED: no game/art/models/characters under '" << repo.string() << "'\n";
    return 77;
  }
  const fs::path tripo = first_existing(chars, {"aurora/tripo/aurora_tripo.glb", "kestra/tripo/kestra_tripo.glb",
                                                "rin/tripo/rin_tripo.glb"});
  const fs::path kimi = first_existing(chars, {"aurora/kimi/aurora_kimi.glb", "kestra/kimi/kestra_kimi.glb",
                                               "rin/kimi/rin_kimi.glb"});
  if (tripo.empty() || kimi.empty()) {
    std::cout << "SKIPPED: the Tripo or Kimi test models are not in " << chars.string() << "\n";
    return 77;
  }
  check_model(tripo, "tripo", 0.95, 1.05);
  check_model(kimi, "kimi", 1.4, 2.1);

  // Survey: every character GLB, read whole, original readings (no card, default bands).
  std::vector<fs::path> all;
  for (const auto& e : fs::recursive_directory_iterator(chars, ec)) {
    if (e.is_regular_file() && e.path().extension() == ".glb") all.push_back(e.path());
  }
  std::sort(all.begin(), all.end());
  std::cout << "survey of " << all.size() << " GLBs (widths are the body part at the band, % of height):\n";
  for (const auto& path : all) {
    FigureMesh f;
    std::string err;
    if (!load_figure_glb(path, f, &err, 400000)) {
      std::cout << fs::relative(path, chars).string() << ": " << err << "\n";
      continue;
    }
    const FigureReadings r = measure_figure(f, f, FigureProfile{}, CardTargets{}, {false, false, false});
    std::cout << line_for(fs::relative(path, chars), f, r) << "\n";
  }

  if (g_failures) {
    std::cerr << g_failures << " failure(s)\n";
    return 1;
  }
  std::cout << "figure_lab_view3d_real_glb_tests: all passed\n";
  return 0;
}
