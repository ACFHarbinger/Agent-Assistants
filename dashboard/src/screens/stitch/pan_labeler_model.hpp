#pragma once

#include "core/json/json_util.hpp"

#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace rp::dashboard::stitch {

struct PanLabelFrame {
    int kept_idx{0};
    std::string filename;
    std::string path;
    std::string sha256;
};

struct PanCutMark {
    int after_idx{0};
};

struct PanSpanMark {
    int start_idx{0};
    int end_idx{0};
    std::string axis;
    bool confirmed{true};
    // Optional short in-memory candidate label (e.g. cut_id); never exported to JSON.
    std::string label;
};

struct PanLabelExport {
    int schema_version{1};
    std::string folder_hash;
    int frame_range_start{0};
    int frame_range_end{0};
    std::vector<PanCutMark> cuts;
    std::vector<PanSpanMark> pans;
};

struct PanSuggestionLoadReport {
    int total_rows{0};
    int loaded{0};
    int skipped_other_folder{0};
    int skipped_outside_slice{0};
    int skipped_invalid{0};
    int clamped_to_slice{0};
    int duplicate_or_already_confirmed{0};
    std::vector<std::pair<std::string, int>> other_folders;
    std::string summary;
};

struct PanLabelSession {
    std::string folder_hash;
    int slice_start{0};
    int slice_end{0};
    int current_idx{0};
    std::optional<int> pan_start;
    std::optional<int> pan_end;
    std::optional<int> trimming_suggestion_idx;
    std::vector<PanLabelFrame> frames;
    std::vector<PanCutMark> cuts;
    std::vector<PanSpanMark> pans;
    std::vector<PanSpanMark> suggestions;
    std::string last_warning;
};

std::string pan_labeler_folder_hash(const std::string& folder_name);
// Uses the parent folder when the selected directory is named "frames", so a
// path such as ".../episode_512b5105/frames" exports 512b5105 and never the
// raw folder name.
std::string pan_labeler_folder_hash_from_path(const std::string& folder);
std::string pan_labeler_sha256_file(const std::string& path);
std::string pan_labeler_default_dir();
std::string pan_labeler_default_path(const std::string& folder_hash);

// Lists and sorts top-level PNGs. Does not read image bytes or compute SHA-256.
bool pan_labeler_load_folder(PanLabelSession& session, const std::string& folder,
                             std::optional<int> start_idx, std::optional<int> end_idx,
                             std::string* error);

// Frame indices referenced by confirmed cuts and pans. Empty when nothing is marked.
std::vector<int> pan_labeler_export_frame_indices(const PanLabelSession& session);

// Hash only the frames referenced by cuts and pans. Already-hashed frames stay
// cached on the session. progress(done, total) may return false to cancel.
bool pan_labeler_hash_export_frames(PanLabelSession& session, std::string* error,
                                    bool (*progress)(int done, int total, void* user) = nullptr,
                                    void* user = nullptr);

bool pan_labeler_toggle_cut(PanLabelSession& session, int after_idx);
bool pan_labeler_span_crosses_cut(const PanLabelSession& session, int start_idx, int end_idx);
bool pan_labeler_commit_span(PanLabelSession& session, const std::string& axis);
void pan_labeler_clear_span(PanLabelSession& session);
bool pan_labeler_remove_cut(PanLabelSession& session, int after_idx);
bool pan_labeler_remove_pan(PanLabelSession& session, int start_idx, int end_idx);
bool pan_labeler_edit_pan(PanLabelSession& session, int old_start, int old_end, int new_start,
                          int new_end, const std::string& axis);

bool pan_labeler_load_suggestions(PanLabelSession& session, const std::string& path,
                                  std::string* error,
                                  PanSuggestionLoadReport* report = nullptr);
bool pan_labeler_accept_suggestion(PanLabelSession& session, int index);
bool pan_labeler_accept_suggestion_with_axis(PanLabelSession& session, int index,
                                             const std::string& axis_override);
bool pan_labeler_reject_suggestion(PanLabelSession& session, int index);
bool pan_labeler_trim_suggestion(PanLabelSession& session, int index);

std::string pan_labeler_to_json(const PanLabelSession& session);
bool pan_labeler_from_json(PanLabelSession& session, const std::string& json_text,
                           std::string* error);
bool pan_labeler_save_json(PanLabelSession& session, const std::string& path,
                           std::string* error);
bool pan_labeler_load_json(PanLabelSession& session, const std::string& path, std::string* error);

bool pan_labeler_json_leaks_identity(const std::string& json_text,
                                     const std::vector<std::string>& forbidden);

}  // namespace rp::dashboard::stitch
