#include "pan_labeler_model.hpp"

#include "core/local_account.hpp"

#include <algorithm>
#include <cctype>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <utility>

namespace rp::dashboard::stitch {
namespace {

namespace fs = std::filesystem;
using rp::dashboard::json_util::JsonArray;
using rp::dashboard::json_util::JsonObject;
using rp::dashboard::json_util::JsonValue;

std::string to_lower(std::string s) {
    for (char& c : s) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return s;
}

bool is_hex8(const std::string& s) {
    if (s.size() != 8) return false;
    for (unsigned char c : s)
        if (!std::isxdigit(c)) return false;
    return true;
}

std::string basename_of(const std::string& path) {
    std::string norm = path;
    for (char& c : norm) {
        if (c == '\\') c = '/';
    }
    while (!norm.empty() && norm.back() == '/') norm.pop_back();
    const auto pos = norm.find_last_of('/');
    return pos == std::string::npos ? norm : norm.substr(pos + 1);
}

std::string read_file(const std::string& path) {
    std::ifstream in(path, std::ios::binary);
    if (!in) return {};
    std::ostringstream ss;
    ss << in.rdbuf();
    return ss.str();
}

bool write_file(const std::string& path, const std::string& text) {
    fs::path p(path);
    if (p.has_parent_path()) fs::create_directories(p.parent_path());
    std::ofstream out(path, std::ios::binary | std::ios::trunc);
    if (!out) return false;
    out << text;
    return static_cast<bool>(out);
}

void sort_cuts(PanLabelSession& session) {
    std::sort(session.cuts.begin(), session.cuts.end(),
              [](const PanCutMark& a, const PanCutMark& b) { return a.after_idx < b.after_idx; });
}

void sort_pans(std::vector<PanSpanMark>& pans) {
    std::sort(pans.begin(), pans.end(), [](const PanSpanMark& a, const PanSpanMark& b) {
        if (a.start_idx != b.start_idx) return a.start_idx < b.start_idx;
        return a.end_idx < b.end_idx;
    });
}

std::string axis_from_value(const JsonValue& v) {
    if (v.is_string()) {
        const std::string a = to_lower(v.as_string());
        if (a == "v" || a == "vertical" || a == "1") return "vertical";
        if (a == "h" || a == "horizontal" || a == "0") return "horizontal";
        return {};
    }
    if (v.is_int()) return v.as_int() == 1 ? "vertical" : (v.as_int() == 0 ? "horizontal" : "");
    return {};
}

bool span_from_json(const JsonValue& v, PanSpanMark& out) {
    out = PanSpanMark{};
    out.confirmed = false;
    if (v.is_array()) {
        const auto* arr = v.as_array();
        if (!arr || arr->size() < 2) return false;
        const bool wave4 = arr->size() >= 4;
        out.start_idx = static_cast<int>((*arr)[wave4 ? 1 : 0].as_int());
        out.end_idx = static_cast<int>((*arr)[wave4 ? 2 : 1].as_int());
        if (arr->size() >= 3) out.axis = axis_from_value((*arr)[wave4 ? 3 : 2]);
        return out.end_idx >= out.start_idx;
    }
    if (!v.is_object()) return false;
    const auto geti = [&](const char* a, const char* b, int fallback) {
        if (const auto* x = v.find(a)) return static_cast<int>(x->as_int(fallback));
        if (b) {
            if (const auto* y = v.find(b)) return static_cast<int>(y->as_int(fallback));
        }
        return fallback;
    };
    out.start_idx = geti("start_idx", "start", geti("kept_first", nullptr, -1));
    out.end_idx = geti("end_idx", "end", geti("kept_last", nullptr, -1));
    if (const auto* ax = v.find("axis")) out.axis = axis_from_value(*ax);
    return out.start_idx >= 0 && out.end_idx >= out.start_idx;
}

void collect_spans(const JsonValue& v, std::vector<PanSpanMark>& out) {
    if (v.is_array()) {
        const auto* arr = v.as_array();
        if (!arr) return;
        for (const auto& item : *arr) {
            PanSpanMark span;
            if (span_from_json(item, span)) out.push_back(span);
        }
        return;
    }
    if (!v.is_object()) return;
    for (const char* key : {"pans", "candidates", "ranges", "groups", "suggestions"}) {
        if (const auto* child = v.find(key)) collect_spans(*child, out);
    }
}

std::vector<std::string> split_csv_line(const std::string& line) {
    std::vector<std::string> cells;
    std::string cur;
    bool quoted = false;
    for (size_t i = 0; i < line.size(); ++i) {
        const char c = line[i];
        if (c == '"') { quoted = !quoted; continue; }
        if (c == ',' && !quoted) { cells.push_back(cur); cur.clear(); continue; }
        cur.push_back(c);
    }
    cells.push_back(cur);
    return cells;
}

int csv_col(const std::vector<std::string>& header, std::initializer_list<const char*> names) {
    for (size_t i = 0; i < header.size(); ++i) {
        const std::string h = to_lower(header[i]);
        for (const char* n : names)
            if (h == n) return static_cast<int>(i);
    }
    return -1;
}

}  // namespace

std::string pan_labeler_folder_hash(const std::string& folder_name) {
    const std::string name = basename_of(folder_name);
    if (name.size() >= 8) {
        const std::string tail = to_lower(name.substr(name.size() - 8));
        if (is_hex8(tail)) return tail;
    }
    return rp::dashboard::sha256_hex(name).substr(0, 8);
}

std::string pan_labeler_folder_hash_from_path(const std::string& folder) {
    const std::string name = basename_of(folder);
    if (to_lower(name) == "frames") {
        std::string norm = folder;
        for (char& c : norm) {
            if (c == '\\') c = '/';
        }
        while (!norm.empty() && norm.back() == '/') norm.pop_back();
        const auto pos = norm.find_last_of('/');
        if (pos != std::string::npos && pos > 0) {
            return pan_labeler_folder_hash(basename_of(norm.substr(0, pos)));
        }
    }
    return pan_labeler_folder_hash(name);
}

std::string pan_labeler_sha256_file(const std::string& path) {
    const std::string bytes = read_file(path);
    if (bytes.empty() && !fs::exists(path)) return {};
    return rp::dashboard::sha256_hex(bytes);
}

std::string pan_labeler_default_dir() {
    const char* home = std::getenv("HOME");
    const std::string root = home && home[0] ? home : ".";
    return root + "/RoguePlay-Data/agent-scratch/asp04-labels";
}

std::string pan_labeler_default_path(const std::string& folder_hash) {
    return pan_labeler_default_dir() + "/" + folder_hash + ".json";
}

bool pan_labeler_load_folder(PanLabelSession& session, const std::string& folder,
                             std::optional<int> start_idx, std::optional<int> end_idx,
                             std::string* error) {
    std::error_code ec;
    if (!fs::is_directory(folder, ec)) {
        if (error) *error = "folder is not a directory";
        return false;
    }
    std::vector<fs::path> pngs;
    for (const auto& entry : fs::directory_iterator(folder, ec)) {
        if (entry.is_regular_file() && to_lower(entry.path().extension().string()) == ".png")
            pngs.push_back(entry.path());
    }
    std::sort(pngs.begin(), pngs.end());
    if (pngs.empty()) {
        if (error) *error = "no top-level PNG frames";
        return false;
    }
    int start = start_idx.value_or(0);
    int end = end_idx.value_or(static_cast<int>(pngs.size()) - 1);
    if (start < 0) start = 0;
    if (end >= static_cast<int>(pngs.size())) end = static_cast<int>(pngs.size()) - 1;
    if (end < start) {
        if (error) *error = "slice end is before start";
        return false;
    }
    session = PanLabelSession{};
    session.folder_hash = pan_labeler_folder_hash_from_path(folder);
    session.slice_start = start;
    session.slice_end = end;
    for (int i = start; i <= end; ++i) {
        PanLabelFrame frame;
        frame.kept_idx = i - start;
        frame.filename = pngs[static_cast<size_t>(i)].filename().string();
        frame.path = pngs[static_cast<size_t>(i)].string();
        session.frames.push_back(std::move(frame));
    }
    return true;
}

std::vector<int> pan_labeler_export_frame_indices(const PanLabelSession& session) {
    std::vector<int> idx;
    const int n = static_cast<int>(session.frames.size());
    auto add = [&](int i) {
        if (i >= 0 && i < n) idx.push_back(i);
    };
    for (const auto& cut : session.cuts) {
        add(cut.after_idx);
        add(cut.after_idx + 1);
    }
    for (const auto& pan : session.pans) {
        if (!pan.confirmed) continue;
        for (int i = pan.start_idx; i <= pan.end_idx; ++i) add(i);
    }
    std::sort(idx.begin(), idx.end());
    idx.erase(std::unique(idx.begin(), idx.end()), idx.end());
    return idx;
}

bool pan_labeler_hash_export_frames(PanLabelSession& session, std::string* error,
                                    bool (*progress)(int done, int total, void* user),
                                    void* user) {
    const auto indices = pan_labeler_export_frame_indices(session);
    const int total = static_cast<int>(indices.size());
    int done = 0;
    if (progress && !progress(done, total, user)) {
        if (error) *error = "hash cancelled";
        return false;
    }
    for (int i : indices) {
        auto& frame = session.frames[static_cast<size_t>(i)];
        if (frame.sha256.empty()) {
            frame.sha256 = pan_labeler_sha256_file(frame.path);
            if (frame.sha256.empty()) {
                if (error) *error = "could not hash a marked frame";
                return false;
            }
        }
        ++done;
        if (progress && !progress(done, total, user)) {
            if (error) *error = "hash cancelled";
            return false;
        }
    }
    return true;
}

bool pan_labeler_toggle_cut(PanLabelSession& session, int after_idx) {
    if (after_idx < 0 || after_idx + 1 >= static_cast<int>(session.frames.size())) return false;
    auto it = std::find_if(session.cuts.begin(), session.cuts.end(),
                           [&](const PanCutMark& c) { return c.after_idx == after_idx; });
    if (it != session.cuts.end()) session.cuts.erase(it);
    else session.cuts.push_back(PanCutMark{after_idx});
    sort_cuts(session);
    session.last_warning.clear();
    return true;
}

bool pan_labeler_span_crosses_cut(const PanLabelSession& session, int start_idx, int end_idx) {
    if (end_idx < start_idx) std::swap(start_idx, end_idx);
    for (const auto& cut : session.cuts) {
        if (cut.after_idx >= start_idx && cut.after_idx < end_idx) return true;
    }
    return false;
}

bool pan_labeler_commit_span(PanLabelSession& session, const std::string& axis) {
    session.last_warning.clear();
    if (!session.pan_start || !session.pan_end) {
        session.last_warning = "set pan start and end first";
        return false;
    }
    int start = *session.pan_start;
    int end = *session.pan_end;
    if (end < start) std::swap(start, end);
    const int n = static_cast<int>(session.frames.size());
    if (start < 0 || end >= n) {
        session.last_warning = "pan span is outside the loaded slice";
        return false;
    }
    if (axis != "vertical" && axis != "horizontal") {
        session.last_warning = "axis must be vertical or horizontal";
        return false;
    }
    if (pan_labeler_span_crosses_cut(session, start, end)) {
        session.last_warning = "pan span crosses a marked cut";
        return false;
    }
    session.pans.erase(std::remove_if(session.pans.begin(), session.pans.end(),
                                      [&](const PanSpanMark& p) {
                                          return p.start_idx == start && p.end_idx == end;
                                      }),
                       session.pans.end());
    session.pans.push_back(PanSpanMark{start, end, axis, true});
    sort_pans(session.pans);
    return true;
}

bool pan_labeler_remove_cut(PanLabelSession& session, int after_idx) {
    const auto before = session.cuts.size();
    session.cuts.erase(std::remove_if(session.cuts.begin(), session.cuts.end(),
                                      [&](const PanCutMark& c) { return c.after_idx == after_idx; }),
                       session.cuts.end());
    return session.cuts.size() != before;
}

bool pan_labeler_remove_pan(PanLabelSession& session, int start_idx, int end_idx) {
    const auto before = session.pans.size();
    session.pans.erase(std::remove_if(session.pans.begin(), session.pans.end(),
                                      [&](const PanSpanMark& p) {
                                          return p.start_idx == start_idx && p.end_idx == end_idx;
                                      }),
                       session.pans.end());
    return session.pans.size() != before;
}

bool pan_labeler_edit_pan(PanLabelSession& session, int old_start, int old_end, int new_start,
                          int new_end, const std::string& axis) {
    if (!pan_labeler_remove_pan(session, old_start, old_end)) return false;
    session.pan_start = new_start;
    session.pan_end = new_end;
    if (!pan_labeler_commit_span(session, axis)) {
        session.pans.push_back(PanSpanMark{old_start, old_end, axis, true});
        sort_pans(session.pans);
        return false;
    }
    return true;
}

bool pan_labeler_load_suggestions(PanLabelSession& session, const std::string& path,
                                  std::string* error) {
    const std::string text = read_file(path);
    if (text.empty()) {
        if (error) *error = "could not read suggestions file";
        return false;
    }
    std::vector<PanSpanMark> found;
    const std::string lower = to_lower(path);
    if (lower.size() >= 4 && lower.substr(lower.size() - 4) == ".csv") {
        std::istringstream in(text);
        std::string line;
        if (!std::getline(in, line)) {
            if (error) *error = "empty CSV";
            return false;
        }
        if (!line.empty() && line.back() == '\r') line.pop_back();
        const auto header = split_csv_line(line);
        const int c_start = csv_col(header, {"start_idx", "start", "kept_first"});
        const int c_end = csv_col(header, {"end_idx", "end", "kept_last"});
        const int c_axis = csv_col(header, {"axis"});
        if (c_start < 0 || c_end < 0) {
            if (error) *error = "CSV needs start/end columns";
            return false;
        }
        while (std::getline(in, line)) {
            if (!line.empty() && line.back() == '\r') line.pop_back();
            if (line.empty()) continue;
            const auto cells = split_csv_line(line);
            if (c_start >= static_cast<int>(cells.size()) || c_end >= static_cast<int>(cells.size()))
                continue;
            PanSpanMark span;
            span.start_idx = std::atoi(cells[static_cast<size_t>(c_start)].c_str());
            span.end_idx = std::atoi(cells[static_cast<size_t>(c_end)].c_str());
            if (c_axis >= 0 && c_axis < static_cast<int>(cells.size()))
                span.axis = axis_from_value(JsonValue(cells[static_cast<size_t>(c_axis)]));
            span.confirmed = false;
            if (span.end_idx >= span.start_idx) found.push_back(span);
        }
    } else {
        JsonValue parsed;
        if (!rp::dashboard::json_util::json_parse(text, parsed, error)) return false;
        collect_spans(parsed, found);
    }
    const int offset = session.slice_start;
    session.suggestions.clear();
    for (auto span : found) {
        span.start_idx -= offset;
        span.end_idx -= offset;
        span.confirmed = false;
        if (span.start_idx < 0) span.start_idx = 0;
        if (span.end_idx >= static_cast<int>(session.frames.size()))
            span.end_idx = static_cast<int>(session.frames.size()) - 1;
        if (span.end_idx >= span.start_idx) session.suggestions.push_back(span);
    }
    sort_pans(session.suggestions);
    return true;
}

bool pan_labeler_accept_suggestion(PanLabelSession& session, int index) {
    if (index < 0 || index >= static_cast<int>(session.suggestions.size())) return false;
    const auto span = session.suggestions[static_cast<size_t>(index)];
    session.pan_start = span.start_idx;
    session.pan_end = span.end_idx;
    const std::string axis = span.axis.empty() ? "horizontal" : span.axis;
    if (!pan_labeler_commit_span(session, axis)) return false;
    session.suggestions.erase(session.suggestions.begin() + index);
    return true;
}

bool pan_labeler_reject_suggestion(PanLabelSession& session, int index) {
    if (index < 0 || index >= static_cast<int>(session.suggestions.size())) return false;
    session.suggestions.erase(session.suggestions.begin() + index);
    return true;
}

bool pan_labeler_trim_suggestion(PanLabelSession& session, int index) {
    if (index < 0 || index >= static_cast<int>(session.suggestions.size())) return false;
    session.pan_start = session.suggestions[static_cast<size_t>(index)].start_idx;
    session.pan_end = session.suggestions[static_cast<size_t>(index)].end_idx;
    return true;
}

std::string pan_labeler_to_json(const PanLabelSession& session) {
    JsonObject root;
    root["schema_version"] = JsonValue(1);
    root["folder_hash"] = JsonValue(session.folder_hash);
    JsonArray range;
    range.emplace_back(session.slice_start);
    range.emplace_back(session.slice_end);
    root["frame_range"] = JsonValue(std::move(range));

    JsonArray cuts;
    for (const auto& cut : session.cuts) {
        JsonObject row;
        row["after_idx"] = JsonValue(cut.after_idx);
        const auto& before = session.frames[static_cast<size_t>(cut.after_idx)];
        const auto& after = session.frames[static_cast<size_t>(cut.after_idx + 1)];
        row["before_filename"] = JsonValue(before.filename);
        row["after_filename"] = JsonValue(after.filename);
        row["before_sha256"] = JsonValue(before.sha256);
        row["after_sha256"] = JsonValue(after.sha256);
        cuts.emplace_back(std::move(row));
    }
    root["cuts"] = JsonValue(std::move(cuts));

    JsonArray pans;
    for (const auto& pan : session.pans) {
        if (!pan.confirmed) continue;
        JsonObject row;
        row["start_idx"] = JsonValue(pan.start_idx);
        row["end_idx"] = JsonValue(pan.end_idx);
        row["axis"] = JsonValue(pan.axis);
        JsonArray hashes;
        for (int i = pan.start_idx; i <= pan.end_idx; ++i) {
            hashes.emplace_back(session.frames[static_cast<size_t>(i)].sha256);
        }
        row["frame_sha256"] = JsonValue(std::move(hashes));
        pans.emplace_back(std::move(row));
    }
    root["pans"] = JsonValue(std::move(pans));
    return rp::dashboard::json_util::json_stringify(JsonValue(std::move(root)), true);
}

bool pan_labeler_from_json(PanLabelSession& session, const std::string& json_text,
                           std::string* error) {
    JsonValue parsed;
    if (!rp::dashboard::json_util::json_parse(json_text, parsed, error)) return false;
    if (!parsed.is_object()) {
        if (error) *error = "label JSON must be an object";
        return false;
    }
    if (const auto* h = parsed.find("folder_hash")) session.folder_hash = h->as_string();
    if (const auto* r = parsed.find("frame_range")) {
        if (const auto* arr = r->as_array(); arr && arr->size() >= 2) {
            session.slice_start = static_cast<int>((*arr)[0].as_int());
            session.slice_end = static_cast<int>((*arr)[1].as_int());
        }
    }
    session.cuts.clear();
    if (const auto* cuts = parsed.find("cuts")) {
        if (const auto* arr = cuts->as_array()) {
            for (const auto& item : *arr) {
                if (const auto* idx = item.find("after_idx"))
                    session.cuts.push_back(PanCutMark{static_cast<int>(idx->as_int())});
            }
        }
    }
    sort_cuts(session);
    session.pans.clear();
    if (const auto* pans = parsed.find("pans")) {
        if (const auto* arr = pans->as_array()) {
            for (const auto& item : *arr) {
                PanSpanMark span;
                if (!span_from_json(item, span)) continue;
                span.confirmed = true;
                session.pans.push_back(span);
            }
        }
    }
    sort_pans(session.pans);
    return true;
}

bool pan_labeler_save_json(PanLabelSession& session, const std::string& path,
                           std::string* error) {
    if (session.frames.empty()) {
        if (error) *error = "no frames loaded";
        return false;
    }
    for (const auto& cut : session.cuts) {
        if (cut.after_idx < 0 || cut.after_idx + 1 >= static_cast<int>(session.frames.size())) {
            if (error) *error = "cut index is outside the loaded slice";
            return false;
        }
    }
    if (!pan_labeler_hash_export_frames(session, error)) return false;
    if (!write_file(path, pan_labeler_to_json(session))) {
        if (error) *error = "could not write label JSON";
        return false;
    }
    return true;
}

bool pan_labeler_load_json(PanLabelSession& session, const std::string& path, std::string* error) {
    const std::string text = read_file(path);
    if (text.empty()) {
        if (error) *error = "could not read label JSON";
        return false;
    }
    return pan_labeler_from_json(session, text, error);
}

bool pan_labeler_json_leaks_identity(const std::string& json_text,
                                     const std::vector<std::string>& forbidden) {
    for (const auto& token : forbidden) {
        if (!token.empty() && json_text.find(token) != std::string::npos) return true;
    }
    return json_text.find('/') != std::string::npos || json_text.find('\\') != std::string::npos;
}

}  // namespace rp::dashboard::stitch
