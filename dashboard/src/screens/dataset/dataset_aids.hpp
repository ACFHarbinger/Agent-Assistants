// M-UX-30 (#60): findings cards from /sets/{slug}/warnings, an edit-verdict
// loop, and a passive review timer. Qt-free. Verdicts and review spans live
// under $ROGUE_PLAY_DATA/dashboard/dataset/; the catalog schema is unchanged.
#pragma once

#include <map>
#include <optional>
#include <string>
#include <vector>

namespace rp::dashboard::dataset {

struct SetWarning {
  std::string image;
  std::string bucket;
  std::string code;
  std::string message;
};

// One card per server warning, same order and fields. `action` is "select"
// when the warning names an image; otherwise empty and the card has no button.
struct FindingCard {
  SetWarning warning;
  std::string action;
  std::vector<std::string> select_images;
};

std::vector<SetWarning> warnings_from_json(const std::string& body);
std::vector<FindingCard> finding_cards(const std::vector<SetWarning>& warnings);
std::string set_warnings_url(const std::string& set_id);
std::string sets_list_url();

enum class EditVerdict { Better, Same, Worse, Unsure };

std::string verdict_word(EditVerdict verdict);
std::optional<EditVerdict> parse_verdict(const std::string& word);

struct FieldChange {
  std::string asset;
  std::string field;
  std::string old_value;
  std::string new_value;
  std::string expected_effect;
};

struct VerdictRecord {
  std::string id;
  FieldChange change;
  EditVerdict verdict = EditVerdict::Unsure;
  std::string recorded_at;
};

struct ReviewSpan {
  std::string asset;
  std::string started_at;
  std::string ended_at;
  long long duration_ms = 0;
};

std::string dataset_store_dir(const std::string& data_root);
std::string utc_now_iso();

bool append_verdict(const std::string& data_root, const VerdictRecord& record);
std::vector<VerdictRecord> load_verdicts(const std::string& data_root);

// After two consecutive Same verdicts on the same field, suggest a structural
// change instead of another single-field nudge.
std::optional<std::string> structural_suggestion(const std::vector<VerdictRecord>& history,
                                                 const std::string& field);

std::string verdict_history_citation(const std::vector<VerdictRecord>& history);
// One research-journal table row whose Change cell cites the verdict history.
std::string journal_row_citing_history(const std::string& row_id,
                                       const std::vector<VerdictRecord>& history);

bool append_review_span(const std::string& data_root, const ReviewSpan& span);
std::vector<ReviewSpan> load_review_spans(const std::string& data_root);
// Sum duration_ms per asset for spans whose ended_at falls in the seven days
// ending on `week_end_yyyy_mm_dd` (inclusive).
std::map<std::string, long long> sum_review_ms_for_week(const std::vector<ReviewSpan>& spans,
                                                        const std::string& week_end_yyyy_mm_dd);

class PassiveReviewTimer {
 public:
  void start(const std::string& asset, const std::string& started_at);
  bool running() const { return running_; }
  const std::string& asset() const { return asset_; }
  std::optional<ReviewSpan> stop(const std::string& ended_at, long long duration_ms);

 private:
  bool running_ = false;
  std::string asset_;
  std::string started_at_;
};

}  // namespace rp::dashboard::dataset
