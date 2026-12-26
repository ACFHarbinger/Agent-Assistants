#pragma once

// Deterministic CPU-only comic/manga Auto Panels detector (#594).
// Performs border trim, horizontal/vertical gutter projection, slanted-gutter polygon
// splitting, and LTR/RTL reading-order sorting. Zero speech-balloon detection/masking in v1.

#include "core/selection_manifest.hpp"

#include <QByteArray>
#include <QDateTime>
#include <QImage>
#include <QPolygon>

#include <functional>
#include <string>
#include <vector>

namespace rp::dashboard::extract {

enum class ReadingOrder {
    Ltr,
    Rtl,
};

std::string to_string(ReadingOrder order);
ReadingOrder parse_reading_order(const std::string& raw);

struct AutoPanelParams {
    int white_threshold{235};   // Luminance >= threshold counts as bright background gutter
    int black_threshold{20};    // Luminance <= threshold counts as dark background gutter
    int min_gutter_px{6};       // Minimum contiguous gutter width in pixels
    int min_panel_px{40};       // Minimum panel bounding-box dimension
    double max_slant_deg{18.0}; // Maximum slanted-gutter cut angle in degrees
    double slant_step_deg{2.0}; // Deterministic angle scan step
    double gutter_ratio{0.93};  // Fraction of pixels along band that must be gutter color
    ReadingOrder order{ReadingOrder::Ltr};
};

struct DetectedPanel {
    int index{0};          // 1-based reading-order index
    QPolygon polygon;      // Convex polygon in image pixel coordinates
    std::string filename;  // "{stem}_p{NNN}.png"
};

// Detects ordered panel polygons from an image without modifying the image. A large page takes
// seconds, so `stop` is asked often; once it returns true the result is empty.
std::vector<DetectedPanel> detect_comic_panels(const QImage& image,
                                               const std::string& stem,
                                               const AutoPanelParams& params = {},
                                               const std::function<bool()>& stop = {});

// Sorts panel polygons into reading order (rows top-to-bottom; LTR or RTL within rows).
void sort_panels_reading_order(std::vector<DetectedPanel>& panels,
                               ReadingOrder order,
                               const std::string& stem);

// Renders a polygon crop (masked cleanly outside the polygon onto transparent/white background).
QImage crop_panel_polygon(const QImage& source, const QPolygon& polygon);

// SHA-256 hex digest of a file on disk (empty on error).
QByteArray compute_source_sha256_hex(const std::string& path);

// Builds a canonical rp.selection_manifest.v1 recording panel polygons and source SHA-256 digests.
selection::Selection build_panel_selection_manifest(
    const std::string& manifest_id,
    const std::vector<std::tuple<std::string, std::string, QByteArray, DetectedPanel>>& records);

// Non-destructive batch folder export: reads every image in folder_path, writes cropped panel PNGs
// into out_dir/<stem>/, and emits selection_manifest.json with polygons & source SHA-256 digests.
struct BatchPanelExportResult {
    bool ok{false};
    bool cancelled{false};  // stopped early: finished pages are recorded, no manifest is written
    int pages_processed{0};
    int panels_exported{0};
    std::string manifest_path;
    std::string error;
};

// A page that is cut with these panels, whatever an earlier export recorded for it. Without panels
// it is searched afresh.
struct EditedPage {
    std::string source_path;
    std::vector<DetectedPanel> panels;
    QDateTime modified{};  // of the image they belong to; an image changed since is not cut with them
};

// The panels an export into `out_dir` recorded for this page. Panels numbered in the other reading
// order are numbered for `order`. Empty when there are none or the image has changed.
std::vector<DetectedPanel> recorded_panels(const std::string& out_dir, const std::string& source_path,
                                           ReadingOrder order);

// Records a page cut on its own into `out_dir`, for recorded_panels and the next batch export, and
// returns an empty string. `page.modified` must be set. Otherwise nothing is recorded and the reason
// is returned, in words for the user: the image has changed since, a crop is missing, or a batch
// export put another image of this file name there (from another path that still exists).
// A batch export, by contrast, replaces a same-named page of another folder, crops and record.
std::string record_cut_page(const std::string& out_dir, const EditedPage& page);

// `keep_going(done, total)` is asked before each page, with `total` above 0; false stops there.
// Running the export again picks up where it stopped. A page that was recorded before and has not
// changed is never searched again: if it must be cut, its recorded panels are used.
BatchPanelExportResult export_batch_panel_folder(
    const std::string& folder_path, const std::string& out_dir, const AutoPanelParams& params = {},
    const std::vector<EditedPage>& edited = {}, const std::function<bool(int, int)>& keep_going = {});

}  // namespace rp::dashboard::extract
