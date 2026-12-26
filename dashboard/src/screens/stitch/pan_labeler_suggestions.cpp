#include "pan_labeler_model.hpp"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <fstream>
#include <map>
#include <sstream>
#include <string>
#include <vector>

namespace rp::dashboard::stitch {
namespace {

using rp::dashboard::json_util::JsonValue;

std::string to_lower(std::string s) {
    for (char& c : s) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return s;
}

std::string trim_ws(std::string s) {
    size_t a = 0;
    while (a < s.size() && std::isspace(static_cast<unsigned char>(s[a]))) ++a;
    size_t b = s.size();
    while (b > a && std::isspace(static_cast<unsigned char>(s[b - 1]))) --b;
    return s.substr(a, b - a);
}

void strip_utf8_bom(std::string& s) {
    if (s.size() >= 3 && static_cast<unsigned char>(s[0]) == 0xEF &&
        static_cast<unsigned char>(s[1]) == 0xBB && static_cast<unsigned char>(s[2]) == 0xBF) {
        s.erase(0, 3);
    }
}

std::string sanitize_label(const std::string& raw) {
    std::string out = trim_ws(raw);
    for (char& c : out) {
        if (c == '/' || c == '\\' || c == '\r' || c == '\n') c = '_';
    }
    if (out.size() > 40) out.resize(40);
    return out;
}

bool parse_strict_int(const std::string& raw, int& out) {
    const std::string s = trim_ws(raw);
    if (s.empty()) return false;
    size_t idx = 0;
    if (s[0] == '-' || s[0] == '+') idx = 1;
    if (idx >= s.size()) return false;
    for (size_t i = idx; i < s.size(); ++i) {
        if (!std::isdigit(static_cast<unsigned char>(s[i]))) return false;
    }
    try {
        const long long v = std::stoll(s);
        if (v < -1000000000LL || v > 1000000000LL) return false;
        out = static_cast<int>(v);
        return true;
    } catch (...) {
        return false;
    }
}

std::string read_file(const std::string& path) {
    std::ifstream in(path, std::ios::binary);
    if (!in) return {};
    std::ostringstream ss;
    ss << in.rdbuf();
    return ss.str();
}

std::string axis_from_string(const std::string& raw) {
    const std::string a = to_lower(trim_ws(raw));
    if (a == "v" || a == "vertical" || a == "vpan" || a == "vertical_pan" || a == "1")
        return "vertical";
    if (a == "h" || a == "horizontal" || a == "hpan" || a == "horizontal_pan" || a == "0")
        return "horizontal";
    return {};
}

std::string axis_from_json(const JsonValue& v) {
    if (v.is_string()) return axis_from_string(v.as_string());
    if (v.is_int()) return v.as_int() == 1 ? "vertical" : (v.as_int() == 0 ? "horizontal" : "");
    return {};
}

bool json_non_neg_int(const JsonValue& v, int& out) {
    if (v.is_int()) {
        const auto val = v.as_int(-1);
        if (val < 0 || val > 1000000000) return false;
        out = static_cast<int>(val);
        return true;
    }
    if (v.is_string()) {
        int val = -1;
        if (parse_strict_int(v.as_string(), val) && val >= 0) {
            out = val;
            return true;
        }
    }
    return false;
}

bool looks_like_shift_dump(const JsonValue& root) {
    const auto* arr = root.as_array();
    if (!arr || arr->empty()) return false;
    int checked = 0;
    int shift_like = 0;
    for (const auto& item : *arr) {
        const auto* row = item.as_array();
        if (!row || row->size() != 3) return false;
        if (!((*row)[0].is_number() && (*row)[1].is_number() && (*row)[2].is_number())) return false;
        const double dx = (*row)[0].as_double(0.0);
        const double dy = (*row)[1].as_double(0.0);
        const double conf = (*row)[2].as_double(-1.0);
        if (conf >= 0.0 && conf <= 1.0001 &&
            (dx < 0.0 || dy < 0.0 || std::floor(dx) != dx || std::floor(dy) != dy ||
             (conf > 0.0 && conf < 1.0))) {
            ++shift_like;
        }
        if (++checked >= 20) break;
    }
    return shift_like > 0;
}

struct RawCandidate {
    int start_idx{-1};
    int end_idx{-1};
    std::string axis;
    std::string folder_hash;
    std::string label;
    bool valid{false};
};

std::string normalize_folder_token(const std::string& raw) {
    const std::string s = trim_ws(raw);
    if (s.empty()) return {};
    return to_lower(pan_labeler_folder_hash_from_path(s));
}

RawCandidate candidate_from_json(const JsonValue& v, const std::string& inherited_folder) {
    RawCandidate out;
    out.folder_hash = inherited_folder;
    if (v.is_array()) {
        const auto* arr = v.as_array();
        if (!arr || arr->size() < 2) return out;
        if (arr->size() >= 4) {
            // Wave 4 tuple: [total_shift, start_idx, end_idx, axis]
            if (!json_non_neg_int((*arr)[1], out.start_idx) ||
                !json_non_neg_int((*arr)[2], out.end_idx))
                return out;
            out.axis = axis_from_json((*arr)[3]);
            out.valid = out.end_idx >= out.start_idx;
            return out;
        }
        // 2- or 3-element tuple: [start_idx, end_idx] or [start_idx, end_idx, axis]
        if (!json_non_neg_int((*arr)[0], out.start_idx) ||
            !json_non_neg_int((*arr)[1], out.end_idx))
            return out;
        if (arr->size() == 3) {
            out.axis = axis_from_json((*arr)[2]);
            if (out.axis.empty() && !((*arr)[2].is_string() && trim_ws((*arr)[2].as_string()).empty()))
                return out;
        }
        out.valid = out.end_idx >= out.start_idx;
        return out;
    }
    if (!v.is_object()) return out;

    auto find_int = [&](std::initializer_list<const char*> keys, int& dst) {
        for (const char* k : keys) {
            if (const auto* x = v.find(k)) {
                if (json_non_neg_int(*x, dst)) return true;
            }
        }
        return false;
    };
    const bool has_start =
        find_int({"start_idx", "start", "kept_first", "first_frame", "frame_start"}, out.start_idx);
    const bool has_end =
        find_int({"end_idx", "end", "kept_last", "last_frame", "frame_end"}, out.end_idx);
    if (!has_start || !has_end || out.end_idx < out.start_idx) return out;

    for (const char* k : {"axis", "pan_axis", "direction_axis"}) {
        if (const auto* ax = v.find(k)) {
            out.axis = axis_from_json(*ax);
            if (!out.axis.empty()) break;
        }
    }
    if (out.axis.empty()) {
        if (const auto* kind = v.find("kind"); kind && kind->is_string()) {
            out.axis = axis_from_string(kind->as_string());
        }
    }
    for (const char* k : {"folder_hash", "folder", "episode_hash", "source_hash"}) {
        if (const auto* fh = v.find(k); fh && fh->is_string() && !trim_ws(fh->as_string()).empty()) {
            out.folder_hash = normalize_folder_token(fh->as_string());
            break;
        }
    }
    for (const char* k : {"cut_id", "id", "candidate_id"}) {
        if (const auto* id = v.find(k); id && id->is_string() && !trim_ws(id->as_string()).empty()) {
            out.label = sanitize_label(id->as_string());
            break;
        }
    }
    out.valid = true;
    return out;
}

void collect_json_candidates(const JsonValue& v, const std::string& inherited_folder,
                             std::vector<RawCandidate>& out) {
    if (v.is_array()) {
        const auto* arr = v.as_array();
        if (!arr) return;
        for (const auto& item : *arr) {
            out.push_back(candidate_from_json(item, inherited_folder));
        }
        return;
    }
    if (!v.is_object()) return;
    std::string folder = inherited_folder;
    for (const char* k : {"folder_hash", "folder", "episode_hash", "source_hash"}) {
        if (const auto* fh = v.find(k); fh && fh->is_string() && !trim_ws(fh->as_string()).empty()) {
            folder = normalize_folder_token(fh->as_string());
            break;
        }
    }
    for (const char* key : {"pans", "candidates", "ranges", "groups", "suggestions", "clips"}) {
        if (const auto* child = v.find(key)) collect_json_candidates(*child, folder, out);
    }
}

std::vector<std::string> split_csv_line(const std::string& line) {
    std::vector<std::string> cells;
    std::string cur;
    bool quoted = false;
    for (size_t i = 0; i < line.size(); ++i) {
        const char c = line[i];
        if (c == '"') {
            if (quoted && i + 1 < line.size() && line[i + 1] == '"') {
                cur.push_back('"');
                ++i;
            } else {
                quoted = !quoted;
            }
            continue;
        }
        if (c == ',' && !quoted) {
            cells.push_back(cur);
            cur.clear();
            continue;
        }
        cur.push_back(c);
    }
    cells.push_back(cur);
    return cells;
}

int csv_col(const std::vector<std::string>& header, std::initializer_list<const char*> names) {
    for (size_t i = 0; i < header.size(); ++i) {
        const std::string h = to_lower(trim_ws(header[i]));
        for (const char* n : names)
            if (h == n) return static_cast<int>(i);
    }
    return -1;
}

void sort_spans(std::vector<PanSpanMark>& pans) {
    std::sort(pans.begin(), pans.end(), [](const PanSpanMark& a, const PanSpanMark& b) {
        if (a.start_idx != b.start_idx) return a.start_idx < b.start_idx;
        return a.end_idx < b.end_idx;
    });
}

std::string format_other_folders(const std::vector<std::pair<std::string, int>>& others) {
    std::ostringstream ss;
    const size_t limit = std::min<size_t>(others.size(), 5);
    for (size_t i = 0; i < limit; ++i) {
        if (i > 0) ss << ", ";
        ss << others[i].first << "×" << others[i].second;
    }
    if (others.size() > limit) ss << ", +" << (others.size() - limit) << " more";
    return ss.str();
}

std::string build_summary(const PanLabelSession& session, const PanSuggestionLoadReport& rep) {
    std::ostringstream ss;
    const std::string hash = session.folder_hash.empty() ? "current folder" : session.folder_hash;
    if (rep.loaded > 0) {
        ss << "Loaded " << rep.loaded << " candidate suggestion" << (rep.loaded == 1 ? "" : "s")
           << " for " << hash;
    } else if (rep.skipped_other_folder > 0 && rep.skipped_outside_slice == 0 &&
               rep.duplicate_or_already_confirmed == 0) {
        ss << "0 suggestions matched folder " << hash << " (" << rep.skipped_other_folder
           << " rows belonged to other folders: " << format_other_folders(rep.other_folders) << ")";
        return ss.str();
    } else if (rep.skipped_outside_slice > 0) {
        ss << "0 suggestions fell inside loaded slice " << session.slice_start << "–"
           << session.slice_end << " for " << hash << " (" << rep.skipped_outside_slice
           << " matching outside slice)";
    } else if (rep.duplicate_or_already_confirmed > 0) {
        ss << "0 new suggestions (" << rep.duplicate_or_already_confirmed
           << " already marked or duplicate)";
    } else {
        ss << "No valid candidate spans found in file";
        if (rep.skipped_invalid > 0) ss << " (" << rep.skipped_invalid << " invalid rows)";
        return ss.str();
    }

    std::vector<std::string> notes;
    if (rep.skipped_other_folder > 0) {
        notes.push_back("skipped " + std::to_string(rep.skipped_other_folder) +
                        " for other folders: " + format_other_folders(rep.other_folders));
    }
    if (rep.skipped_outside_slice > 0) {
        notes.push_back(std::to_string(rep.skipped_outside_slice) + " outside slice");
    }
    if (rep.clamped_to_slice > 0) {
        notes.push_back(std::to_string(rep.clamped_to_slice) + " trimmed to slice");
    }
    if (rep.duplicate_or_already_confirmed > 0) {
        notes.push_back(std::to_string(rep.duplicate_or_already_confirmed) + " already marked/dup");
    }
    if (rep.skipped_invalid > 0) {
        notes.push_back(std::to_string(rep.skipped_invalid) + " invalid");
    }
    if (!notes.empty()) {
        ss << " (";
        for (size_t i = 0; i < notes.size(); ++i) {
            if (i > 0) ss << "; ";
            ss << notes[i];
        }
        ss << ")";
    }
    return ss.str();
}

}  // namespace

bool pan_labeler_load_suggestions(PanLabelSession& session, const std::string& path,
                                  std::string* error, PanSuggestionLoadReport* report) {
    PanSuggestionLoadReport local_rep;
    auto finish_err = [&](const std::string& msg) {
        local_rep.summary = msg;
        if (report) *report = local_rep;
        if (error) *error = msg;
        return false;
    };

    if (session.frames.empty()) {
        return finish_err("Load a frames folder first before loading candidate suggestions.");
    }
    std::string text = read_file(path);
    if (text.empty()) {
        return finish_err("Could not read suggestions file (missing or empty).");
    }
    strip_utf8_bom(text);

    std::vector<RawCandidate> raw_rows;
    const std::string lower = to_lower(path);
    if (lower.size() >= 4 && lower.substr(lower.size() - 4) == ".csv") {
        std::istringstream in(text);
        std::string line;
        if (!std::getline(in, line)) return finish_err("Suggestions CSV is empty.");
        if (!line.empty() && line.back() == '\r') line.pop_back();
        const auto header = split_csv_line(line);
        const int c_start =
            csv_col(header, {"start_idx", "start", "kept_first", "first_frame", "frame_start"});
        const int c_end =
            csv_col(header, {"end_idx", "end", "kept_last", "last_frame", "frame_end"});
        const int c_axis = csv_col(header, {"axis", "pan_axis", "direction_axis"});
        const int c_folder =
            csv_col(header, {"folder_hash", "folder", "episode_hash", "source_hash"});
        const int c_id = csv_col(header, {"cut_id", "id", "candidate_id"});
        const int c_kind = csv_col(header, {"kind"});
        if (c_start < 0 || c_end < 0) {
            return finish_err(
                "CSV needs start/end columns (e.g. kept_first & kept_last, or start_idx & end_idx).");
        }
        while (std::getline(in, line)) {
            if (!line.empty() && line.back() == '\r') line.pop_back();
            if (trim_ws(line).empty()) continue;
            const auto cells = split_csv_line(line);
            RawCandidate cand;
            if (c_folder >= 0 && c_folder < static_cast<int>(cells.size()))
                cand.folder_hash = normalize_folder_token(cells[static_cast<size_t>(c_folder)]);
            if (c_id >= 0 && c_id < static_cast<int>(cells.size()))
                cand.label = sanitize_label(cells[static_cast<size_t>(c_id)]);
            if (c_start < static_cast<int>(cells.size()) && c_end < static_cast<int>(cells.size())) {
                int s = -1;
                int e = -1;
                if (parse_strict_int(cells[static_cast<size_t>(c_start)], s) &&
                    parse_strict_int(cells[static_cast<size_t>(c_end)], e) && s >= 0 && e >= s) {
                    cand.start_idx = s;
                    cand.end_idx = e;
                    cand.valid = true;
                }
            }
            if (c_axis >= 0 && c_axis < static_cast<int>(cells.size()))
                cand.axis = axis_from_string(cells[static_cast<size_t>(c_axis)]);
            if (cand.axis.empty() && c_kind >= 0 && c_kind < static_cast<int>(cells.size()))
                cand.axis = axis_from_string(cells[static_cast<size_t>(c_kind)]);
            raw_rows.push_back(std::move(cand));
        }
    } else {
        JsonValue parsed;
        std::string parse_err;
        if (!rp::dashboard::json_util::json_parse(text, parsed, &parse_err)) {
            return finish_err(parse_err.empty() ? "Could not parse suggestions JSON." : parse_err);
        }
        if (looks_like_shift_dump(parsed)) {
            return finish_err(
                "File contains raw pairwise phase-correlation shifts [dx, dy, conf], not candidate "
                "pan spans. Choose eligibility.csv, development.json, review.json, or a candidates JSON.");
        }
        collect_json_candidates(parsed, {}, raw_rows);
    }

    const int n = static_cast<int>(session.frames.size());
    const int slice_start = session.slice_start;
    const int slice_end = slice_start + n - 1;
    const std::string want_hash = to_lower(session.folder_hash);
    std::map<std::string, int> other_counts;

    session.suggestions.clear();
    session.trimming_suggestion_idx.reset();

    for (const auto& cand : raw_rows) {
        ++local_rep.total_rows;
        if (!cand.valid) {
            ++local_rep.skipped_invalid;
            continue;
        }
        if (!cand.folder_hash.empty() && !want_hash.empty() && cand.folder_hash != want_hash) {
            ++local_rep.skipped_other_folder;
            ++other_counts[cand.folder_hash];
            continue;
        }
        if (cand.end_idx < slice_start || cand.start_idx > slice_end) {
            ++local_rep.skipped_outside_slice;
            continue;
        }
        int local_start = cand.start_idx - slice_start;
        int local_end = cand.end_idx - slice_start;
        if (local_start < 0 || local_end >= n) {
            local_start = std::max(0, local_start);
            local_end = std::min(n - 1, local_end);
            ++local_rep.clamped_to_slice;
        }
        const bool already_pan = std::any_of(session.pans.begin(), session.pans.end(),
                                             [&](const PanSpanMark& p) {
                                                 return p.confirmed && p.start_idx == local_start &&
                                                        p.end_idx == local_end;
                                             });
        const bool dup_sug = std::any_of(session.suggestions.begin(), session.suggestions.end(),
                                         [&](const PanSpanMark& s) {
                                             return s.start_idx == local_start &&
                                                    s.end_idx == local_end;
                                         });
        if (already_pan || dup_sug) {
            ++local_rep.duplicate_or_already_confirmed;
            continue;
        }
        PanSpanMark span;
        span.start_idx = local_start;
        span.end_idx = local_end;
        span.axis = cand.axis;
        span.confirmed = false;
        span.label = cand.label;
        session.suggestions.push_back(std::move(span));
        ++local_rep.loaded;
    }

    sort_spans(session.suggestions);
    for (const auto& kv : other_counts) local_rep.other_folders.push_back(kv);
    std::sort(local_rep.other_folders.begin(), local_rep.other_folders.end(),
              [](const auto& a, const auto& b) {
                  if (a.second != b.second) return a.second > b.second;
                  return a.first < b.first;
              });
    local_rep.summary = build_summary(session, local_rep);
    if (report) *report = local_rep;
    return true;
}

bool pan_labeler_accept_suggestion_with_axis(PanLabelSession& session, int index,
                                             const std::string& axis_override) {
    if (index < 0 || index >= static_cast<int>(session.suggestions.size())) return false;
    const auto span = session.suggestions[static_cast<size_t>(index)];
    session.pan_start = span.start_idx;
    session.pan_end = span.end_idx;
    session.trimming_suggestion_idx = index;
    const std::string axis =
        !axis_override.empty() ? axis_override : (span.axis.empty() ? "horizontal" : span.axis);
    if (!pan_labeler_commit_span(session, axis)) {
        session.trimming_suggestion_idx.reset();
        return false;
    }
    return true;
}

bool pan_labeler_accept_suggestion(PanLabelSession& session, int index) {
    return pan_labeler_accept_suggestion_with_axis(session, index, {});
}

bool pan_labeler_reject_suggestion(PanLabelSession& session, int index) {
    if (index < 0 || index >= static_cast<int>(session.suggestions.size())) return false;
    session.suggestions.erase(session.suggestions.begin() + index);
    if (session.trimming_suggestion_idx) {
        if (*session.trimming_suggestion_idx == index) session.trimming_suggestion_idx.reset();
        else if (*session.trimming_suggestion_idx > index) --(*session.trimming_suggestion_idx);
    }
    return true;
}

bool pan_labeler_trim_suggestion(PanLabelSession& session, int index) {
    if (index < 0 || index >= static_cast<int>(session.suggestions.size())) return false;
    session.pan_start = session.suggestions[static_cast<size_t>(index)].start_idx;
    session.pan_end = session.suggestions[static_cast<size_t>(index)].end_idx;
    session.trimming_suggestion_idx = index;
    return true;
}

}  // namespace rp::dashboard::stitch
