// Qt-free ctest for the Figure Lab proportion core (VIZ-STUDIO).

#include <cmath>
#include <cstdlib>
#include <iostream>

#include "screens/figure_lab/core/figure_profile.hpp"

using namespace rp::dashboard::figure_lab;

namespace {

void expect(bool cond, const char* msg) {
  if (!cond) {
    std::cerr << "FAIL: " << msg << "\n";
    std::exit(1);
  }
}

bool near(double a, double b, double eps = 1e-9) { return std::abs(a - b) <= eps; }

}  // namespace

int main() {
  // The identity profile moves nothing, in 3D and in 2D.
  {
    const FigureProfile id;
    expect(id.is_identity(), "default profile is the identity");
    const Point3 p = apply(id, 1.7, {0.12, 1.05, -0.08});
    expect(near(p.x, 0.12) && near(p.y, 1.05) && near(p.z, -0.08), "identity keeps a 3D point");
    const ImageFrame frame{400, 1000, 100};
    const Point2 q = apply_image(id, frame, {460, 380}, false);
    expect(near(q.x, 460) && near(q.y, 380), "identity keeps an image point");
  }

  // A waist change scales x at the waist, fades out, and leaves the feet and crown alone.
  {
    FigureProfile p;
    p.band(Band::Waist).width = 1.10;
    const double h = 2.0;
    const double waist_y = p.band_at[1] * h;
    expect(near(apply(p, h, {0.1, waist_y, 0.1}).x, 0.11), "waist width applies at the waist");
    expect(near(apply(p, h, {0.1, waist_y, 0.1}).z, 0.1), "width leaves depth alone");
    expect(near(apply(p, h, {0.1, 0.0, 0}).x, 0.1), "feet are untouched");
    expect(near(apply(p, h, {0.1, h, 0}).x, 0.1), "crown is untouched");
    // Monotonic fade from the band centre outward.
    double last = 1.10 + 1e-12;
    for (int i = 0; i <= 10; ++i) {
      const double t = p.band_at[1] + i * p.falloff / 10.0;
      const double k = scale_at(p, t).width;
      expect(k <= last + 1e-12, "the waist bump fades monotonically");
      last = k;
    }
    expect(near(scale_at(p, p.band_at[1] + p.falloff).width, 1.0), "no effect past falloff");
  }

  // Overlapping bands never exceed the strongest band's factor.
  {
    FigureProfile p;
    p.falloff = 0.2;  // wide enough that all three overlap
    p.band(Band::Bust).width = 1.2;
    p.band(Band::Waist).width = 1.2;
    p.band(Band::Hips).width = 1.2;
    for (int i = 0; i <= 100; ++i) {
      const double k = scale_at(p, i / 100.0).width;
      expect(k <= 1.2 + 1e-9 && k >= 1.0 - 1e-9, "overlap stays within the band factors");
    }
  }

  // Height scale stretches y about the floor, in 3D and in the image.
  {
    FigureProfile p;
    p.height_scale = 1.05;
    expect(near(apply(p, 1.7, {0, 1.0, 0}).y, 1.05), "3D height scale");
    const ImageFrame frame{400, 1000, 100};
    expect(near(apply_image(p, frame, {400, 1000}, false).y, 1000), "floor row stays");
    expect(near(apply_image(p, frame, {400, 100}, false).y, 1000 - 900 * 1.05), "crown row moves");
  }

  // The image warp inverts exactly, front and side.
  {
    FigureProfile p;
    p.height_scale = 0.97;
    p.band(Band::Bust).width = 1.08;
    p.band(Band::Bust).depth = 1.15;
    p.band(Band::Hips).width = 0.93;
    const ImageFrame frame{512, 1800, 120};
    for (bool side : {false, true}) {
      for (double y = 150; y < 1800; y += 37) {
        const Point2 src{430, y};
        const Point2 dst = apply_image(p, frame, src, side);
        const Point2 back = unapply_image(p, frame, dst, side);
        expect(near(back.x, src.x, 1e-6) && near(back.y, src.y, 1e-6), "warp round-trips");
      }
    }
  }

  // Scale basis needs both a card height and a positive length; no centimetre is invented.
  {
    CardTargets t;
    expect(!cm_per_unit(900, t).has_value(), "no card height, no scale");
    t.height_cm = 180;
    expect(near(*cm_per_unit(900, t), 0.2), "180 cm over 900 px");
    expect(!cm_per_unit(0, t).has_value(), "zero length, no scale");
  }

  // Landmarks override band heights and keep bust above waist above hips.
  {
    const FigureProfile p = with_landmarks(FigureProfile{}, 0.70, 0.71, 0.50);
    expect(p.band_at[0] > p.band_at[1] && p.band_at[1] > p.band_at[2], "band order enforced");
    expect(near(p.band_at[2], 0.50), "hips landmark kept");
    const FigureProfile q = with_landmarks(FigureProfile{}, std::nullopt, 0.60, std::nullopt);
    expect(near(q.band_at[1], 0.60) && near(q.band_at[0], 0.72), "missing landmarks keep defaults");
  }

  expect(std::string(band_name(Band::Hips)) == "hips", "band names");
  expect(std::string(confidence_name(Confidence::Unreliable)) == "unreliable", "confidence names");
  expect(std::string(scale_basis_name(ScaleBasis::CardHeight)) == "card_height", "basis names");
  std::cout << "figure_profile_test: ok\n";
  return 0;
}
