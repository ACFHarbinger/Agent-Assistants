#include "screens/stitch/pan_labeler_model.hpp"

#include <cassert>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <iterator>
#include <string>
#include <vector>

using namespace rp::dashboard::stitch;
namespace fs = std::filesystem;

namespace {

void write_png(const fs::path& path, const std::string& payload) {
    std::ofstream out(path, std::ios::binary);
    out << payload;
}

fs::path make_fixture() {
    const fs::path root = fs::temp_directory_path() / "pan-labeler-core-fixture";
    fs::remove_all(root);
    const fs::path folder = root / "fixture-parent-should-not-leak" / "anon_aabbccdd";
    fs::create_directories(folder);
    for (int i = 0; i < 8; ++i) {
        char name[32];
        std::snprintf(name, sizeof(name), "s01_frame_%06d.png", i);
        write_png(folder / name, std::string("png-bytes-") + std::to_string(i));
    }
    return folder;
}

void test_folder_hash_and_slice() {
    assert(pan_labeler_folder_hash("anon_aabbccdd") == "aabbccdd");
    assert(pan_labeler_folder_hash("nohash").size() == 8);
    const auto folder = make_fixture();
    PanLabelSession session;
    std::string error;
    assert(pan_labeler_load_folder(session, folder.string(), 1, 6, &error));
    assert(session.folder_hash == "aabbccdd");
    assert(session.frames.size() == 6);
    assert(session.frames.front().kept_idx == 0);
    assert(session.frames.front().filename == "s01_frame_000001.png");
    assert(session.slice_start == 1 && session.slice_end == 6);
    assert(session.frames.front().sha256.empty());
    assert(pan_labeler_toggle_cut(session, 0));
    std::string hash_error;
    assert(pan_labeler_hash_export_frames(session, &hash_error));
    assert(!session.frames[0].sha256.empty());
    assert(!session.frames[1].sha256.empty());
    assert(session.frames[2].sha256.empty());
}

void test_frames_folder_hash() {
    assert(pan_labeler_folder_hash_from_path("/data/episode_512b5105/frames") == "512b5105");
    assert(pan_labeler_folder_hash_from_path("/data/anon_aabbccdd") == "aabbccdd");
    const fs::path root = fs::temp_directory_path() / "pan-labeler-frames-hash";
    fs::remove_all(root);
    const fs::path folder = root / "clip_512b5105" / "frames";
    fs::create_directories(folder);
    write_png(folder / "s01_frame_000000.png", "png-bytes-0");
    PanLabelSession session;
    assert(pan_labeler_load_folder(session, folder.string(), std::nullopt, std::nullopt, nullptr));
    assert(session.folder_hash == "512b5105");
    const std::string json = pan_labeler_to_json(session);
    assert(json.find("clip_512b5105") == std::string::npos);
    assert(json.find("frames") == std::string::npos);
}

void test_large_folder_lists_without_hashing() {
    const fs::path root = fs::temp_directory_path() / "pan-labeler-large-fixture";
    fs::remove_all(root);
    const fs::path folder = root / "anon_aabbccdd";
    fs::create_directories(folder);
    for (int i = 0; i < 2000; ++i) {
        char name[32];
        std::snprintf(name, sizeof(name), "s01_frame_%06d.png", i);
        write_png(folder / name, "x");
    }
    PanLabelSession session;
    assert(pan_labeler_load_folder(session, folder.string(), std::nullopt, std::nullopt, nullptr));
    assert(session.frames.size() == 2000);
    for (const auto& frame : session.frames) assert(frame.sha256.empty());
}

void test_cut_toggle_and_sort() {
    const auto folder = make_fixture();
    PanLabelSession session;
    assert(pan_labeler_load_folder(session, folder.string(), std::nullopt, std::nullopt, nullptr));
    assert(pan_labeler_toggle_cut(session, 4));
    assert(pan_labeler_toggle_cut(session, 1));
    assert(session.cuts.size() == 2);
    assert(session.cuts[0].after_idx == 1 && session.cuts[1].after_idx == 4);
    assert(pan_labeler_toggle_cut(session, 1));
    assert(session.cuts.size() == 1 && session.cuts[0].after_idx == 4);
}

void test_pan_span_axis_and_cross_cut() {
    const auto folder = make_fixture();
    PanLabelSession session;
    assert(pan_labeler_load_folder(session, folder.string(), std::nullopt, std::nullopt, nullptr));
    session.pan_start = 1;
    session.pan_end = 3;
    assert(pan_labeler_commit_span(session, "vertical"));
    assert(session.pans.size() == 1 && session.pans[0].axis == "vertical");
    assert(pan_labeler_edit_pan(session, 1, 3, 1, 4, "horizontal"));
    assert(session.pans.size() == 1);
    assert(session.pans[0].end_idx == 4 && session.pans[0].axis == "horizontal");
    assert(pan_labeler_toggle_cut(session, 2));
    session.pan_start = 1;
    session.pan_end = 4;
    assert(!pan_labeler_commit_span(session, "vertical"));
    assert(session.last_warning.find("crosses") != std::string::npos);
    assert(session.pans.size() == 1);
    assert(pan_labeler_remove_pan(session, 1, 4));
    assert(session.pans.empty());
}

void test_suggestions_and_anonymized_round_trip() {
    const auto folder = make_fixture();
    PanLabelSession session;
    assert(pan_labeler_load_folder(session, folder.string(), std::nullopt, std::nullopt, nullptr));
    const fs::path sug = folder.parent_path() / "candidates.json";
    {
        std::ofstream out(sug);
        out << R"({"ranges":[[12.5,1,4,1],[0,5,6,0]]})";
    }
    assert(pan_labeler_load_suggestions(session, sug.string(), nullptr));
    assert(session.suggestions.size() == 2);
    assert(!session.suggestions[0].confirmed);
    assert(session.suggestions[0].axis == "vertical");
    assert(pan_labeler_trim_suggestion(session, 0));
    assert(session.pan_start == 1 && session.pan_end == 4);
    session.pan_end = 3;
    assert(pan_labeler_commit_span(session, "vertical"));
    // Committing the trimmed suggestion 0 consumes it, leaving the remaining suggestion at index 0.
    assert(session.suggestions.size() == 1);
    assert(pan_labeler_reject_suggestion(session, 0));
    assert(pan_labeler_toggle_cut(session, 4));

    const fs::path csv = folder.parent_path() / "candidates.csv";
    {
        std::ofstream out(csv);
        out << "kept_first,kept_last,axis\n5,7,horizontal\n";
    }
    PanLabelSession csv_session = session;
    csv_session.pans.clear();
    csv_session.cuts.clear();
    assert(pan_labeler_load_suggestions(csv_session, csv.string(), nullptr));
    assert(csv_session.suggestions.size() == 1);
    assert(pan_labeler_accept_suggestion(csv_session, 0));
    assert(csv_session.pans.size() == 1 && csv_session.pans[0].axis == "horizontal");

    assert(pan_labeler_hash_export_frames(session, nullptr));
    const std::string json = pan_labeler_to_json(session);
    const std::vector<std::string> forbidden = {
        folder.string(),
        folder.parent_path().string(),
        "fixture-parent-should-not-leak",
        "anon_aabbccdd",
        folder.parent_path().parent_path().string(),
    };
    assert(!pan_labeler_json_leaks_identity(json, forbidden));
    assert(json.find("aabbccdd") != std::string::npos);
    assert(json.find("s01_frame_000004.png") != std::string::npos);
    assert(json.find("s01_frame_000005.png") != std::string::npos);

    const fs::path out_path = folder.parent_path() / "aabbccdd.json";
    assert(pan_labeler_save_json(session, out_path.string(), nullptr));
    std::ifstream in(out_path);
    std::string saved((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
    assert(!pan_labeler_json_leaks_identity(saved, forbidden));

    PanLabelSession loaded;
    assert(pan_labeler_load_folder(loaded, folder.string(), std::nullopt, std::nullopt, nullptr));
    assert(pan_labeler_load_json(loaded, out_path.string(), nullptr));
    assert(loaded.cuts.size() == 1 && loaded.cuts[0].after_idx == 4);
    assert(loaded.pans.size() == 1 && loaded.pans[0].axis == "vertical");
    assert(loaded.pans[0].start_idx == 1 && loaded.pans[0].end_idx == 3);
}

void test_multifolder_suggestions_and_diagnostics() {
    // Loading suggestions before any folder is loaded fails clearly instead of clamping to 0.
    {
        PanLabelSession empty_session;
        std::string err;
        PanSuggestionLoadReport rep;
        assert(!pan_labeler_load_suggestions(empty_session, "/nonexistent/sug.csv", &err, &rep));
        assert(err.find("Load a frames folder first") != std::string::npos);
    }

    const fs::path root = fs::temp_directory_path() / "pan-labeler-multifolder-fixture";
    fs::remove_all(root);
    const fs::path folder = root / "episode_512b5105" / "frames";
    fs::create_directories(folder);
    for (int i = 0; i < 40; ++i) {
        char name[32];
        std::snprintf(name, sizeof(name), "s01_frame_%06d.png", i);
        write_png(folder / name, std::string("bytes-") + std::to_string(i));
    }

    // Real eligibility.csv schema with CRLF, empty kind, multiple folder_hash values, and out-of-slice rows.
    const fs::path elig = root / "eligibility.csv";
    {
        std::ofstream out(elig, std::ios::binary);
        out << "\xEF\xBB\xBF"
            << "cut_id,pool_id,suggested_split,split,show_group,studio_group,kind,tier,authorized,never_tuned,sha256,folder_hash,kept_first,kept_last,frame_sha256\r\n"
            << "w4_aaa111,pool_01,dev,,,,,,,,,512b5105,2,6,deadbeef\r\n"
            << "w4_bbb222,pool_01,dev,,,,,,,,,512b5105,12,18,deadbeef\r\n"
            << "w4_ccc333,pool_01,dev,,,,,,,,,512b5105,200,220,deadbeef\r\n"
            << "w4_ddd444,pool_02,dev,,,,,,,,,ca45610c,3,8,deadbeef\r\n"
            << "w4_eee555,pool_03,holdout,,,,,,,,,ff1e9768,5,10,deadbeef\r\n"
            << "w4_blank,pool_01,dev,,,,,,,,,512b5105,,,\r\n";
    }

    PanLabelSession session;
    assert(pan_labeler_load_folder(session, folder.string(), 10, 30, nullptr));
    assert(session.folder_hash == "512b5105");
    std::string err;
    PanSuggestionLoadReport rep;
    assert(pan_labeler_load_suggestions(session, elig.string(), &err, &rep));
    // Row 2..6 is before slice 10..30 (outside), row 200..220 is after slice (outside),
    // row 12..18 maps to local 2..8, two rows belong to other folders, one row has blank bounds.
    assert(rep.loaded == 1);
    assert(rep.skipped_other_folder == 2);
    assert(rep.skipped_outside_slice == 2);
    assert(rep.skipped_invalid == 1);
    assert(session.suggestions.size() == 1);
    assert(session.suggestions[0].start_idx == 2 && session.suggestions[0].end_idx == 8);
    assert(session.suggestions[0].label == "w4_bbb222");
    assert(rep.summary.find("512b5105") != std::string::npos);
    assert(rep.summary.find("ca45610c") != std::string::npos);

    // Trim then commit removes the trimmed suggestion cleanly.
    assert(pan_labeler_trim_suggestion(session, 0));
    session.pan_end = 7;
    assert(pan_labeler_commit_span(session, "vertical"));
    assert(session.suggestions.empty());
    assert(session.pans.size() == 1 && session.pans[0].axis == "vertical");
    assert(session.pans[0].start_idx == 2 && session.pans[0].end_idx == 7);

    // Export must never leak cut_id or raw folder names.
    assert(pan_labeler_hash_export_frames(session, nullptr));
    const std::string exported = pan_labeler_to_json(session);
    assert(exported.find("w4_bbb222") == std::string::npos);
    assert(exported.find("episode_512b5105") == std::string::npos);

    // Non-matching folder_hash reports 0 matched with the available folder hashes listed.
    PanLabelSession other_folder = session;
    other_folder.folder_hash = "99999999";
    other_folder.pans.clear();
    PanSuggestionLoadReport rep0;
    assert(pan_labeler_load_suggestions(other_folder, elig.string(), &err, &rep0));
    assert(rep0.loaded == 0);
    assert(rep0.skipped_other_folder == 5);
    assert(rep0.summary.find("0 suggestions matched folder 99999999") != std::string::npos);
    assert(rep0.summary.find("512b5105") != std::string::npos);

    // Multi-folder JSON array (development.json schema) filters by folder and supports explicit axis accept.
    const fs::path dev_json = root / "development.json";
    {
        std::ofstream out(dev_json);
        out << R"([
            {"cut_id":"w4_f7c4","folder":"512b5105","start":11,"end":15},
            {"cut_id":"w4_other","folder":"ca45610c","start":12,"end":16}
        ])";
    }
    PanLabelSession json_session;
    assert(pan_labeler_load_folder(json_session, folder.string(), 10, 30, nullptr));
    PanSuggestionLoadReport rep_json;
    assert(pan_labeler_load_suggestions(json_session, dev_json.string(), &err, &rep_json));
    assert(rep_json.loaded == 1 && rep_json.skipped_other_folder == 1);
    assert(json_session.suggestions[0].start_idx == 1 && json_session.suggestions[0].end_idx == 5);
    assert(pan_labeler_accept_suggestion_with_axis(json_session, 0, "vertical"));
    assert(json_session.suggestions.empty());
    assert(json_session.pans.size() == 1 && json_session.pans[0].axis == "vertical");

    // Raw phase-correlation shift dump (512b5105-0.json) is rejected with a clear message.
    const fs::path shifts_json = root / "512b5105-0.json";
    {
        std::ofstream out(shifts_json);
        out << R"([[120.0, 67.5, 0.0], [-0.36, 0.11, 0.10], [0.03, 0.29, 0.69]])";
    }
    std::string shift_err;
    assert(!pan_labeler_load_suggestions(json_session, shifts_json.string(), &shift_err, nullptr));
    assert(shift_err.find("phase-correlation") != std::string::npos);
}

}  // namespace

int main() {
    test_folder_hash_and_slice();
    test_frames_folder_hash();
    test_large_folder_lists_without_hashing();
    test_cut_toggle_and_sort();
    test_pan_span_axis_and_cross_cut();
    test_suggestions_and_anonymized_round_trip();
    test_multifolder_suggestions_and_diagnostics();
    std::cout << "pan_labeler_core_tests: ALL PASSED\n";
    return 0;
}
