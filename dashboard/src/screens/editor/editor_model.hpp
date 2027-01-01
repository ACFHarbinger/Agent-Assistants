#pragma once

// Qt-free core for the native Editor screen (#230), ported from
// dashboard/src/screens/Editor.tsx: job/set listing, set image lookup,
// crop/rotate payload building, aspect presets, and preview URLs.

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "core/json/json_lite.hpp"

namespace rp::dashboard::editor {

struct Job {
  std::string id;
  std::string workflow;
  std::string asset_id;
  bool has_image = false;
};

struct ArtSet {
  std::string id;
  std::string name;
};

struct SetImage {
  std::string name;
  std::string bucket;
  int64_t width = 0;
  int64_t height = 0;
  std::string sha256 = {};
};

struct ArtSetDetail {
  std::string id;
  std::string name;
  std::vector<SetImage> images;
};

struct Crop {
  int64_t x = 0;
  int64_t y = 0;
  int64_t w = 0;
  int64_t h = 0;
};

bool parse_jobs(const json_lite::Value& root, std::vector<Job>& out);        // GET /jobs
bool parse_sets(const json_lite::Value& root, std::vector<ArtSet>& out);      // GET /sets
bool parse_set_detail(const json_lite::Value& root, ArtSetDetail& out);       // GET /sets/{id}

// Only jobs with an image are editable in the web UI.
std::vector<Job> editable_jobs(const std::vector<Job>& jobs);

// POST .../edit payload from the raw form strings. Empty w/h -> no crop;
// empty rotate -> no rotation (web UI semantics).
json_lite::Value build_edit_payload(const std::string& x, const std::string& y,
                                    const std::string& w, const std::string& h,
                                    const std::string& rotate);

// Centered crop box for an aspect preset (web UI applyAspectPreset).
Crop aspect_preset(int64_t base_w, int64_t base_h, int64_t ratio_w, int64_t ratio_h);

// Preview URLs (loopback paths the widget turns into png requests).
std::string job_image_path(const std::string& job_id);                       // /jobs/{id}/image
std::string set_image_path(const std::string& set_id, const std::string& name,
                           const std::string& bucket);                        // /sets/{id}/image?...

// Second-Mind note editor (wiki links, KaTeX math spans, backlinks) on /ca/vault.
struct WikiRange {
  size_t start = 0;
  size_t end = 0;
  std::string target;
  std::string anchor;
};

struct MathSpan {
  size_t start = 0;
  size_t end = 0;
  std::string kind;  // inline | display
  std::string tex;
};

struct TagRange {
  size_t start = 0;
  size_t end = 0;
  std::string tag;
};

struct VaultNote {
  std::string id;
  std::string title;
  std::string path;
  std::string body;
  std::vector<std::string> supertags;
  std::vector<std::string> links;
  std::string sha256;
};

struct Backlink {
  std::string id;
  std::string title;
  std::string path;
};

std::vector<WikiRange> wikilink_ranges(std::string_view body);
std::vector<std::string> wikilink_targets(std::string_view body);
std::vector<MathSpan> math_spans(std::string_view body);
std::vector<TagRange> hashtag_ranges(std::string_view body);
std::vector<Backlink> backlinks_for(const std::vector<VaultNote>& notes, const std::string& title);

bool parse_vault_note(const json_lite::Value& root, VaultNote& out);
bool parse_vault_notes(const json_lite::Value& root, std::vector<VaultNote>& out);
bool parse_backlinks(const json_lite::Value& root, std::vector<Backlink>& out);

json_lite::Value build_note_create_payload(const std::string& title, const std::string& body,
                                           const std::string& directory);
json_lite::Value build_note_save_payload(const std::string& title, const std::string& body,
                                         const std::string& base_sha256);

std::string vault_notes_path();
std::string vault_note_path(const std::string& id);
std::string vault_backlinks_path(const std::string& id);
std::string render_tex_math(std::string_view tex, bool display = false);
std::string math_preview_html(std::string_view body);

}  // namespace rp::dashboard::editor
