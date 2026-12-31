#pragma once

// Qt-free manual prompt editor & past-run comparison model for Prompt Workbench (HITL-DASH).
// Strictly human-first: autocomplete and AI prompt rewriting are explicitly unsupported.

#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace rp::dashboard::workbench {

struct PromptStats {
  std::size_t char_count = 0;
  std::size_t comma_count = 0;
  std::size_t clause_count = 0;
  std::size_t token_count = 0;
};

struct PromptDiffOp {
  enum class Kind {
    Unchanged,
    Added,
    Removed,
  };
  Kind kind = Kind::Unchanged;
  std::string text;
};

struct PromptTokenDiff {
  std::vector<std::string> added;
  std::vector<std::string> removed;
  std::vector<std::string> unchanged;
  std::vector<PromptDiffOp> ops;
};

struct PastPromptRun {
  std::string id;
  std::string timestamp;
  std::string workflow_path;
  std::string parent_workflow;
  std::string backbone;
  std::string changes;
  std::string verdict;
  std::string positive_prompt;
  std::string negative_prompt;
  std::string sampler;
  int steps = 0;
  double cfg = 0.0;
  std::string scheduler;
  std::string seed;
  std::string thumbnail_path;
  std::vector<std::string> outputs;
  std::string wins;
  std::string gaps;
  double runtime_s = 0.0;
  std::int64_t peak_vram_mib = 0;
};

// Pure statistics & token-diff helpers.
PromptStats analyze_prompt(std::string_view text);
std::vector<std::string> tokenize_prompt_clauses(std::string_view text);
PromptTokenDiff diff_prompt_tokens(std::string_view past_text, std::string_view manual_text);

class ManualPromptCompareModel {
 public:
  // Explicitly human-first: never enable autocomplete, predictive completers, or AI rewrites.
  static constexpr bool kAutocompleteSupported = false;
  bool autocomplete_enabled() const { return false; }

  void set_positive_draft(std::string text);
  void set_negative_draft(std::string text);
  const std::string& positive_draft() const { return positive_draft_; }
  const std::string& negative_draft() const { return negative_draft_; }

  PromptStats positive_stats() const;
  PromptStats negative_stats() const;

  bool load_history_from_jsonl(const std::string& jsonl_text,
                               const std::string& experiments_dir = "",
                               const std::vector<std::string>& image_search_roots = {});
  bool load_history_file(const std::string& log_jsonl_path,
                         const std::vector<std::string>& image_search_roots = {},
                         std::string* error = nullptr);

  void set_past_runs(std::vector<PastPromptRun> runs);
  const std::vector<PastPromptRun>& past_runs() const { return past_runs_; }
  std::vector<int> filter_run_indices(std::string_view query) const;

  int selected_run_index() const { return selected_run_index_; }
  bool select_run(int index);
  const PastPromptRun* selected_run() const;

  PromptTokenDiff diff_positive_against_selected() const;
  PromptTokenDiff diff_negative_against_selected() const;

  // Explicit user-triggered copy from the selected past run into the manual draft.
  bool copy_selected_to_draft(bool include_positive = true, bool include_negative = true);

 private:
  std::string positive_draft_;
  std::string negative_draft_;
  std::vector<PastPromptRun> past_runs_;
  int selected_run_index_ = -1;
};

}  // namespace rp::dashboard::workbench
