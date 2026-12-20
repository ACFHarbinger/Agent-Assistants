#pragma once

// Qt-free named settings-only recipe store shared across Extract, Stitch, and Deduplicator (#600).
// Volatile inputs (source files, frame lists, manifests, job/run IDs, output paths) are stripped
// on save and load so recipes remain reusable across sessions and media.

#include "core/json/json_util.hpp"

#include <optional>
#include <string>
#include <vector>

namespace rp::dashboard {

struct WorkflowRecipe {
    std::string screen;  // e.g. "extract", "stitch", "deduplicator"
    std::string name;
    json_util::JsonValue settings;  // JSON object containing settings-only keys
};

// Strips volatile path/input/run/job fields from a settings JSON object.
json_util::JsonValue sanitize_recipe_settings(const std::string& screen,
                                              const json_util::JsonValue& raw);

class WorkflowRecipeStore {
  public:
    explicit WorkflowRecipeStore(std::string file_path = {});

    void set_file_path(std::string file_path) { file_path_ = std::move(file_path); }
    const std::string& file_path() const { return file_path_; }

    bool load_from_disk(std::string* error = nullptr);
    bool save_to_disk(std::string* error = nullptr) const;

    // Creates or overwrites a named recipe. Returns false on invalid screen/name or non-object settings.
    bool save(const std::string& screen,
              const std::string& name,
              const json_util::JsonValue& settings,
              std::string* error = nullptr);

    std::optional<WorkflowRecipe> load(const std::string& screen,
                                       const std::string& name) const;

    // Renames an existing recipe; returns false if old_name is missing or new_name already exists.
    bool rename(const std::string& screen,
                const std::string& old_name,
                const std::string& new_name,
                std::string* error = nullptr);

    bool remove(const std::string& screen,
                const std::string& name,
                std::string* error = nullptr);

    // Lists recipes sorted by (screen, name). If screen is non-empty, filters to that screen.
    std::vector<WorkflowRecipe> list(const std::string& screen = {}) const;

  private:
    std::string file_path_;
    std::vector<WorkflowRecipe> recipes_;
};

}  // namespace rp::dashboard
