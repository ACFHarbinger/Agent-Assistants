#pragma once

// Qt-free client of /ca/review (FSRS spaced repetition). The existing review
// screen stays on RP media /review; this API is the Second-Mind recall /
// resurface / unblock queue, so the same screen can host both without a
// parallel route or widget family.

#include <optional>
#include <string>
#include <vector>

#include "core/json/json_util.hpp"

namespace rp::dashboard::review {

struct SpacedQueueItem {
  std::string lane;
  std::string id;
  std::string note_id;
  std::string title;
  std::string front;
  std::string back;
  std::string anchor_slug;
  double due = 0;
  std::string card_state;
  bool leech = false;
  std::string target_id;
  std::string target_title;
  std::string reason;
};

struct SpacedStrict {
  int due_recall = 0;
  int due_resurface = 0;
  int due_unblock = 0;
  int overdue = 0;
  int reviewed_today = 0;
  int daily_target = 0;
};

struct SpacedQueue {
  std::vector<SpacedQueueItem> items;
  std::optional<SpacedStrict> strict;
};

struct SpacedCard {
  std::string id;
  std::string note_id;
  std::string front;
  std::string back;
  std::string state;
  double due = 0;
  int reps = 0;
  int lapses = 0;
  bool suspended = false;
  bool leech = false;
};

struct SpacedSettings {
  double desired_retention = 0.9;
  int new_per_day = 20;
  int reviews_per_day = 200;
  int leech_lapses = 8;
  bool strict = false;
};

bool parse_spaced_queue(const std::string& body, SpacedQueue& out, std::string* error = nullptr);
bool parse_spaced_card(const std::string& body, SpacedCard& out, std::string* error = nullptr);
bool parse_spaced_settings(const std::string& body, SpacedSettings& out,
                           std::string* error = nullptr);

std::string spaced_queue_path(double now, const std::string& lanes, const std::string& order);
std::string spaced_create_card_body(const std::string& note_id, double now);
std::string spaced_grade_body(int rating, double now);
std::string spaced_bury_body(const std::string& lane, const std::string& id, double now);

std::string spaced_lane_label(const std::string& lane);
int count_lane(const SpacedQueue& queue, const std::string& lane);

}  // namespace rp::dashboard::review
