// Developer CLI probe for Figure Lab 3D GLB inspection: loads a GLB file with the Figure Lab
// mesh reader and prints triangle count, truncation flag, height, bounding extents, facing,
// and horizontal band slices. Qt-free; not wired into the GUI.

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <iomanip>
#include <iostream>
#include <locale>
#include <optional>
#include <sstream>
#include <string>
#include <vector>

#include "screens/figure_lab/core/figure_profile.hpp"
#include "screens/figure_lab/view3d/figure_mesh.hpp"
#include "screens/figure_lab/view3d/figure_slice.hpp"

namespace {

using namespace rp::dashboard::figure_lab;

struct BandSpec {
  std::string name;
  double at = 0.0;
};

struct ProbeOptions {
  std::string glb_path;
  bool json = false;
  int max_triangles = kFigureMaxTriangles;
  std::vector<BandSpec> bands;
  bool show_help = false;
};

void print_usage(std::ostream& os, const char* argv0) {
  os << "Usage: " << argv0 << " [options] <file.glb>\n"
     << "Inspect a GLB mesh using the Figure Lab 3D slicer.\n\n"
     << "Options:\n"
     << "  --json                 Emit JSON output instead of plain text\n"
     << "  --band <fraction>      Slice at a normalised height fraction in (0, 1) (repeatable)\n"
     << "                         Defaults to Figure Lab bands: bust (0.72), waist (0.62), hips (0.52)\n"
     << "  --max-triangles <N>    Triangle cap for GLB loading (default " << kFigureMaxTriangles << ")\n"
     << "  -h, --help             Show this help message\n";
}

bool parse_double(const char* s, double& out) {
  if (!s || *s == '\0') return false;
  std::istringstream is(s);
  is.imbue(std::locale::classic());
  double v = 0.0;
  char trailing = '\0';
  if (!(is >> v) || (is >> trailing) || !std::isfinite(v)) return false;
  out = v;
  return true;
}

bool parse_positive_int(const char* s, int& out) {
  if (!s || *s == '\0') return false;
  char* end = nullptr;
  const long v = std::strtol(s, &end, 10);
  if (end == s || *end != '\0' || v <= 0 || v > 100000000L) return false;
  out = static_cast<int>(v);
  return true;
}

std::string fmt_fixed(double v, int prec) {
  if (std::abs(v) < 0.5e-6) v = 0.0;  // avoid "-0.0000"
  std::ostringstream os;
  os.imbue(std::locale::classic());
  os << std::fixed << std::setprecision(prec) << v;
  return os.str();
}

std::string json_escape(const std::string& s) {
  std::string out;
  out.reserve(s.size() + 2);
  out.push_back('"');
  for (unsigned char c : s) {
    switch (c) {
      case '"': out += "\\\""; break;
      case '\\': out += "\\\\"; break;
      case '\b': out += "\\b"; break;
      case '\f': out += "\\f"; break;
      case '\n': out += "\\n"; break;
      case '\r': out += "\\r"; break;
      case '\t': out += "\\t"; break;
      default:
        if (c < 0x20) {
          char buf[8];
          std::snprintf(buf, sizeof(buf), "\\u%04x", static_cast<unsigned>(c));
          out += buf;
        } else {
          out.push_back(static_cast<char>(c));
        }
        break;
    }
  }
  out.push_back('"');
  return out;
}

std::string json_opt_deg(const std::optional<double>& deg) {
  return deg ? fmt_fixed(*deg, 2) : "null";
}

std::string text_opt_deg(const std::optional<double>& deg) {
  return deg ? fmt_fixed(*deg, 2) : "none";
}

bool parse_args(int argc, char** argv, ProbeOptions& opts, std::string& error) {
  int custom_idx = 0;
  for (int i = 1; i < argc; ++i) {
    const std::string arg = argv[i];
    if (arg == "-h" || arg == "--help") {
      opts.show_help = true;
      return true;
    }
    if (arg == "--json") {
      opts.json = true;
      continue;
    }
    if (arg == "--band") {
      if (i + 1 >= argc) {
        error = "--band requires a height fraction argument";
        return false;
      }
      double frac = 0.0;
      if (!parse_double(argv[++i], frac) || frac <= 0.0 || frac >= 1.0) {
        error = "--band value must be a finite number strictly between 0 and 1";
        return false;
      }
      opts.bands.push_back(BandSpec{"band_" + std::to_string(custom_idx++), frac});
      continue;
    }
    if (arg == "--max-triangles") {
      if (i + 1 >= argc) {
        error = "--max-triangles requires a positive integer argument";
        return false;
      }
      if (!parse_positive_int(argv[++i], opts.max_triangles)) {
        error = "--max-triangles must be a positive integer";
        return false;
      }
      continue;
    }
    if (!arg.empty() && arg[0] == '-') {
      error = "unknown option: " + arg;
      return false;
    }
    if (!opts.glb_path.empty()) {
      error = "unexpected extra positional argument: " + arg;
      return false;
    }
    opts.glb_path = arg;
  }

  if (opts.glb_path.empty()) {
    error = "missing <file.glb> path";
    return false;
  }

  if (opts.bands.empty()) {
    const FigureProfile defaults;
    for (Band b : kBands) {
      opts.bands.push_back(BandSpec{band_name(b), defaults.band_at[static_cast<std::size_t>(b)]});
    }
  }
  return true;
}

}  // namespace

int main(int argc, char** argv) {
  ProbeOptions opts;
  std::string arg_err;
  if (!parse_args(argc, argv, opts, arg_err)) {
    std::cerr << "error: " << arg_err << "\n";
    print_usage(std::cerr, argc > 0 ? argv[0] : "figure_lab_slice_probe");
    return 2;
  }
  if (opts.show_help) {
    print_usage(std::cout, argc > 0 ? argv[0] : "figure_lab_slice_probe");
    return 0;
  }

  FigureMesh mesh;
  std::string load_err;
  if (!load_figure_glb(opts.glb_path, mesh, &load_err, opts.max_triangles)) {
    std::cerr << "error: failed to load " << opts.glb_path << ": " << load_err << "\n";
    return 1;
  }

  const std::optional<double> facing = figure_facing(mesh);

  struct SliceRow {
    BandSpec spec;
    FigureSlice slice;
  };
  std::vector<SliceRow> rows;
  rows.reserve(opts.bands.size());
  for (const auto& spec : opts.bands) {
    rows.push_back(SliceRow{spec, slice_figure(mesh, spec.at * mesh.height)});
  }

  if (opts.json) {
    std::cout << "{\n"
              << "  \"file\": " << json_escape(opts.glb_path) << ",\n"
              << "  \"triangles\": " << mesh.triangle_count() << ",\n"
              << "  \"truncated\": " << (mesh.truncated ? "true" : "false") << ",\n"
              << "  \"height\": " << fmt_fixed(mesh.height, 4) << ",\n"
              << "  \"bounds_x\": [" << fmt_fixed(mesh.min_x, 4) << ", " << fmt_fixed(mesh.max_x, 4) << "],\n"
              << "  \"bounds_z\": [" << fmt_fixed(mesh.min_z, 4) << ", " << fmt_fixed(mesh.max_z, 4) << "],\n"
              << "  \"facing_deg\": " << json_opt_deg(facing) << ",\n"
              << "  \"bands\": [\n";
    for (std::size_t i = 0; i < rows.size(); ++i) {
      const auto& row = rows[i];
      const auto& s = row.slice;
      std::cout << "    {"
                << "\"name\": " << json_escape(row.spec.name) << ", "
                << "\"at\": " << fmt_fixed(row.spec.at, 4) << ", "
                << "\"y\": " << fmt_fixed(s.y, 4) << ", "
                << "\"body_width\": " << fmt_fixed(s.body_width(), 4) << ", "
                << "\"body_depth\": " << fmt_fixed(s.body_depth(), 4) << ", "
                << "\"envelope_width\": " << fmt_fixed(s.width(), 4) << ", "
                << "\"envelope_depth\": " << fmt_fixed(s.depth(), 4) << ", "
                << "\"spans\": " << s.spans << ", "
                << "\"beside\": " << s.beside << ", "
                << "\"behind\": " << s.behind << ", "
                << "\"facing_deg\": " << json_opt_deg(s.facing_deg) << "}"
                << (i + 1 < rows.size() ? "," : "") << "\n";
    }
    std::cout << "  ]\n}\n";
    return 0;
  }

  std::cout << "file: " << opts.glb_path << "\n"
            << "triangles: " << mesh.triangle_count() << "\n"
            << "truncated: " << (mesh.truncated ? 1 : 0) << "\n"
            << "height: " << fmt_fixed(mesh.height, 4) << "\n"
            << "bounds_x: " << fmt_fixed(mesh.min_x, 4) << " " << fmt_fixed(mesh.max_x, 4) << "\n"
            << "bounds_z: " << fmt_fixed(mesh.min_z, 4) << " " << fmt_fixed(mesh.max_z, 4) << "\n"
            << "facing_deg: " << text_opt_deg(facing) << "\n";
  for (const auto& row : rows) {
    const auto& s = row.slice;
    std::cout << "band " << row.spec.name
              << " at=" << fmt_fixed(row.spec.at, 4)
              << " y=" << fmt_fixed(s.y, 4)
              << " body_w=" << fmt_fixed(s.body_width(), 4)
              << " body_d=" << fmt_fixed(s.body_depth(), 4)
              << " env_w=" << fmt_fixed(s.width(), 4)
              << " env_d=" << fmt_fixed(s.depth(), 4)
              << " spans=" << s.spans
              << " beside=" << s.beside
              << " behind=" << s.behind
              << " facing_deg=" << text_opt_deg(s.facing_deg) << "\n";
  }
  return 0;
}
