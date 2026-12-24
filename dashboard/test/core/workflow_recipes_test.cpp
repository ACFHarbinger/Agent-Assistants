#include "core/workflow_recipes.hpp"

#include <cassert>
#include <filesystem>
#include <iostream>
#include <string>

using rp::dashboard::WorkflowRecipeStore;
using rp::dashboard::json_util::JsonObject;
using rp::dashboard::json_util::JsonValue;

int main() {
    namespace fs = std::filesystem;
    const fs::path tmp_dir = fs::temp_directory_path() / "rp_workflow_recipes_test";
    fs::remove_all(tmp_dir);
    fs::create_directories(tmp_dir);
    const fs::path file_path = tmp_dir / "recipes.json";

    WorkflowRecipeStore store(file_path.string());
    std::string err;

    // Save with volatile fields; verify settings-only sanitization.
    JsonObject raw;
    raw["mode"] = "panorama";
    raw["pan_engine"] = "asp";
    raw["spacing"] = 8;
    raw["inputs"] = "/tmp/frame1.png";
    raw["source"] = "/tmp/video.mp4";
    raw["manifest_json"] = "{}";
    raw["out_dir"] = "/tmp/out";
    raw["job_id"] = "j-123";
    raw["run_id"] = "r-456";
    assert(store.save("stitch", "Pan Default", JsonValue(raw), &err));
    assert(!store.save("", "bad", JsonValue(raw), &err));
    assert(!store.save("stitch", "   ", JsonValue(raw), &err));

    auto loaded = store.load("stitch", "Pan Default");
    assert(loaded.has_value());
    assert(loaded->settings.find("mode")->as_string() == "panorama");
    assert(loaded->settings.find("pan_engine")->as_string() == "asp");
    assert(loaded->settings.find("inputs") == nullptr);
    assert(loaded->settings.find("source") == nullptr);
    assert(loaded->settings.find("manifest_json") == nullptr);
    assert(loaded->settings.find("out_dir") == nullptr);
    assert(loaded->settings.find("job_id") == nullptr);
    assert(loaded->settings.find("run_id") == nullptr);

    // Save across Extract and Deduplicator.
    JsonObject ext;
    ext["fps"] = 2.0;
    ext["dedupe"] = true;
    ext["cuts_ms"] = "0-500";
    assert(store.save("extract", "Fast 2fps", JsonValue(ext), &err));
    JsonObject dedup;
    dedup["threshold"] = 0.92;
    assert(store.save("deduplicator", "Strict", JsonValue(dedup), &err));

    // Rename & collision rejection.
    assert(store.rename("stitch", "Pan Default", "ASP Pan", &err));
    assert(!store.load("stitch", "Pan Default").has_value());
    assert(store.load("stitch", "ASP Pan").has_value());
    assert(!store.rename("extract", "Fast 2fps", "Fast 2fps", &err) == false);
    assert(store.save("stitch", "Second", JsonValue(raw), &err));
    assert(!store.rename("stitch", "Second", "ASP Pan", &err));

    // Reload from disk verifies persistence.
    WorkflowRecipeStore reloaded(file_path.string());
    assert(reloaded.load_from_disk(&err));
    assert(reloaded.list().size() == 4);
    assert(reloaded.list("stitch").size() == 2);
    assert(reloaded.load("extract", "Fast 2fps")->settings.find("cuts_ms") == nullptr);

    // Delete & persist.
    assert(reloaded.remove("stitch", "Second", &err));
    assert(!reloaded.remove("stitch", "Missing", &err));
    WorkflowRecipeStore after_delete(file_path.string());
    assert(after_delete.load_from_disk(&err));
    assert(after_delete.list("stitch").size() == 1);

    fs::remove_all(tmp_dir);
    std::cout << "workflow_recipes_test: ALL PASSED\n";
    return 0;
}
