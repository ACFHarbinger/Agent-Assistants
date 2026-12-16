"""Hair colour fields of the character-card schema: charcoal, multicolour + hair_colours, hair_accents.

Each case edits one valid fixture card's stats and runs validate_cards.check, the check behind
the character-cards recipe.
"""
import importlib.util
import shutil
import tempfile
import unittest
from pathlib import Path

from src.dashboard.cast.validate_cards import check as validate

from rp_host import HOST, needs_host  # the card schema is the host's

HERE = Path(__file__).resolve().parent
SCHEMA = HOST / "docs/design/characters/_card.schema.json"
FIXTURES = HERE / "fixtures/cast"
needs_jsonschema = unittest.skipUnless(
    importlib.util.find_spec("jsonschema"),
    "jsonschema is not installed here; just validation::character-stats-test runs this")


@needs_jsonschema
@needs_host("docs/design/characters/_card.schema.json")
class HairFieldTests(unittest.TestCase):
    def setUp(self):
        tmp = tempfile.TemporaryDirectory()
        self.addCleanup(tmp.cleanup)
        self.cards = Path(tmp.name) / "cards"
        shutil.copytree(FIXTURES / "valid", self.cards)
        self.card = self.cards / "alder.md"
        self.base = self.card.read_text()
        self.anchor = next(line for line in self.base.splitlines() if line.startswith("  hair_colour:"))

    def set_colour(self, value):
        self.base = self.base.replace(self.anchor, f"  hair_colour: {value}", 1)
        self.anchor = f"  hair_colour: {value}"

    def problems_with(self, stats_lines):
        self.card.write_text(self.base.replace(self.anchor, self.anchor + "\n" + stats_lines, 1))
        _, problems = validate(SCHEMA, [self.cards])
        return problems

    def assertValid(self, stats_lines):
        self.assertEqual(self.problems_with(stats_lines), [])

    def assertInvalid(self, stats_lines, needle):
        problems = self.problems_with(stats_lines)
        self.assertTrue(problems, f"expected a problem mentioning {needle!r}")
        self.assertTrue(any(needle in p for p in problems), problems)

    # valid
    def test_charcoal_is_a_hair_colour(self):
        self.set_colour("charcoal")
        self.assertValid("  hair_texture: straight")

    def test_multicolour_with_two_ordered_colours(self):
        self.set_colour("multicolour")
        self.assertValid("  hair_colours: [pink, blue]")

    def test_multicolour_with_three_colours(self):
        self.set_colour("multicolour")
        self.assertValid("  hair_colours: [black, charcoal, white]")

    def test_accents_on_a_base_colour(self):
        self.set_colour("charcoal")
        self.assertValid("  hair_accents:\n    - {colour: ember, placement: tips}")

    def test_several_accents_and_every_placement(self):
        self.assertValid("  hair_accents:\n    - {colour: pink, placement: streaks}\n"
                         "    - {colour: silver, placement: underlayer}\n"
                         "    - {colour: red, placement: roots}\n"
                         "    - {colour: blonde, placement: ombre}")

    def test_multicolour_may_also_carry_accents(self):
        self.set_colour("multicolour")
        self.assertValid("  hair_colours: [pink, blue]\n  hair_accents: [{colour: white, placement: tips}]")

    def test_wine_is_a_hair_colour_and_accent(self):
        self.set_colour("wine")
        self.assertValid("  hair_accents: [{colour: wine, placement: tips}]")

    def test_blue_violet_is_a_hair_colour(self):
        self.set_colour("blue-violet")
        self.assertValid("  hair_texture: straight")

    def test_purple_red_is_an_eye_colour(self):
        eyes = next(line for line in self.base.splitlines() if line.startswith("  eye_colour:"))
        self.base = self.base.replace(eyes, "  eye_colour: purple-red", 1)
        self.assertValid("  hair_texture: straight")

    # invalid
    def test_multicolour_requires_hair_colours(self):
        self.set_colour("multicolour")
        self.assertInvalid("  hair_texture: straight", "hair_colours")

    def test_multicolour_needs_at_least_two_colours(self):
        self.set_colour("multicolour")
        self.assertInvalid("  hair_colours: [pink]", "too short")

    def test_hair_colours_must_be_unique(self):
        self.set_colour("multicolour")
        self.assertInvalid("  hair_colours: [pink, pink]", "non-unique")

    def test_hair_colours_items_cannot_be_multicolour(self):
        self.set_colour("multicolour")
        self.assertInvalid("  hair_colours: [pink, multicolour]", "multicolour")

    def test_hair_colours_items_must_be_known_colours(self):
        self.set_colour("multicolour")
        self.assertInvalid("  hair_colours: [pink, chartreuse]", "chartreuse")

    def test_hair_colours_invalid_without_multicolour(self):
        self.assertInvalid("  hair_colours: [black, pink]", "should not be valid")

    def test_hair_colours_invalid_when_hair_colour_is_null(self):
        self.set_colour("null")
        self.assertInvalid("  hair_colours: [black, pink]", "should not be valid")

    def test_accent_placement_must_be_known(self):
        self.assertInvalid("  hair_accents: [{colour: pink, placement: bangs}]", "bangs")

    def test_accent_colour_must_be_known(self):
        self.assertInvalid("  hair_accents: [{colour: chartreuse, placement: tips}]", "chartreuse")

    def test_accent_colour_cannot_be_multicolour(self):
        self.assertInvalid("  hair_accents: [{colour: multicolour, placement: tips}]", "multicolour")

    def test_accent_requires_placement(self):
        self.assertInvalid("  hair_accents: [{colour: pink}]", "placement")

    def test_accent_requires_colour(self):
        self.assertInvalid("  hair_accents: [{placement: tips}]", "colour")

    def test_accent_rejects_unknown_keys(self):
        self.assertInvalid("  hair_accents: [{colour: pink, placement: tips, width: thin}]", "width")

    def test_empty_accents_list_is_invalid(self):
        self.assertInvalid("  hair_accents: []", "non-empty")


if __name__ == "__main__":
    unittest.main()
