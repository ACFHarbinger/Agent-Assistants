#include "core/workflow_recipes.hpp"

#include <algorithm>
#include <cctype>
#include <filesystem>
#include <fstream>
#include <set>
#include <sstream>

namespace rp::dashboard {

namespace {

namespace fs = std::filesystem;

constexpr int kSchemaVersion = 1;

std::string trim(const std::string& raw) {
    size_t b = 0;
    while (b < raw.size() && std::isspace(static_cast<unsigned char>(raw[b]))) ++b;
    size_t e = raw.size();
    while (e > b && std::isspace(static_cast<unsigned char>(raw[e - 1]))) --e;
    return raw.substr(b, e - b);
}

std::string to_lower(std::string s) {
    for (char& c : s) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return s;
}

bool is_volatile_key(const std::string& key_lower) {
    static const std::set<std::string> kVolatileKeys = {
        "inputs", "input_paths", "source", "source_path", "sources",
        "folder", "folder_path", "against", "extra_folders", "compare_folders",
        "out_dir", "output_dir", "output_path", "paths", "path",
        "manifest", "manifest_json", "manifest_path",
        "job_id", "run_id", "session_id", "dataset_id", "stem",
        "active_job_id", "last_extract_job_id", "last_export_job_id",
        "cuts_ms", "range", "range_start_ms", "range_end_ms",
    };
    return kVolatileKeys.count(key_lower) > 0;
}

std::string norm_screen(const std::string& raw) {
    return to_lower(trim(raw));
}

bool valid_key(const std::string& screen, const std::string& name, std::string* error) {
    if (screen.empty()) {
        if (error) *error = "Recipe screen cannot be empty.";
        return false;
    }
    if (name.empty()) {
        if (error) *error = "Recipe name cannot be empty.";
        return false;
    }
    return true;
}

}  // namespace

json_util::JsonValue sanitize_recipe_settings(const std::string& /*screen*/,
                                              const json_util::JsonValue& raw) {
    json_util::JsonObject clean;
    if (const auto* obj = raw.as_object()) {
        for (const auto& [k, v] : *obj) {
            if (is_volatile_key(to_lower(k))) continue;
            clean.emplace(k, v);
        }
    }
    return json_util::JsonValue(std::move(clean));
}

WorkflowRecipeStore::WorkflowRecipeStore(std::string file_path)
    : file_path_(std::move(file_path)) {}

bool WorkflowRecipeStore::load_from_disk(std::string* error) {
    if (file_path_.empty()) {
        if (error) *error = "Recipe store file path is not configured.";
        return false;
    }
    std::error_code ec;
    if (!fs::exists(file_path_, ec)) {
        recipes_.clear();
        return true;
    }
    std::ifstream in(file_path_, std::ios::binary);
    if (!in) {
        if (error) *error = "Cannot open workflow recipes file for reading.";
        return false;
    }
    std::ostringstream buf;
    buf << in.rdbuf();
    json_util::JsonValue root;
    std::string parse_err;
    if (!json_util::json_parse(buf.str(), root, &parse_err) || !root.is_object()) {
        if (error) *error = "Invalid workflow recipes JSON: " + parse_err;
        return false;
    }
    const auto* arr = root.find("recipes");
    if (!arr || !arr->is_array()) {
        if (error) *error = "Workflow recipes file missing 'recipes' array.";
        return false;
    }
    std::vector<WorkflowRecipe> loaded;
    std::set<std::pair<std::string, std::string>> seen;
    for (const auto& entry : *arr->as_array()) {
        if (!entry.is_object()) continue;
        const auto* scr = entry.find("screen");
        const auto* nm = entry.find("name");
        const auto* st = entry.find("settings");
        if (!scr || !scr->is_string() || !nm || !nm->is_string() || !st || !st->is_object()) {
            continue;
        }
        const std::string s = norm_screen(scr->as_string());
        const std::string n = trim(nm->as_string());
        if (s.empty() || n.empty() || !seen.insert({s, n}).second) continue;
        loaded.push_back({s, n, sanitize_recipe_settings(s, *st)});
    }
    recipes_ = std::move(loaded);
    return true;
}

bool WorkflowRecipeStore::save_to_disk(std::string* error) const {
    if (file_path_.empty()) {
        if (error) *error = "Recipe store file path is not configured.";
        return false;
    }
    const fs::path target(file_path_);
    std::error_code ec;
    if (target.has_parent_path()) {
        fs::create_directories(target.parent_path(), ec);
        if (ec) {
            if (error) *error = "Cannot create recipe directory: " + ec.message();
            return false;
        }
    }

    json_util::JsonArray arr;
    arr.reserve(recipes_.size());
    for (const auto& r : list()) {
        json_util::JsonObject item;
        item["screen"] = r.screen;
        item["name"] = r.name;
        item["settings"] = sanitize_recipe_settings(r.screen, r.settings);
        arr.emplace_back(std::move(item));
    }
    json_util::JsonObject root;
    root["schema_version"] = kSchemaVersion;
    root["recipes"] = json_util::JsonValue(std::move(arr));
    const std::string payload = json_util::json_stringify(json_util::JsonValue(std::move(root)), true) + "\n";

    const fs::path tmp = fs::path(file_path_ + ".tmp");
    {
        std::ofstream out(tmp, std::ios::binary | std::ios::trunc);
        if (!out) {
            if (error) *error = "Cannot write temporary workflow recipes file.";
            return false;
        }
        out.write(payload.data(), static_cast<std::streamsize>(payload.size()));
        out.flush();
        if (!out.good()) {
            if (error) *error = "Failed writing workflow recipes payload.";
            return false;
        }
    }
    fs::rename(tmp, target, ec);
    if (ec) {
        fs::remove(tmp, ec);
        if (error) *error = "Failed finalizing workflow recipes file: " + ec.message();
        return false;
    }
    return true;
}

bool WorkflowRecipeStore::save(const std::string& screen,
                               const std::string& name,
                               const json_util::JsonValue& settings,
                               std::string* error) {
    const std::string s = norm_screen(screen);
    const std::string n = trim(name);
    if (!valid_key(s, n, error)) return false;
    if (!settings.is_object()) {
        if (error) *error = "Recipe settings must be a JSON object.";
        return false;
    }
    json_util::JsonValue sanitized = sanitize_recipe_settings(s, settings);
    for (auto& r : recipes_) {
        if (r.screen == s && r.name == n) {
            r.settings = std::move(sanitized);
            return file_path_.empty() || save_to_disk(error);
        }
    }
    recipes_.push_back({s, n, std::move(sanitized)});
    return file_path_.empty() || save_to_disk(error);
}

std::optional<WorkflowRecipe> WorkflowRecipeStore::load(const std::string& screen,
                                                        const std::string& name) const {
    const std::string s = norm_screen(screen);
    const std::string n = trim(name);
    for (const auto& r : recipes_) {
        if (r.screen == s && r.name == n) return r;
    }
    return std::nullopt;
}

bool WorkflowRecipeStore::rename(const std::string& screen,
                                 const std::string& old_name,
                                 const std::string& new_name,
                                 std::string* error) {
    const std::string s = norm_screen(screen);
    const std::string old_n = trim(old_name);
    const std::string new_n = trim(new_name);
    if (!valid_key(s, old_n, error) || !valid_key(s, new_n, error)) return false;
    if (old_n == new_n) return load(s, old_n).has_value();

    WorkflowRecipe* target = nullptr;
    for (auto& r : recipes_) {
        if (r.screen == s && r.name == new_n) {
            if (error) *error = "A recipe named '" + new_n + "' already exists.";
            return false;
        }
        if (r.screen == s && r.name == old_n) {
            target = &r;
        }
    }
    if (!target) {
        if (error) *error = "Recipe '" + old_n + "' not found.";
        return false;
    }
    target->name = new_n;
    return file_path_.empty() || save_to_disk(error);
}

bool WorkflowRecipeStore::remove(const std::string& screen,
                                 const std::string& name,
                                 std::string* error) {
    const std::string s = norm_screen(screen);
    const std::string n = trim(name);
    auto it = std::find_if(recipes_.begin(), recipes_.end(),
                           [&](const WorkflowRecipe& r) { return r.screen == s && r.name == n; });
    if (it == recipes_.end()) {
        if (error) *error = "Recipe '" + n + "' not found.";
        return false;
    }
    recipes_.erase(it);
    return file_path_.empty() || save_to_disk(error);
}

std::vector<WorkflowRecipe> WorkflowRecipeStore::list(const std::string& screen) const {
    const std::string filter = norm_screen(screen);
    std::vector<WorkflowRecipe> out;
    for (const auto& r : recipes_) {
        if (filter.empty() || r.screen == filter) out.push_back(r);
    }
    std::sort(out.begin(), out.end(), [](const WorkflowRecipe& a, const WorkflowRecipe& b) {
        if (a.screen != b.screen) return a.screen < b.screen;
        return a.name < b.name;
    });
    return out;
}

}  // namespace rp::dashboard
