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
    assert(pan_labeler_reject_suggestion(session, 1));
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

}  // namespace

int main() {
    test_folder_hash_and_slice();
    test_frames_folder_hash();
    test_large_folder_lists_without_hashing();
    test_cut_toggle_and_sort();
    test_pan_span_axis_and_cross_cut();
    test_suggestions_and_anonymized_round_trip();
    std::cout << "pan_labeler_core_tests: ALL PASSED\n";
    return 0;
}
