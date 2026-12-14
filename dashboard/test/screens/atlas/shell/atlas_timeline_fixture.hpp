#pragma once

// A made-up /lore/timeline reply in the shape control sends.
constexpr const char* kTimelineReply = R"JSON({
 "spine": [
  {"id": "the-flood", "text": "**The Flood.** The river takes [the lower town](x.md#y).",
   "entity_ids": ["harbour"], "source": {"file": "docs/lore.md", "anchor": "#8", "quote": "q", "line": 10}},
  {"id": "rebuilding", "text": "**Rebuilding.** Walls go up.",
   "entity_ids": [], "source": {"file": "docs/lore.md", "anchor": "#8", "quote": "q", "line": 11}}],
 "constrained": [
  {"id": "the-fair", "text": "**The Fair** (§3), before the Flood.",
   "entity_ids": [], "source": {"file": "docs/lore.md", "anchor": "#8", "quote": "q", "line": 13}}],
 "unplaced": [
  {"id": "a-duel", "text": "A duel",
   "entity_ids": ["mara"], "source": {"file": "docs/lore.md", "anchor": "#8", "quote": "q", "line": 15}}],
 "constraints": [{"before": "the-fair", "after": "the-flood", "source": {"file": "docs/lore.md", "line": 13}}]
})JSON";
