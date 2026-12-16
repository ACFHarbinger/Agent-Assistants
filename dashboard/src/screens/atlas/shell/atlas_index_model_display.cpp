#include "screens/atlas/shell/atlas_index_model_detail.hpp"

namespace rp::dashboard::atlas_shell {

using namespace detail_atlas_index_model;

std::string display_role(std::string_view role) {
  const std::string cleaned = trim(role);
  return cleaned.empty() ? "?" : cleaned;
}

std::string display_confidence(std::string_view confidence) {
  const std::string c = to_lower(trim(confidence));
  if (c == "overseer") return "Overseer";
  if (c == "doc") return "Doc";
  if (c == "inferred") return "Inferred";
  if (c == "open") return "Open (?)";
  return "?";
}

std::string display_coord_confidence(std::string_view coord_confidence) {
  const std::string c = to_lower(trim(coord_confidence));
  if (c == "overseer_reviewed") return "Reviewed";
  if (c == "drafted") return "Drafted";
  return "?";
}

std::string format_source_summary(const SourceRef& ref) {
  if (ref.empty()) return "?";
  std::string out;
  if (!ref.file.empty()) {
    out = ref.file;
    if (ref.line > 0) out += ":" + std::to_string(ref.line);
    if (!ref.anchor.empty()) out += " " + ref.anchor;
    if (!ref.quote.empty()) out += " — \"" + ref.quote + "\"";
    return out;
  }
  if (!ref.raw_text.empty()) return ref.raw_text;
  if (!ref.anchor.empty()) return ref.anchor;
  if (!ref.quote.empty()) return "\"" + ref.quote + "\"";
  return "?";
}

std::string clean_lore_prose_for_display(std::string_view raw) {
  std::string out;
  out.reserve(raw.size());
  for (size_t i = 0; i < raw.size();) {
    if (i + 1 < raw.size() && ((raw[i] == '*' && raw[i + 1] == '*') ||
                               (raw[i] == '_' && raw[i + 1] == '_'))) {
      i += 2;
      continue;
    }
    out.push_back(raw[i]);
    ++i;
  }
  return trim(out);
}

bool is_portrait_provably_t0(const AtlasPortrait& portrait) {
  return to_lower(trim(portrait.tier)) == "t0";
}

PortraitVisualState portrait_visual_state(const AtlasPortrait& portrait, bool safe_share) {
  if (!portrait.available) return PortraitVisualState::Missing;
  if (safe_share && !is_portrait_provably_t0(portrait)) return PortraitVisualState::SafeMasked;
  if (is_portrait_provably_t0(portrait)) return PortraitVisualState::NormalT0;
  return PortraitVisualState::NormalHigherTier;
}

std::string portrait_request_path(const AtlasCharacter& ch, std::string_view size,
                                  bool safe_share) {
  const std::string sz = (to_lower(size) == "thumb") ? "thumb" : "full";
  const std::string safe_val = safe_share ? "1" : "0";
  const std::string& base_url = (sz == "thumb") ? ch.portrait.url_thumb : ch.portrait.url_full;
  if (!base_url.empty()) {
    const size_t qpos = base_url.find('?');
    const std::string route = (qpos == std::string::npos) ? base_url : base_url.substr(0, qpos);
    return route + "?size=" + sz + "&safe=" + safe_val;
  }
  if (ch.id.empty()) return {};
  return "/lore/portrait/" + ch.id + "?size=" + sz + "&safe=" + safe_val;
}

std::string portrait_tier_badge(const AtlasPortrait& portrait, bool safe_share) {
  switch (portrait_visual_state(portrait, safe_share)) {
    case PortraitVisualState::Missing:
      return "?";
    case PortraitVisualState::SafeMasked:
      return "T0 MASK";
    case PortraitVisualState::NormalT0:
      return "T0";
    case PortraitVisualState::NormalHigherTier: {
      const std::string t = trim(portrait.tier);
      return t.empty() ? "?" : t;
    }
  }
  return "?";
}

std::string character_initials(std::string_view display_name) {
  static const std::set<std::string> kSkipTitles = {
      "grand", "arbiter", "empress", "dr", "dr.", "the", "lady", "sir", "captain", "lieutenant",
  };
  std::vector<std::string> words;
  std::string cur;
  for (unsigned char c : display_name) {
    if (std::isalnum(c)) {
      cur.push_back(static_cast<char>(c));
    } else if (!cur.empty()) {
      words.push_back(cur);
      cur.clear();
    }
  }
  if (!cur.empty()) words.push_back(cur);

  for (const auto& w : words) {
    if (kSkipTitles.count(to_lower(w)) == 0) {
      std::string out;
      out.push_back(static_cast<char>(std::toupper(static_cast<unsigned char>(w[0]))));
      if (w.size() >= 2) {
        out.push_back(static_cast<char>(std::tolower(static_cast<unsigned char>(w[1]))));
      }
      return out;
    }
  }
  if (!words.empty()) {
    std::string out;
    out.push_back(static_cast<char>(std::toupper(static_cast<unsigned char>(words[0][0]))));
    if (words[0].size() >= 2) {
      out.push_back(static_cast<char>(std::tolower(static_cast<unsigned char>(words[0][1]))));
    }
    return out;
  }
  return "?";
}

std::string picked_pin_medallion_rel_path(std::string_view region_id) {
  const std::string id = to_lower(trim(region_id));
  if (id == "annex") return "game/art/concepts/world-map/pins/annex-2.jpg";
  if (id == "eastern_empire") return "game/art/concepts/world-map/pins/eastern-empire-2.jpg";
  if (id == "feline_homeland") return "game/art/concepts/world-map/pins/feline-homeland-1.jpg";
  if (id == "human_homeland") return "game/art/concepts/world-map/pins/human-homeland-1.jpg";
  if (id == "iron_conservatory") return "game/art/concepts/world-map/pins/iron-conservatory-1.jpg";
  if (id == "eastern_island_offshoot")
    return "game/art/concepts/world-map/pins/island-offshoot-1.jpg";
  if (id == "species_meeting_ground")
    return "game/art/concepts/world-map/pins/meeting-ground-2.jpg";
  if (id == "quicksilver_gallery")
    return "game/art/concepts/world-map/pins/quicksilver-gallery-1.jpg";
  if (id == "sovereign_sanctum") return "game/art/concepts/world-map/pins/sovereign-sanctum-1.jpg";
  if (id == "twins_homeland") return "game/art/concepts/world-map/pins/twins-homeland-1.jpg";
  return {};
}

std::vector<OpenGapItem> collect_open_gaps(const AtlasIndex& idx) {
  std::vector<OpenGapItem> out;
  for (const auto& r : idx.regions) {
    if (!is_region_undecided(r)) continue;
    std::string reason;
    if (to_lower(r.placement_confidence) != "overseer" &&
        to_lower(r.placement_confidence) != "doc") {
      reason = "Placement: " + display_confidence(r.placement_confidence);
    }
    if (to_lower(r.coord_confidence) != "overseer_reviewed") {
      if (!reason.empty()) reason += " · ";
      reason += "Coords: " + display_coord_confidence(r.coord_confidence);
    }
    for (const auto& cl : r.characters) {
      if (cl.role.empty()) {
        if (!reason.empty()) reason += " · ";
        reason += "Untyped link (?)";
        break;
      }
    }
    out.push_back({"pin", r.id, r.title, reason.empty() ? "Undecided" : reason});
  }
  for (const auto& ch : idx.characters) {
    std::string reason;
    const std::string c = to_lower(ch.confidence);
    if (c == "inferred" || c == "open" || c.empty()) {
      reason = "Confidence: " + display_confidence(ch.confidence);
    } else if (is_character_undecided(ch)) {
      bool untyped = false;
      for (const auto& link : ch.links) {
        if (link.role.empty()) untyped = true;
      }
      reason = untyped ? "Untyped region link (?)" : "Inferred / open region link";
    }
    if (!ch.portrait.available) {
      if (!reason.empty()) reason += " · ";
      reason += "No portrait (?)";
    }
    if (ch.squad == 2 && ch.lore.empty()) {
      if (!reason.empty()) reason += " · ";
      reason += "Missing §5 lore";
    }
    if (!reason.empty()) {
      out.push_back({"who", ch.id, ch.name, reason});
    }
  }
  return out;
}

}  // namespace rp::dashboard::atlas_shell
