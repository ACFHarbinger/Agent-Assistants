#pragma once

// Qt-free core for the read-only stitch lineage readout (#454).
// Parses GET /stitch-lineage. Never builds an edit payload.

#include <cstdint>
#include <string>
#include <vector>

#include "core/json/json_lite.hpp"

namespace rp::dashboard::stitch_lineage {

struct OutputRow {
  std::string output_path;
  std::string lineage_path;
  std::string name;
  bool output_missing = false;
};

struct HistoryEvent {
  std::string edit_id;
  std::string kind;
  std::string time;
  std::string reviewer;
  std::string reason;
  std::string status;
  std::string resulting_digest;
  int64_t seq = 0;
};

struct FrameRow {
  std::string path;
  std::string sha256;
  int64_t index = 0;
  std::string t_ms;
};

struct Lineage {
  std::string schema;
  std::string output_path;
  std::string output_digest;
  std::string source_digest;
  std::string review_state;
  std::string snapshot_id;
  std::string start_ms;
  std::string end_ms;
  std::string settings;
  std::vector<FrameRow> frames;
  std::vector<std::string> edit_ids;
};

struct Store {
  std::string notice;
  std::string output_path;
  std::string history_path;
  std::string lineage_path;
  std::string history_error;
  std::string lineage_error;
  std::string lineage_verify_error;
  bool wrote = false;
  bool history_truncated = false;
  bool missing_output = false;
  bool missing_history = false;
  bool missing_lineage = false;
  bool lineage_verified = false;
  bool has_lineage_verified = false;
  std::vector<OutputRow> outputs;
  std::vector<HistoryEvent> history;
  Lineage lineage;
  bool has_lineage = false;
};

bool parse_store(const json_lite::Value& root, Store& out);

}  // namespace rp::dashboard::stitch_lineage
