#pragma once

#include "research_evidence.hpp"
#include <algorithm>
#include <cctype>
#include <cmath>
#include <set>

namespace rp::dashboard::research {

namespace detail_research_evidence {


inline bool has(const std::vector<std::string>& v, const std::string& s) {
  return std::find(v.begin(), v.end(), s) != v.end();
}

inline std::string upper(std::string_view s) {
  std::string out(s);
  std::transform(out.begin(), out.end(), out.begin(),
                 [](unsigned char c) { return static_cast<char>(std::toupper(c)); });
  return out;
}

inline bool lower_is_better_metric(std::string_view metric) {
  return metric == "cel_low_z" || metric == "cel_low_zdist";
}

// Signed like format_delta, but an exact zero has no sign ("0.0000").
inline std::string signed_text(double v, int decimals) {
  const std::string d = format_delta(v, decimals);
  static const std::string pm = "±";
  if (d.compare(0, pm.size(), pm) == 0) return d.substr(pm.size());
  return d;
}

inline std::string plural(int n, const char* one, const char* many) {
  return std::to_string(n) + " " + (n == 1 ? one : many);
}

inline std::string join(const std::vector<std::string>& parts, const std::string& sep) {
  std::string out;
  for (size_t i = 0; i < parts.size(); ++i) {
    if (i) out += sep;
    out += parts[i];
  }
  return out;
}

inline const char* label_words(SigLabel label) {
  switch (label) {
    case SigLabel::Real: return "real";
    case SigLabel::Noise: return "within noise";
    default: break;
  }
  return "";
}


inline std::string slot_name(const SlotInfo& slot) {
  std::string out = slot_badge(slot);
  if (out.empty()) out = "GPU";
  if (!slot.cuda.empty()) out += " (cuda " + slot.cuda + ")";
  return out;
}

inline bool job_on_slot(const LaunchJob& job, const SlotInfo& slot) {
  if (!job.slot.known || job_is_terminal(job.status)) return false;
  if (job.slot.index && slot.index) return *job.slot.index == *slot.index;
  return !job.slot.url.empty() && job.slot.url == slot.url;
}


// Image file names an T1 note mentions ("dev3_gym_s202.png removed from …").
inline std::vector<std::string> files_in_notes(const RunDetail& run) {
  std::vector<std::string> out;
  auto ok = [](unsigned char c) { return std::isalnum(c) || c == '_' || c == '-' || c == '.'; };
  for (const auto& note : run.notes) {
    size_t pos = 0;
    while ((pos = note.find(".png", pos)) != std::string::npos) {
      size_t start = pos;
      while (start > 0 && ok(static_cast<unsigned char>(note[start - 1]))) --start;
      const std::string file = note.substr(start, pos + 4 - start);
      pos += 4;
      // "x.png" needs a stem, and "full16/x.png" style paths keep only the file name.
      if (file.size() > 4 && file[0] != '.' && !has(out, file)) out.push_back(file);
    }
  }
  return out;
}

inline int folder_count(const RunDetail& run) {
  return static_cast<int>(run.full16.empty() ? run.images.size() : run.full16.size());
}


}  // namespace detail_research_evidence

}  // namespace rp::dashboard::research
