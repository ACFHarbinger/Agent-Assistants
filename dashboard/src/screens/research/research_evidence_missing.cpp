#include "research_evidence.hpp"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <set>
#include "research_evidence_detail.hpp"



namespace rp::dashboard::research {
using namespace detail_research_evidence;


// ---------------------------------------------------------------------------
// Deleted images and score coverage
// ---------------------------------------------------------------------------


std::vector<MissingImage> missing_images(const RunDetail& run) {
  std::vector<MissingImage> out;
  auto covered = [&run](const std::string& f) { return has(run.images, f) || has(run.full16, f); };
  const std::vector<std::string> noted = files_in_notes(run);
  auto add = [&out, &noted](const std::string& f) {
    for (const auto& m : out) {
      if (m.file == f) return;
    }
    out.push_back({f, has(noted, f)});
  };
  if (!run.full16.empty()) {
    // The scored overlay starts as a copy of the base: a base image on one of the run's
    // seeds with no copy is gone. (A run on other seeds holds none of the base's.)
    std::set<int> seeds;
    for (const auto* list : {&run.images, &run.full16}) {
      for (const auto& f : *list) {
        if (const auto ss = parse_shot_file(f)) seeds.insert(ss->seed);
      }
    }
    for (const auto& f : run.base_images) {
      const auto ss = parse_shot_file(f);
      if (ss && seeds.count(ss->seed) && !covered(f)) add(f);
    }
  } else {
    // Only new renders: a shot the run has on one seed should have the base's other seeds.
    std::set<std::string> shots;
    for (const auto& f : run.images) {
      if (const auto ss = parse_shot_file(f)) shots.insert(ss->shot);
    }
    for (const auto& f : run.base_images) {
      const auto ss = parse_shot_file(f);
      if (ss && shots.count(ss->shot) && !covered(f)) add(f);
    }
  }
  // Gaps in the run's own shot × seed grid. Only seeds that cover most of its shots count,
  // so a run that re-rendered one shot on extra seeds does not report the others as gone.
  {
    std::vector<std::string> shots;
    std::set<int> seeds;
    for (const auto* list : {&run.images, &run.full16}) {
      for (const auto& f : *list) {
        const auto ss = parse_shot_file(f);
        if (!ss) continue;
        if (!has(shots, ss->shot)) shots.push_back(ss->shot);
        seeds.insert(ss->seed);
      }
    }
    for (int seed : seeds) {
      std::vector<std::string> gaps;
      for (const auto& shot : shots) {
        const std::string f = shot_file(shot, seed);
        if (!covered(f)) gaps.push_back(f);
      }
      const size_t have = shots.size() - gaps.size();
      if (shots.size() >= 3 && have * 4 >= shots.size() * 3) {
        for (const auto& f : gaps) add(f);
      }
    }
  }
  for (const auto& f : noted) {
    // Only names that can be one of the run's images (a note may cite a contact sheet).
    if (!covered(f) && (parse_shot_file(f) || has(run.base_images, f))) add(f);
  }
  std::sort(out.begin(), out.end(), [](const MissingImage& a, const MissingImage& b) { return a.file < b.file; });
  return out;
}

bool is_missing(const std::vector<MissingImage>& missing, std::string_view file) {
  for (const auto& m : missing) {
    if (m.file == file) return true;
  }
  return false;
}

std::string missing_images_text(const RunDetail& run) {
  const auto missing = missing_images(run);
  if (missing.empty()) return {};
  std::vector<std::string> names;
  int noted = 0;
  for (const auto& m : missing) {
    names.push_back(m.in_note ? m.file + " (named in the T1 note)" : m.file);
    noted += m.in_note ? 1 : 0;
  }
  const int n = static_cast<int>(missing.size());
  std::string out = n == 1 ? "1 image is missing from this run: " : std::to_string(n) + " images are missing from this run: ";
  out += join(names, ", ");
  if (noted == 0) out += ". No T1 note names " + std::string(n == 1 ? "it" : "them") + ".";
  else out += ".";
  return out;
}

std::string coverage_text(const RunDetail& run) {
  enum class Kind { None, Fewer, Stale };
  struct Fact {
    Kind kind = Kind::None;
    int run = 0;
    int other = 0;  // the base's count (Fewer) or the folder's (Stale)
  };
  const bool gone = !missing_images(run).empty();
  const int in_folder = folder_count(run);
  auto fact = [&](const ScoreCoverage& c) {
    Fact f;
    if (!c.run) return f;
    // A rebased run was compared against a re-render of the base, not the base's stored score.
    if (c.base && *c.run < *c.base && run.base_rebased.empty()) f = {Kind::Fewer, *c.run, *c.base};
    else if (gone && *c.run > in_folder) f = {Kind::Stale, *c.run, in_folder};
    return f;
  };
  const Fact dev = fact(run.scored_dev);
  const Fact eval = fact(run.scored_eval);
  auto sentence = [](const std::string& who, bool both, const Fact& f) -> std::string {
    const std::string verb = both ? " scores cover " : " score covers ";
    if (f.kind == Kind::Fewer) {
      return who + verb + plural(f.run, "image", "images") + "; the base's " + (both ? "cover " : "covers ") +
             std::to_string(f.other) + ". The delta is not over the same images.";
    }
    return who + verb + plural(f.run, "image", "images") + " but the folder holds " + std::to_string(f.other) +
           ": scored before the deletion.";
  };
  if (dev.kind == Kind::None && eval.kind == Kind::None) return {};
  if (dev.kind == eval.kind && dev.run == eval.run && dev.other == eval.other) {
    return sentence("DEV and EVAL", true, dev);
  }
  std::vector<std::string> parts;
  if (dev.kind != Kind::None) parts.push_back(sentence("DEV", false, dev));
  if (eval.kind != Kind::None) parts.push_back(sentence("EVAL", false, eval));
  return join(parts, " ");
}

// ---------------------------------------------------------------------------
// Poll gate
// ---------------------------------------------------------------------------

int PollGate::begin(int requests, int max_skips) {
  if (pending > 0) {
    if (skipped < max_skips) {
      ++skipped;
      return -1;
    }
    ++abandoned;  // the open round lost a reply: stop waiting for it
  }
  pending = requests;
  skipped = 0;
  return ++generation;
}

bool PollGate::finish(int reply_generation) {
  if (reply_generation != generation || pending <= 0) return false;
  return --pending == 0;
}

}  // namespace rp::dashboard::research
