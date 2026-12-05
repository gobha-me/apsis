"""Protect the #99 design decision, not the pending hold implementation.

The design doc is the deliverable in PR #135. These checks cover its normative
equations, release boundaries and cross-references; they do not imply that
declared holds, handcarry or dry-mass range are already implemented.
"""

import json
import re
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]


class HoldDesignContractTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.design = (ROOT / "docs/design/DESIGN-DOC.md").read_text(encoding="utf-8")
        cls.rules = json.loads(
            (ROOT / "shipyard/rules/apsis-rules-v4.json").read_text(encoding="utf-8")
        )

    def section(self, anchor):
        # Use the stable section IDs, rather than mutable heading numbers.
        matches = list(
            re.finditer(
                rf"^#+ [^\n]*\{{#{re.escape(anchor)}\}}[^\n]*\n",
                self.design,
                re.MULTILINE,
            )
        )
        self.assertEqual(len(matches), 1, f"Expected one section with ID {anchor}")
        tail = self.design[matches[0].end() :]
        return " ".join(
            re.split(r"^#+ ", tail, maxsplit=1, flags=re.MULTILINE)[0].split()
        )

    def test_capacity_contract_uses_distinct_physical_modules_and_separate_totals(self):
        hold = self.section("apsis.ships.hold-formula")
        # Q2 and the overlapping-declaration ruling in #99. Keep the math
        # explicit: area, declaration count and hand-carry must not add units.
        for equation in (
            "C(H) = sum(cargo(m) for m in M(H))",
            "C_hid(H) = sum(hidden(m) for m in M(H))",
            "C(H) + C_hid(H)",
        ):
            with self.subTest(equation=equation):
                self.assertIn(f"`{equation}`", hold)
        self.assertIn("distinct physical cargo modules", hold)
        self.assertIn("across decks", hold)
        self.assertRegex(
            hold, r"Empty deck space,.*?hand-carried items contribute zero"
        )
        self.assertIn("whether or not declared in a hold", hold)
        self.assertIn("allocation cannot use that module twice", hold)
        self.assertIn("cargo units and jobs taken, not cargo tonnage", hold)

    def test_mass_contract_includes_hidden_load_once_and_matches_v4_constant(self):
        hold = self.section("apsis.ships.hold-formula")
        for equation in (
            "sum(partMass(m) for m in M(H))",
            "(loadedOrdinaryUnits + loadedHiddenUnits) * cargoMassPerUnit",
            "f * (C(H) + C_hid(H)) * cargoMassPerUnit",
            (
                "sum(partMass(m) for m in M(H)) + "
                "(loadedOrdinaryUnits + loadedHiddenUnits) * cargoMassPerUnit"
            ),
        ):
            with self.subTest(equation=equation):
                self.assertIn(f"`{equation}`", hold)
        self.assertIn("declaration adds no separate dry mass", hold)
        self.assertIn("without duplicate modules", hold)
        match = re.search(r"`cargoMassPerUnit = ([0-9.]+)`", hold)
        self.assertIsNotNone(match, "Document the active v4 mass per cargo unit")
        self.assertEqual(
            float(match.group(1)), self.rules["performance"]["cargoMassPerUnit"]
        )
        self.assertIn(
            "loaded mass = dry mass + cargo load mass + jump fuel mass "
            "+ sublight fuel mass + carried craft load mass",
            hold,
        )

    def test_dry_mass_range_is_consistent_in_rules_and_glossary(self):
        hold = self.section("apsis.ships.hold-formula")
        self.assertIn("space range to use **dry mass**, not loaded mass", hold)
        self.assertIn(
            "effective range = rating × reference mass (100) ÷ ship dry mass",
            self.section("apsis.jumps.units"),
        )
        self.assertIn(
            "drive rating × reference mass ÷ ship dry mass",
            self.section("apsis.glossary"),
        )

    def test_handcarry_and_smuggling_are_scoped_to_the_approved_releases(self):
        hold = self.section("apsis.ships.hold-formula")
        self.assertRegex(hold, r"In 0\.5 `handGoods = 0`, `handNotes = 1`")
        self.assertRegex(hold, r"In 0\.7 `handGoods = 2`")
        self.assertIn("Hand-carried goods are always visible to scans", hold)
        self.assertIn("never count toward `C` or `C_hid`", hold)
        self.assertIn("Special holds arrive in 0.7; the sole kind is `smuggling`", hold)
        self.assertIn("within its module-derived `hiddenCapacity`", hold)
        self.assertIn(
            "Ship 0.5 with `handcarry` off unless the ON/OFF comparison after #102",
            hold,
        )
        for gate in ("smuggler ≥ 1.50×", "zero calm strandings", "reckless below"):
            with self.subTest(gate=gate):
                self.assertIn(gate, hold)
        self.assertIn("leaves every gate value unchanged", hold)
        self.assertIn("Parity is pending", hold)
        self.assertIn("#99 remains the implementation issue", hold)


if __name__ == "__main__":
    unittest.main()
