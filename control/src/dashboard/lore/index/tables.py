"""Lore index constants: characters, factions, aliases and parser patterns.

Part of :mod:`src.dashboard.lore.index` (split from one module; the package re-exports every name)."""

from __future__ import annotations

import re

INDEX_VERSION = 0

WORLD_MAP_REL = "game/data/world_map/world_map.json"
LORE_BIBLE_REL = "docs/design/bibles/lore_bible.md"
CHARACTERS_DIR_REL = "docs/design/characters"
SQUAD2_DOC_REL = "docs/design/characters/playable/yuzuki.md"

CONFIDENCE_VALUES = ("overseer", "doc", "inferred", "open")
EDGE_STYLES = ("solid", "dashed", "undirected", "bidirectional")

# Character roster. bible_header is the exact lore_bible.md section header
# line; a renamed or removed section fails the build loudly. kind values:
# playable | boss | elite | figure | anonymous.
_CHARACTERS = (
    # id, name, kind, squad, card file (under CHARACTERS_DIR_REL), bible header, quote, confidence
    ("charlotte", "Charlotte", "playable", 1, "playable/charlotte.md",
     "### 5.1 Lieutenant Commander Charlotte — draft lore",
     "cold formality holds in a second self she does not trust", "doc"),
    ("scarlett", "Scarlett", "playable", 1, "playable/scarlett.md",
     "### 5.2 Scarlett — draft; overseer's concept is fixed",
     "narcissistic, manipulative femme fatale", "doc"),
    ("sabine", "Sabine", "playable", 1, "playable/sabine.md",
     "### 5.3 Sabine — draft", "The stitcher who stayed with the wounded", "doc"),
    ("seraphine", "Seraphine", "playable", 1, "playable/seraphine.md",
     "### 5.4 Seraphine — draft", "Rose Halo's former star student", "doc"),
    ("aurora", "Aurora Snowden", "playable", 2, "playable/aurora-snowden.md",
     "### 5.5 Aurora Snowden — draft; Squad 2",
     "A Conservatory yard runner and kit woman whose dye leaves a mark that does not wash out",
     "doc"),
    ("rin", "Rin Kurogane", "playable", 2, "playable/rin-kurogane.md",
     "### 5.6 Rin Kurogane — draft; Squad 2",
     "A sword master from the eastern empire beyond the Sanctum", "doc"),
    ("melisande", "Melisande", "playable", 2, "playable/melisande.md",
     "### 5.7 Surgeon Commander Melisande — draft; Squad 2",
     "A naval officer and fleet medic of the **Sunward Fleet**", "doc"),
    ("yuzuki", "Yuzuki, the Hydra", "playable", 2, "playable/yuzuki.md",
     "### 5.8 Yuzuki, the Hydra — draft; Squad 2",
     "half human from the eastern empire's island offshoot that was never destroyed",
     "doc"),
    ("blake", "Blake Hale", "playable", None, "playable/blake-hale.md",
     None, None, "doc"),
    ("delilah", "Delilah Morrow", "playable", None, "playable/delilah-morrow.md",
     None, None, "doc"),
    ("elizabeth", "Elizabeth Ashford", "playable", None, "playable/elizabeth-ashford.md",
     None, None, "doc"),
    ("inori", "Inori Kagura", "playable", None, "playable/inori-kagura.md",
     None, None, "doc"),
    ("thalassa", "Thalassa", "boss", None, "bosses/thalassa.md",
     "### 6.1 Grand Arbiter Thalassa, the Iron Tide — demo boss",
     "**Name:** **Thalassa** (Greek, the sea)", "doc"),
    ("aster", "Aster Kensington", "boss", None, "bosses/aster-kensington.md",
     "### 6.2 Aster Kensington, PhD — stage 2",
     "a doctor, mad scientist and engineer", "doc"),
    ("circlet_guard", "The Circlet Guard", "boss", None, "bosses/louise-chevallier.md",
     "### 6.2a The Circlet Guard — rotating stage-2 boss",
     "A commander and three lieutenants who share one fight", "doc"),
    ("louise", "Louise Chevallier", "figure", None, "bosses/louise-chevallier.md",
     "### 6.4 Other named figures",
     "**Louise Chevallier, Rogue Knight-Commander:**", "doc"),
    ("maelis", "Maelis", "figure", None, "bosses/louise-chevallier.md",
     "### 6.4 Other named figures",
     "**Maelis, the Foxfire Cantor:**", "doc"),
    ("kestra", "Kestra", "figure", None, "bosses/louise-chevallier.md",
     "### 6.4 Other named figures",
     "**Kestra, the White-Edge:**", "doc"),
    ("victoria", "Lady Victoria", "figure", None, "bosses/louise-chevallier.md",
     "### 6.4 Other named figures",
     "**Lady Victoria, the Violet Lash:**", "doc"),
    ("vaelen", "Vaelen", "boss", None, "bosses/vaelen.md",
     "### 6.3 The Twin Sovereigns, Vaelen and Nyxara — stage 3",
     "**Vaelen, the Ivory Reliquary**", "doc"),
    ("nyxara", "Nyxara", "boss", None, "bosses/nyxara.md",
     "### 6.3 The Twin Sovereigns, Vaelen and Nyxara — stage 3",
     "**Nyxara, the Obsidian Thorn**", "doc"),
    ("rose", "Rose-Halo Prelate", "elite", None, "elites/rose-halo-prelate.md",
     "### 6.4 Other named figures", "**Rose-Halo Prelate (Rose Halo):**", "doc"),
    ("verity", "Dr. Verity Nightshade", "elite", None, "elites/verity-nightshade.md",
     "### 6.4 Other named figures", "**Dr. Verity Nightshade:**", "doc"),
    ("michiko", "Empress Michiko Kawashima", "elite", None, "elites/michiko-kawashima.md",
     "### 6.4 Other named figures",
     "**Empress Michiko Kawashima, the Necromancer:**", "doc"),
    # Stage elites that appear in the generated §7 map (from their cards' relations) but have no
    # lore_bible section yet: the card is the only source, so there is no bible header or quote.
    ("maerith", "Maerith Solenne", "elite", None, "elites/maerith-solenne.md", None, None, "doc"),
    ("mireille", "Mireille Kade", "elite", None, "elites/mireille-kade.md", None, None, "doc"),
    ("izumi", "Izumi Uma", "figure", None, None,
     "### 6.4 Other named figures", "**Izumi Uma**", "doc"),
    ("tsuki", "Tsuki", "figure", None, None,
     "### 6.4 Other named figures", "The hound is named **Tsuki**", "doc"),
    # One entity (#322, overseer 2026-11-29): her own §6.4 entry is the citation;
    # §4.2 only names her role in a list. "Bailiff" stays an alias.
    ("cord_bound_bailiff", "Cord-Bound Bailiff", "figure", None, None,
     "### 6.4 Other named figures",
     "Once beaten, she joins the Annex in the Fixer wing", "doc"),
    ("client", "Scarlett's client", "anonymous", None, None,
     "### 5.2 Scarlett — draft; overseer's concept is fixed",
     "**Her client** is an **intentional mystery**", "open"),
    ("childhood_friend", "Charlotte's childhood friend", "anonymous", None, None,
     "### 5.1 Lieutenant Commander Charlotte — draft lore",
     "childhood friend who died in front of her", "open"),
)

# §4 inferred groupings. The bible calls these "inferred grouping" reading
# aids; that is their confidence. Circlet Guard is deliberately not a
# Conservatory member (§4.2: employment is TODO(overseer)).
_FACTIONS = (
    {
        "id": "charlottes_squad",
        "name": "Charlotte's squad",
        "members": ("charlotte", "thalassa", "sabine", "scarlett"),
        "header": "### 4.1 Charlotte's squad — inferred grouping",
        "quote": "A military team including **Charlotte**, her mentor **Thalassa**, and **Sabine**",
    },
    {
        "id": "conservatory_faction",
        "name": "The Iron Conservatory (faction)",
        "members": ("thalassa", "rose", "aster"),
        "header": "### 4.2 The Iron Conservatory — inferred grouping",
        "quote": "Grand Arbiter and chief examiner (Thalassa)",
    },
    {
        "id": "flesh_smiths",
        "name": "The Twin Sovereigns / Flesh-Smiths",
        "members": ("vaelen", "nyxara"),
        "header": "### 4.3 The Twin Sovereigns / Flesh-Smiths — inferred grouping",
        "quote": "**Vaelen** and **Nyxara** captured Thalassa.",
    },
)

# Squad 2 lore is lore_bible §5.5–§5.8. Membership evidence is still the roster doc.
_SQUAD2_QUOTE = "**Squad 2**, with Aurora, Rin and Melisande"

# Retired fiction (lore_bible §1 canon rule 5): names that used to belong to a
# slot and must stay retired. They are NOT aliases (search never resolves them)
# and NOT typos: the concordance reports them as `retired`, never `near_miss`
# (#305). Rows: (retired name, current id of the slot it belonged to, quote
# from the §1 rule that retires it).
# Display names that may deliberately belong to more than one entity (#322).
# Empty today: two entities with one name showed up twice on the cast sheet.
_SHARED_NAMES: frozenset[str] = frozenset()


def _check_unique_names(index: dict) -> None:
    """Fail loudly when two characters, regions or factions share a display name."""
    owners: dict[str, str] = {}
    for group in ("characters", "regions", "factions"):
        for row in index[group]:
            name = (row.get("name") or row.get("title") or "").strip()
            key = name.casefold()
            if not key or key in _SHARED_NAMES:
                continue
            if key in owners:
                raise LoreIndexError(
                    f"duplicate display name {name!r}: {owners[key]} and {row['id']} "
                    "(merge them, or allowlist the name in _SHARED_NAMES)")
            owners[key] = row["id"]


_RETIRED_HEADER = "## 1. Canon rules"
_RETIRED_NAMES = (
    ("Starlit Weaver-Duelist", "charlotte", "Charlotte's \"Starlit Weaver-Duelist\""),
    ("Lady Séraphine", "aster", "Boss 2's Lady Séraphine / Quicksilver Mirror"),
    ("Séraphine", "aster", "Boss 2's Lady Séraphine / Quicksilver Mirror"),
    ("Quicksilver Mirror", "aster", "Boss 2's Lady Séraphine / Quicksilver Mirror"),
)

# Surface-name -> canonical id, for §7 graph nodes and search aliases.
# "Conservatory" resolves to the faction (the institution), never the region;
# the region carries its own title from world_map.json.
_ALIASES = {
    "Charlotte": "charlotte",
    "Lieutenant Commander Charlotte": "charlotte",
    "Scarlett": "scarlett",
    "Sabine": "sabine",
    "Seraphine": "seraphine",
    "Blake": "blake",
    "Blake Hale": "blake",
    "Delilah": "delilah",
    "Delilah Morrow": "delilah",
    "Elizabeth": "elizabeth",
    "Elizabeth Ashford": "elizabeth",
    "Inori": "inori",
    "Inori Kagura": "inori",
    "Aurora": "aurora",
    "Aurora Snowden": "aurora",
    "Rory": "aurora",
    "Rin": "rin",
    "Rin Kurogane": "rin",
    "The Camellia": "rin",
    "Melisande": "melisande",
    "Yuzuki": "yuzuki",
    "Yuzuki, the Hydra": "yuzuki",
    "Thalassa": "thalassa",
    "Grand Arbiter Thalassa": "thalassa",
    "Thalassa, the Iron Tide": "thalassa",
    "Aster": "aster",
    "Aster Kensington": "aster",
    "Aster Kensington, PhD": "aster",
    "Circlet": "circlet_guard",
    "Circlet Guard": "circlet_guard",
    "The Circlet Guard": "circlet_guard",
    "Boss 4": "circlet_guard",
    "Louise": "louise",
    "Louise Chevallier": "louise",
    "Rogue Knight-Commander": "louise",
    "Maelis": "maelis",
    "Foxfire Cantor": "maelis",
    "the Foxfire Cantor": "maelis",
    "Kestra": "kestra",
    "White-Edge": "kestra",
    "the White-Edge": "kestra",
    "Victoria": "victoria",
    "Lady Victoria": "victoria",
    "Violet Lash": "victoria",
    "the Violet Lash": "victoria",
    "Vaelen": "vaelen",
    "Vaelen, the Ivory Reliquary": "vaelen",
    "Nyxara": "nyxara",
    "Nyxara, the Obsidian Thorn": "nyxara",
    "Nyx": "nyxara",
    "Rose": "rose",
    "Rose Halo": "rose",
    "Rose-Halo Prelate": "rose",
    "Verity": "verity",
    "Verity Nightshade": "verity",
    "Dr. Verity Nightshade": "verity",
    "Michiko": "michiko",
    "Michiko Kawashima": "michiko",
    "Empress Michiko Kawashima": "michiko",
    "Maerith": "maerith",
    "Maerith Solenne": "maerith",
    "Mireille": "mireille",
    "Mireille Kade": "mireille",
    "Izumi": "izumi",
    "Izumi Uma": "izumi",
    "Tsuki": "tsuki",
    "Cord-Bound Bailiff": "cord_bound_bailiff",
    "Bailiff": "cord_bound_bailiff",
    "Client": "client",
    "Scarlett's client": "client",
    "Friend": "childhood_friend",
    "Childhood friend": "childhood_friend",
    "Charlotte's childhood friend": "childhood_friend",
    "Charlotte's squad": "charlottes_squad",
    "Conservatory": "conservatory_faction",
    "Iron Conservatory": "conservatory_faction",
    "The Iron Conservatory": "conservatory_faction",
    "Twin Sovereigns": "flesh_smiths",
    "The Twin Sovereigns": "flesh_smiths",
    "Flesh-Smiths": "flesh_smiths",
    "the Flesh-Smiths": "flesh_smiths",
    "Sanctum": "sovereign_sanctum",
    "Sovereign Sanctum": "sovereign_sanctum",
    "The Sovereign Sanctum": "sovereign_sanctum",
}

_REGION_ALIASES = {
    "feline_homeland": ("Feline homeland", "North America-like continent"),
    "human_homeland": ("Human homeland", "Asia-like continent"),
    "eastern_empire": ("Michiko's former eastern empire", "the eastern empire"),
    "eastern_island_offshoot": ("Island offshoot of the eastern empire",),
    "sovereign_sanctum": ("The Sovereign Sanctum", "Sovereign Sanctum", "Sanctum"),
    "species_meeting_ground": ("Human and feline meeting ground", "Europe-like continent"),
    "twins_homeland": ("Twin Sovereigns' homeland",),
    "iron_conservatory": ("The Iron Conservatory", "Iron Conservatory"),
    "quicksilver_gallery": ("The Quicksilver Gallery", "Quicksilver Gallery"),
    "annex": ("The Annex",),
}

# Section 7 is written by hand (plain ids, `[Label]`, `|label|`) or generated from the character cards by
# host/src/cast/relation_map.py (ids `c_<card>` / `x_<extra node>` / `g_<group>`, every text in double quotes
# with `#NN;` / `#name;` entity codes, arrows of any length, dashed arrows in both directions, `~~~` spacer
# links). The patterns below read both dialects.
_ARROW = r"<?-{2,}>|-{3,}|<?-\.+-?>?"
_ID = r"[A-Za-z_]\w*"
_NODE_DECL = re.compile(rf'^\s*({_ID})\s*(?:\[\s*"(.*?)"\s*\]|\[(.*?)\])\s*$')
_EDGE_LINE = re.compile(rf"^\s*({_ID})\s*({_ARROW})\s*(?:\|(.*)\|)?\s*({_ID})\s*$")
_SUBGRAPH = re.compile(rf'^\s*subgraph\s+({_ID})\s*\[\s*(?:"(.*?)"|(.*?))\s*\]\s*$')
_SPACER = re.compile(rf"^\s*{_ID}\s+~~~\s+{_ID}\s*$")
_FLOWCHART = re.compile(r"^\s*flowchart\s+(?:TB|TD|BT|LR|RL)\s*$")
_ENTITY = re.compile(r"#(?:(\d+)|([A-Za-z]+));")
_NAMED_ENTITIES = {"quot": '"', "lt": "<", "gt": ">", "amp": "&"}
_HEADER = re.compile(r"^(#{1,6})\s+(.*)$")

# Generated ids carry a prefix for what they are; the lore index names the thing without it.
_GENERATED_PREFIXES = ("c_", "x_", "g_")
# Non-card map nodes whose id in _relations_extra.yaml is not an id or alias the lore index already knows.
_GENERATED_NODE_ALIASES = {
    "scarlett_client": "client",
    "iron_conservatory": "conservatory_faction",
}
# Groups of the generated map whose members are cast cards but not lore entities (the Annex staff have no
# lore_bible section and no row in _CHARACTERS): their nodes and the edges that touch them are left out
# of the atlas graph. Any other node the index cannot resolve still fails the build.
_UNINDEXED_SUBGRAPHS = ("staff",)


def _arrow_style(arrow: str) -> str:
    """Atlas edge style of a mermaid arrow: a dashed line is open whichever way it points, so dashed wins."""
    if "." in arrow:
        return "dashed"
    if arrow.startswith("<"):
        return "bidirectional"
    return "solid" if arrow.endswith(">") else "undirected"


def _unquote(text: str) -> str:
    """Decode the `#NN;` / `#name;` entity codes of a generated label; other text is returned unchanged."""
    def one(m: re.Match) -> str:
        if m.group(1):
            return chr(int(m.group(1)))
        return _NAMED_ENTITIES.get(m.group(2), m.group(0))
    return _ENTITY.sub(one, text)


def _strip_prefix(name: str) -> str:
    for prefix in _GENERATED_PREFIXES:
        if name.startswith(prefix):
            return name[len(prefix):]
    return name


# Sibling imports come last so the modules can import each other in any order.
from .parse import LoreIndexError
