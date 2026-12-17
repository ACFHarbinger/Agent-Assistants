// Qt-free CLI ctest for figure_lab_slice_probe: writes a deterministic synthetic GLB fixture
// (zero real character assets), invokes the compiled CLI probe, and asserts stable numeric
// triangle count, height, bounds, facing, and band-slice output in text and JSON modes.

#include <sys/wait.h>

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <sstream>
#include <string>
#include <unistd.h>
#include <vector>

#include "synthetic_figure.hpp"

#ifndef FIGLAB_SLICE_PROBE_BIN
#error "FIGLAB_SLICE_PROBE_BIN must be defined by CMake"
#endif

namespace {

namespace fs = std::filesystem;

int g_failures = 0;

void expect(bool cond, const std::string& msg) {
  if (!cond) {
    std::cerr << "FAIL: " << msg << "\n";
    ++g_failures;
  }
}

bool near(double a, double b, double eps) { return std::abs(a - b) <= eps; }

struct CmdResult {
  int exit_code = -1;
  std::string output;
};

std::string shell_quote(const std::string& s) {
  std::string out = "'";
  for (char c : s) {
    if (c == '\'') {
      out += "'\\''";
    } else {
      out.push_back(c);
    }
  }
  out.push_back('\'');
  return out;
}

CmdResult run_probe(const std::vector<std::string>& args) {
  std::string cmd = shell_quote(FIGLAB_SLICE_PROBE_BIN);
  for (const auto& a : args) {
    cmd += " ";
    cmd += shell_quote(a);
  }
  cmd += " 2>&1";

  CmdResult res;
  FILE* pipe = popen(cmd.c_str(), "r");
  if (!pipe) return res;
  char buf[4096];
  while (std::size_t n = std::fread(buf, 1, sizeof(buf), pipe)) {
    res.output.append(buf, n);
  }
  const int status = pclose(pipe);
  if (WIFEXITED(status)) res.exit_code = WEXITSTATUS(status);
  return res;
}

struct TempFileGuard {
  fs::path path;
  ~TempFileGuard() {
    std::error_code ec;
    if (!path.empty()) fs::remove(path, ec);
  }
};

bool find_kv_double(const std::string& line, const std::string& key, double& out) {
  const std::string needle = key + "=";
  const std::size_t pos = line.find(needle);
  if (pos == std::string::npos) return false;
  std::istringstream is(line.substr(pos + needle.size()));
  is.imbue(std::locale::classic());
  return static_cast<bool>(is >> out);
}

bool find_kv_int(const std::string& line, const std::string& key, int& out) {
  const std::string needle = key + "=";
  const std::size_t pos = line.find(needle);
  if (pos == std::string::npos) return false;
  std::istringstream is(line.substr(pos + needle.size()));
  is.imbue(std::locale::classic());
  return static_cast<bool>(is >> out);
}

std::string find_line_starting_with(const std::string& text, const std::string& prefix) {
  std::istringstream is(text);
  std::string line;
  while (std::getline(is, line)) {
    if (line.rfind(prefix, 0) == 0) return line;
  }
  return {};
}

}  // namespace

int main() {
  const std::vector<float> tris = figlab_test::mannequin(1.7);
  const int expected_tris = static_cast<int>(tris.size() / 9);  // 10 cylinders * 3200 = 32000
  const std::vector<std::uint8_t> glb = figlab_test::make_glb(tris);

  TempFileGuard fixture;
  fixture.path = fs::temp_directory_path() /
                 ("figlab_slice_probe_fixture_" + std::to_string(static_cast<long>(getpid())) + ".glb");
  {
    std::ofstream out(fixture.path, std::ios::binary);
    out.write(reinterpret_cast<const char*>(glb.data()), static_cast<std::streamsize>(glb.size()));
    expect(static_cast<bool>(out), "write synthetic GLB fixture");
  }

  // 1. Default plain-text output on the synthetic mannequin.
  {
    const CmdResult r = run_probe({fixture.path.string()});
    expect(r.exit_code == 0, "default CLI run exits 0 (got " + std::to_string(r.exit_code) + ")\n" + r.output);
    expect(find_line_starting_with(r.output, "triangles: " + std::to_string(expected_tris)) != "",
           "triangles line matches " + std::to_string(expected_tris));
    expect(find_line_starting_with(r.output, "truncated: 0") != "", "truncated is 0");
    expect(find_line_starting_with(r.output, "height: 1.7000") != "", "height is 1.7000");
    const std::string facing_line = find_line_starting_with(r.output, "facing_deg: ");
    expect(!facing_line.empty(), "facing_deg line present");
    if (!facing_line.empty()) {
      std::istringstream is(facing_line.substr(std::string("facing_deg: ").size()));
      is.imbue(std::locale::classic());
      double deg = 999.0;
      expect(static_cast<bool>(is >> deg) && std::abs(deg) < 1.0,
             "facing_deg near 0 (got " + facing_line + ")");
    }

    auto check_band = [&](const std::string& name, double exp_at, double exp_y, double exp_bw, double exp_bd,
                          double exp_ew, int exp_spans, int exp_beside) {
      const std::string line = find_line_starting_with(r.output, "band " + name + " ");
      expect(!line.empty(), "found band line for " + name);
      if (line.empty()) return;
      double at = 0, y = 0, bw = 0, bd = 0, ew = 0;
      int spans = -1, beside = -1, behind = -1;
      expect(find_kv_double(line, "at", at) && near(at, exp_at, 1e-4), name + " at");
      expect(find_kv_double(line, "y", y) && near(y, exp_y, 1e-3), name + " y");
      expect(find_kv_double(line, "body_w", bw) && near(bw, exp_bw, 0.01),
             name + " body_w expected ~" + std::to_string(exp_bw) + " got " + std::to_string(bw));
      expect(find_kv_double(line, "body_d", bd) && near(bd, exp_bd, 0.01),
             name + " body_d expected ~" + std::to_string(exp_bd) + " got " + std::to_string(bd));
      expect(find_kv_double(line, "env_w", ew) && near(ew, exp_ew, 0.01),
             name + " env_w expected ~" + std::to_string(exp_ew) + " got " + std::to_string(ew));
      expect(find_kv_int(line, "spans", spans) && spans == exp_spans,
             name + " spans expected " + std::to_string(exp_spans) + " got " + std::to_string(spans));
      expect(find_kv_int(line, "beside", beside) && beside == exp_beside, name + " beside");
      expect(find_kv_int(line, "behind", behind) && behind == 0, name + " behind");
    };

    // Mannequin diameters: bust (0.32 x 0.24), waist (0.26 x 0.19), hips (0.34 x 0.23);
    // arms at x = +-0.25 with rx = 0.04 => envelope width 0.58 at all three bands.
    check_band("bust", 0.72, 0.72 * 1.7, 0.32, 0.24, 0.58, 3, 2);
    check_band("waist", 0.62, 0.62 * 1.7, 0.26, 0.19, 0.58, 3, 2);
    check_band("hips", 0.52, 0.52 * 1.7, 0.34, 0.23, 0.58, 3, 2);
  }

  // 2. JSON output mode.
  {
    const CmdResult r = run_probe({"--json", fixture.path.string()});
    expect(r.exit_code == 0, "--json exits 0");
    expect(r.output.find("\"triangles\": " + std::to_string(expected_tris) + ",") != std::string::npos,
           "JSON contains triangles");
    expect(r.output.find("\"truncated\": false,") != std::string::npos, "JSON contains truncated=false");
    expect(r.output.find("\"height\": 1.7000,") != std::string::npos, "JSON contains height=1.7000");
    expect(r.output.find("\"name\": \"bust\"") != std::string::npos, "JSON contains bust band");
    expect(r.output.find("\"name\": \"waist\"") != std::string::npos, "JSON contains waist band");
    expect(r.output.find("\"name\": \"hips\"") != std::string::npos, "JSON contains hips band");
  }

  // 3. Custom --band and --max-triangles truncation flag.
  {
    const CmdResult r = run_probe({"--band", "0.78", "--max-triangles", "1000", fixture.path.string()});
    expect(r.exit_code == 0, "custom band + max-triangles exits 0");
    expect(find_line_starting_with(r.output, "triangles: 1000") != "", "triangles capped at 1000");
    expect(find_line_starting_with(r.output, "truncated: 1") != "", "truncated flag is 1");
    expect(find_line_starting_with(r.output, "band band_0 at=0.7800 ") != "", "custom band_0 at 0.7800");
  }

  // 4. Error exit codes.
  {
    const CmdResult missing = run_probe({(fixture.path.string() + ".missing")});
    expect(missing.exit_code == 1, "missing GLB returns exit 1 (got " + std::to_string(missing.exit_code) + ")");

    const CmdResult bad_args = run_probe({"--band", "1.5", fixture.path.string()});
    expect(bad_args.exit_code == 2, "invalid --band returns exit 2 (got " + std::to_string(bad_args.exit_code) + ")");
  }

  if (g_failures != 0) {
    std::cerr << g_failures << " failure(s)\n";
    return 1;
  }
  std::cout << "figure_lab_slice_probe_test passed\n";
  return 0;
}
