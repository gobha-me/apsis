"""Keep public tooling guides independent of internal host setup."""

import re
import unittest
from pathlib import Path

DOCS = Path(__file__).resolve().parents[1] / "docs"
HOST_DETAILS = re.compile(
    r"\bD\d+\b|/tmp/[^\s`]+\.lock\b|\bheavy[-_](?:run|work)\b|\bagent[-_]mutate\b"
)


class ToolingDocsTests(unittest.TestCase):
    def test_guides_do_not_require_internal_host_setup(self):
        for name in (
            "sim-tooling.md",
            "world-wide-gate.md",
            "rescue-debt-sampler.md",
            "balance-lever-sweeps.md",
            "balance-tooling.md",
            "shipyard-analysis.md",
        ):
            with self.subTest(guide=name):
                guide = (DOCS / name).read_text(encoding="utf-8")
                self.assertEqual(HOST_DETAILS.findall(guide), [])
