"""Read-only report planning, response checks, and optional native integration."""

import copy
import csv
import importlib.util
import io
import json
import os
import subprocess
import sys
import tempfile
import unittest
from contextlib import redirect_stderr, redirect_stdout
from pathlib import Path
from unittest.mock import patch

ROOT = Path(__file__).resolve().parents[1]
SPEC = importlib.util.spec_from_file_location(
    "shipyard_report", ROOT / "tools/shipyard_report.py"
)
report = importlib.util.module_from_spec(SPEC)
SPEC.loader.exec_module(report)
FIXTURES = ROOT / "shipyard/fixtures/v3"
SKIFF = FIXTURES / "apsis-skiff-definition-v3.json"
RULES = ROOT / "shipyard/rules/apsis-rules-v4.json"
SCHEMAS = ROOT / "shipyard/schemas"


def response():
    return {
        "schema": "apsis-shipyard-result-v1",
        "operation": "validate",
        "pass": True,
        "status": "PASS",
        "rulesVersion": 4,
        "rulesSha256": report.digest(RULES.read_bytes()),
        "issues": [],
        "data": {
            "structuralPass": True,
            "checks": {"crewRoutes": True, "approachClearance": True},
            "definition": {
                "validation": {"ready": None, "jumpReady": None, "issues": []},
                "derived": {
                    "cost": 100,
                    "dryMass": 8,
                    "currentMass": 10,
                    "cargo": 3,
                    "fuel": 2,
                },
            },
            "migration": {
                "sourceVersion": 3,
                "targetVersion": 4,
                "rulesIdentityChanged": True,
                "changes": ["Migrated definition"],
            },
        },
    }


class ReportPlanningTests(unittest.TestCase):
    def test_grid_is_cartesian_and_does_not_modify_source(self):
        before = SKIFF.read_bytes()
        axes = report.parse_axes(
            ["/blueprint/loads/cargo=[0,0.5,1]", "/blueprint/loads/sublightFuel=[0,1]"]
        )
        sources, cases = report.plan([SKIFF], axes)
        self.assertEqual(6, len(cases))
        self.assertEqual(list(range(6)), [case["id"] for case in cases])
        self.assertEqual(before, SKIFF.read_bytes())
        self.assertEqual(report.digest(before), sources[0]["sha256"])
        self.assertEqual(6, len({case["candidateSha256"] for case in cases}))
        self.assertEqual(
            {"/blueprint/loads/cargo": 1, "/blueprint/loads/sublightFuel": 1},
            cases[-1]["overrides"],
        )

    def test_no_axis_means_one_measurement_per_source(self):
        _, cases = report.plan([SKIFF, SKIFF], [])
        self.assertEqual(2, len(cases))
        self.assertEqual(cases[0]["input"], cases[1]["input"])

    def test_bounded_plan_and_input(self):
        with self.assertRaisesRegex(report.ReportError, "64"):
            report.plan([SKIFF] * 65, [])
        with self.assertRaisesRegex(report.ReportError, "64"):
            report.plan([SKIFF] * 33, report.parse_axes(["/blueprint/budget=[1,2]"]))
        with tempfile.TemporaryDirectory() as directory:
            path = Path(directory) / "large.json"
            path.write_bytes(b" " * (report.MAX_BYTES + 1))
            with self.assertRaisesRegex(report.ReportError, "8 MiB"):
                report.plan([path], [])

    def test_axes_reject_missing_cache_collection_and_noncanonical_array_fields(self):
        for pointer in (
            "/blueprint/noSuchField",
            "/derived/cost",
            "/rules/version",
            "/blueprint/decks",
            "/blueprint/decks/-1/name",
            "/blueprint/decks/00/name",
            "/blueprint/~3",
        ):
            with self.subTest(pointer=pointer), self.assertRaises(report.ReportError):
                report.plan([SKIFF], [(pointer, [0])])

    def test_axis_syntax_and_strict_json(self):
        for value in (
            "/x=[]",
            "/x=[1,1]",
            "/x=[{}]",
            "/x=[NaN]",
            "/x=[1e999]",
            "x=[1]",
            "/x=3",
            "/x",
        ):
            with self.subTest(value=value), self.assertRaises(ValueError):
                report.parse_axes([value])
        with self.assertRaises(report.ReportError):
            report.parse_axes(["/x=[1]", "/x=[2]"])
        with self.assertRaises(report.ReportError):
            report.strict_json('{"a":1,"a":2}')

    def test_equivalent_numeric_axis_values_rejected_before_output_creation(self):
        with tempfile.TemporaryDirectory() as directory:
            for index, values in enumerate(
                ("[1,1.0]", "[0,-0.0]", "[1e0,1]", "[1.5,1.50]")
            ):
                with (
                    self.subTest(values=values),
                    redirect_stderr(io.StringIO()) as errors,
                ):
                    output = Path(directory) / f"plan-{index}"
                    result = report.main(
                        [
                            str(SKIFF),
                            "--axis",
                            f"/blueprint/loads/cargo={values}",
                            "--output",
                            str(output),
                            "--dry-run",
                        ]
                    )
                    self.assertEqual(2, result)
                    self.assertIn("duplicate values in an axis", errors.getvalue())
                    self.assertFalse(output.exists())

    def test_distinct_numeric_and_other_scalar_axis_values_remain_separate(self):
        pointer = "/blueprint/loads/cargo"
        axes = report.parse_axes(
            [
                f'{pointer}=[1,1.5,"1",true,0,false,null,9007199254740993,9007199254740992.0]'
            ]
        )
        _, cases = report.plan([SKIFF], axes)
        expected = [
            1,
            1.5,
            "1",
            True,
            0,
            False,
            None,
            9007199254740993,
            9007199254740992.0,
        ]
        self.assertEqual(len(expected), len(cases))
        self.assertEqual(
            len(expected), len({case["candidateSha256"] for case in cases})
        )
        for case, value in zip(cases, expected, strict=True):
            with self.subTest(value=value):
                override = case["overrides"][pointer]
                candidate = json.loads(case["input"])["blueprint"]["loads"]["cargo"]
                self.assertIs(type(override), type(value))
                self.assertEqual(value, override)
                self.assertIs(type(candidate), type(value))
                self.assertEqual(value, candidate)

    def test_pointer_escapes_and_raw_blueprint(self):
        source = {"a/b": {"~": 1}, "decks": [{"name": "deck"}]}
        target, key = report.location(source, "/a~1b/~0")
        self.assertEqual(1, target[key])
        target, key = report.location(source, "/decks/0/name")
        self.assertEqual("deck", target[key])

    def test_dry_run_does_not_require_driver_or_run_process(self):
        with (
            tempfile.TemporaryDirectory() as directory,
            patch.object(report.subprocess, "run") as run,
        ):
            output = Path(directory) / "plan"
            with redirect_stdout(io.StringIO()):
                result = report.main(
                    [
                        str(SKIFF),
                        "--driver",
                        "/nonexistent/adapter",
                        "--output",
                        str(output),
                        "--dry-run",
                    ]
                )
            self.assertEqual(0, result)
            run.assert_not_called()
            manifest = json.loads((output / "manifest.json").read_text())
            self.assertEqual("planned", manifest["status"])
            self.assertEqual({output / "manifest.json"}, set(output.iterdir()))
            self.assertEqual(str(RULES.resolve()), manifest["rules"])
            self.assertEqual(manifest["rules"], manifest["command"][2])
            self.assertEqual(report.digest(RULES.read_bytes()), manifest["rulesSha256"])
            self.assertNotIn("input", manifest["cases"][0])
            with redirect_stderr(io.StringIO()):
                self.assertEqual(
                    2, report.main([str(SKIFF), "--output", str(output), "--dry-run"])
                )

    def test_response_rejects_wrong_identity_skipped_checks_and_false_readiness(self):
        baseline = response()
        _, cases = report.plan([SKIFF], [])
        variations = [
            ("rulesSha256", "wrong"),
            ("pass", 1),
            ("status", "FAIL"),
            ("issues", None),
            ("rulesVersion", 4.0),
            ("data", None),
        ]
        for field, value in variations:
            changed = copy.deepcopy(baseline)
            changed[field] = value
            with self.subTest(field=field), self.assertRaises(report.ReportError):
                report.summarize(cases[0], changed, baseline["rulesSha256"])
        for change in (
            "checks",
            "integer_checks",
            "readiness",
            "error",
            "totals",
            "issue_severity",
            "fail_without_errors",
        ):
            changed = copy.deepcopy(baseline)
            if change == "checks":
                changed["data"]["checks"]["crewRoutes"] = False
            elif change == "integer_checks":
                changed["data"]["checks"]["crewRoutes"] = 1
            elif change == "totals":
                changed["data"]["definition"]["derived"]["currentMass"] = "10"
            elif change == "issue_severity":
                changed["issues"] = [
                    {
                        "code": "bad",
                        "severity": "unknown",
                        "path": "",
                        "message": "bad",
                        "details": {},
                    }
                ]
            elif change == "fail_without_errors":
                changed["pass"] = False
                changed["status"] = "FAIL"
                changed["data"] = None
            elif change == "readiness":
                changed["data"]["definition"]["validation"]["ready"] = True
            else:
                changed["issues"] = [
                    {"code": "bad", "severity": "error", "path": "", "message": "bad"}
                ]
            with self.subTest(change=change), self.assertRaises(report.ReportError):
                report.summarize(cases[0], changed, baseline["rulesSha256"])

    def test_completed_report_uses_native_result_totals_and_explicit_provenance(self):
        with tempfile.TemporaryDirectory() as directory:
            driver = Path(directory) / "adapter"
            driver.write_bytes(b"fake test adapter")
            output = Path(directory) / "report"
            baseline = response()
            completed = subprocess.CompletedProcess(
                [], 0, json.dumps(baseline).encode(), b""
            )
            with (
                patch.object(report.subprocess, "run", return_value=completed) as run,
                redirect_stdout(io.StringIO()),
            ):
                self.assertEqual(
                    0,
                    report.main(
                        [str(SKIFF), "--driver", str(driver), "--output", str(output)]
                    ),
                )
            self.assertEqual(1, run.call_count)
            data = json.loads((output / "results.json").read_text())
            self.assertIsNone(data["cases"][0]["ready"])
            self.assertIsNone(data["cases"][0]["jumpReady"])
            self.assertEqual(100, data["cases"][0]["totals"]["cost"])
            self.assertEqual(
                baseline["data"]["migration"], data["cases"][0]["migration"]
            )
            manifest = json.loads((output / "manifest.json").read_text())
            self.assertEqual("completed", manifest["status"])
            self.assertEqual(str(driver.resolve()), manifest["driver"])
            self.assertEqual(manifest["command"], run.call_args.args[0])
            self.assertFalse(Path(manifest["command"][0]).exists())
            self.assertEqual(
                report.digest(driver.read_bytes()), manifest["driverSha256"]
            )
            self.assertTrue(manifest["schemas"])
            with (output / "results.csv").open(newline="") as stream:
                rows = list(csv.DictReader(stream))
            self.assertEqual("100", rows[0]["cost"])
            self.assertIn("does not certify", (output / "report.md").read_text())

    def test_campaign_uses_manifest_driver_bytes_after_original_is_replaced(self):
        with tempfile.TemporaryDirectory() as directory:
            root = Path(directory)
            driver = root / "adapter"
            initial = b"initial adapter"
            replacement = root / "rebuilt-adapter"
            rebuilt = b"rebuilt adapter"
            driver.write_bytes(initial)
            replacement.write_bytes(rebuilt)
            output = root / "report"
            observed = []

            def run_adapter(command, **kwargs):
                observed.append(Path(command[0]).read_bytes())
                if len(observed) == 1:
                    replacement.replace(driver)
                return subprocess.CompletedProcess(
                    [], 0, json.dumps(response()).encode(), b""
                )

            with (
                patch.object(report.subprocess, "run", side_effect=run_adapter),
                redirect_stdout(io.StringIO()),
                redirect_stderr(io.StringIO()) as stderr,
            ):
                status = report.main(
                    [
                        str(SKIFF),
                        str(SKIFF),
                        "--driver",
                        str(driver),
                        "--output",
                        str(output),
                    ]
                )
            self.assertEqual(0, status, stderr.getvalue())
            self.assertEqual(rebuilt, driver.read_bytes())
            self.assertEqual([initial, initial], observed)
            manifest = json.loads((output / "manifest.json").read_text())
            self.assertEqual("completed", manifest["status"])
            self.assertEqual(report.digest(initial), manifest["driverSha256"])

    def test_campaign_validates_with_manifest_schema_bytes(self):
        with tempfile.TemporaryDirectory() as directory:
            root = Path(directory)
            schemas = root / "schemas"
            schemas.mkdir()
            schema = schemas / "blueprint.schema.json"
            initial = b"{}\n"
            schema.write_bytes(initial)
            (schemas / "notes.json").write_bytes(b"unrelated")
            (schemas / "archive.json").mkdir()
            (schemas / "archive.schema.json").mkdir()
            driver = root / "adapter"
            driver.write_bytes(b"fake test adapter")
            output = root / "report"
            observed = []

            def run_adapter(command, **kwargs):
                adapter_schemas = Path(command[1])
                observed.append(
                    {path.name: path.read_bytes() for path in adapter_schemas.iterdir()}
                )
                schema.write_bytes(initial + b"\n")
                return subprocess.CompletedProcess(
                    [], 0, json.dumps(response()).encode(), b""
                )

            with (
                patch.object(report.subprocess, "run", side_effect=run_adapter),
                redirect_stdout(io.StringIO()),
                redirect_stderr(io.StringIO()) as stderr,
            ):
                status = report.main(
                    [
                        str(SKIFF),
                        str(SKIFF),
                        "--driver",
                        str(driver),
                        "--schemas",
                        str(schemas),
                        "--output",
                        str(output),
                    ]
                )
            self.assertEqual(0, status, stderr.getvalue())
            self.assertEqual(initial + b"\n", schema.read_bytes())
            self.assertEqual([{schema.name: initial}] * 2, observed)
            manifest = json.loads((output / "manifest.json").read_text())
            self.assertEqual("completed", manifest["status"])
            self.assertEqual(str(schemas.resolve()), manifest["schemaDirectory"])
            self.assertFalse(Path(manifest["command"][1]).exists())
            self.assertEqual({schema.name: report.digest(initial)}, manifest["schemas"])
            self.assertEqual(2, manifest["summary"]["structuralPass"])

    def test_campaign_uses_manifest_rules_bytes_after_original_is_replaced(self):
        with tempfile.TemporaryDirectory() as directory:
            root = Path(directory)
            rules = root / "active rules.json"
            initial = RULES.read_bytes()
            replacement = root / "updated-rules.json"
            updated = initial + b"\n"
            rules.write_bytes(initial)
            replacement.write_bytes(updated)
            driver = root / "adapter"
            driver.write_bytes(b"fake test adapter")
            output = root / "report"
            observed = []
            commands = []

            def run_adapter(command, **kwargs):
                commands.append(list(command))
                actual = Path(command[2]).read_bytes()
                observed.append(actual)
                if len(observed) == 1:
                    replacement.replace(rules)
                result = response()
                result["rulesSha256"] = report.digest(actual)
                return subprocess.CompletedProcess(
                    [], 0, json.dumps(result).encode(), b""
                )

            with (
                patch.object(report.subprocess, "run", side_effect=run_adapter),
                redirect_stdout(io.StringIO()),
                redirect_stderr(io.StringIO()) as stderr,
            ):
                status = report.main(
                    [
                        str(SKIFF),
                        str(SKIFF),
                        "--driver",
                        str(driver),
                        "--rules",
                        str(rules),
                        "--output",
                        str(output),
                    ]
                )
            self.assertEqual(0, status, stderr.getvalue())
            self.assertEqual(updated, rules.read_bytes())
            self.assertEqual([initial, initial], observed)
            manifest = json.loads((output / "manifest.json").read_text())
            self.assertEqual("completed", manifest["status"])
            self.assertEqual(str(rules.resolve()), manifest["rules"])
            self.assertEqual(report.digest(initial), manifest["rulesSha256"])
            self.assertEqual([manifest["command"]] * 2, commands)
            self.assertNotEqual(manifest["rules"], manifest["command"][2])
            self.assertFalse(Path(manifest["command"][2]).exists())
            self.assertEqual(2, manifest["summary"]["structuralPass"])
            self.assertEqual(
                {"manifest.json", "results.json", "results.csv", "report.md"},
                {path.name for path in output.iterdir()},
            )

    def test_adapter_failures_record_failed_manifest(self):
        timeout = 1.25
        valid_stdout = json.dumps(response()).encode()
        for outcome, diagnostic in (
            (
                subprocess.CompletedProcess([], 2, valid_stdout, b"bad rules"),
                "case 0: adapter exited 2: bad rules",
            ),
            (subprocess.CompletedProcess([], 0, b"not json", b""), "Expecting value"),
            (
                subprocess.CompletedProcess(
                    [],
                    0,
                    json.dumps({**response(), "rulesSha256": "wrong"}).encode(),
                    b"",
                ),
                "adapter result identity/status mismatch",
            ),
            (
                subprocess.TimeoutExpired("adapter", timeout),
                f"timed out after {timeout} seconds",
            ),
        ):
            with (
                self.subTest(diagnostic=diagnostic),
                tempfile.TemporaryDirectory() as directory,
            ):
                driver = Path(directory) / "adapter"
                driver.write_bytes(b"fake")
                output = Path(directory) / "report"
                kwargs = (
                    {"side_effect": outcome}
                    if isinstance(outcome, Exception)
                    else {"return_value": outcome}
                )
                with (
                    patch.object(report.subprocess, "run", **kwargs) as run,
                    redirect_stderr(io.StringIO()) as stderr,
                ):
                    self.assertEqual(
                        2,
                        report.main(
                            [
                                str(SKIFF),
                                "--driver",
                                str(driver),
                                "--output",
                                str(output),
                                "--timeout",
                                str(timeout),
                            ]
                        ),
                    )
                self.assertEqual(timeout, run.call_args.kwargs["timeout"])
                manifest = json.loads((output / "manifest.json").read_text())
                self.assertEqual("failed", manifest["status"])
                self.assertIn(diagnostic, manifest["error"])
                self.assertEqual(
                    f"shipyard-report: {manifest['error']}\n", stderr.getvalue()
                )
                self.assertFalse((output / "results.json").exists())

    def test_invalid_adapter_evidence_records_failed_manifest(self):
        passed = response()
        failed = {
            **passed,
            "pass": False,
            "status": "FAIL",
            "data": None,
            "issues": [
                {
                    "code": "invalid_json",
                    "severity": "error",
                    "path": "",
                    "message": "Invalid JSON",
                    "details": {},
                }
            ],
        }
        missing = object()
        validation_path = ("data", "definition", "validation")
        migration_path = ("data", "migration")
        for path, replacement, diagnostic in (
            (("data",), missing, "missing data"),
            ((*validation_path, "ready"), missing, "readiness"),
            ((*validation_path, "jumpReady"), missing, "readiness"),
            (migration_path, missing, "migration"),
            (migration_path, "migrated", "migration"),
            ((*migration_path, "sourceVersion"), True, "migration"),
            ((*migration_path, "targetVersion"), 4.0, "migration"),
            ((*migration_path, "rulesIdentityChanged"), 1, "migration"),
            ((*migration_path, "changes"), "migrated", "migration"),
            ((*migration_path, "changes"), ["migrated", 1], "migration"),
        ):
            with (
                self.subTest(path=path, replacement=replacement),
                tempfile.TemporaryDirectory() as directory,
            ):
                changed = copy.deepcopy(failed if path == ("data",) else passed)
                parent = changed
                for field in path[:-1]:
                    parent = parent[field]
                if replacement is missing:
                    del parent[path[-1]]
                else:
                    parent[path[-1]] = replacement
                completed = subprocess.CompletedProcess(
                    [], 0, json.dumps(changed).encode(), b""
                )
                driver = Path(directory) / "adapter"
                driver.write_bytes(b"fake")
                output = Path(directory) / "report"
                with (
                    patch.object(report.subprocess, "run", return_value=completed),
                    redirect_stdout(io.StringIO()),
                    redirect_stderr(io.StringIO()),
                ):
                    status = report.main(
                        [str(SKIFF), "--driver", str(driver), "--output", str(output)]
                    )
                self.assertEqual(2, status)
                manifest = json.loads((output / "manifest.json").read_text())
                self.assertEqual("failed", manifest["status"])
                self.assertIn(diagnostic, manifest["error"])
                self.assertFalse((output / "results.json").exists())

    def test_report_rejects_contradictory_migration_versions(self):
        for source_version, target_version, passed in (
            (4, 4, True),
            (0, 4, True),
            (3, 3, True),
            (4, 4, False),
            (3, 3, False),
        ):
            with (
                self.subTest(
                    source=source_version, target=target_version, passed=passed
                ),
                tempfile.TemporaryDirectory() as directory,
            ):
                changed = response()
                changed["data"]["migration"]["sourceVersion"] = source_version
                changed["data"]["migration"]["targetVersion"] = target_version
                if not passed:
                    changed["pass"] = changed["data"]["structuralPass"] = False
                    changed["status"] = "FAIL"
                    issues = [
                        {
                            "code": "missing_airlock",
                            "severity": "error",
                            "path": "",
                            "message": "Missing airlock",
                            "details": {},
                        }
                    ]
                    changed["issues"] = issues
                    changed["data"]["definition"]["validation"].update(
                        ready=False, issues=issues
                    )
                driver = Path(directory) / "adapter"
                driver.write_bytes(b"fake")
                output = Path(directory) / "report"
                with (
                    patch.object(
                        report.subprocess,
                        "run",
                        return_value=subprocess.CompletedProcess(
                            [], 0, json.dumps(changed).encode(), b""
                        ),
                    ),
                    redirect_stdout(io.StringIO()),
                    redirect_stderr(io.StringIO()),
                ):
                    self.assertEqual(
                        2,
                        report.main(
                            [
                                str(SKIFF),
                                "--driver",
                                str(driver),
                                "--output",
                                str(output),
                            ]
                        ),
                    )
                manifest = json.loads((output / "manifest.json").read_text())
                self.assertEqual("failed", manifest["status"])
                self.assertIn("migration", manifest["error"])
                self.assertEqual({output / "manifest.json"}, set(output.iterdir()))

    def test_report_accepts_matching_migration_versions_for_each_candidate(self):
        # The mocked adapter supplies definition data independently of the source
        # shape; the report owns only the top-level version consistency check.
        candidates = [
            (b"\xef\xbb\xbf" + SKIFF.read_bytes(), 3, True),
            (json.dumps(json.loads(SKIFF.read_bytes())["blueprint"]).encode(), 3, True),
            (b'{"schema":"apsis-ship-definition-v4","blueprint":{}}', 4, True),
            (b'{"schema":"apsis-shipyard-v4"}', 4, True),
            (b"not json", None, False),
            (b"[]", None, False),
        ]
        with tempfile.TemporaryDirectory() as directory:
            root = Path(directory)
            driver = root / "adapter"
            driver.write_bytes(b"fake")
            paths = []
            outcomes = []
            for index, (raw, version, passed) in enumerate(candidates):
                source = root / f"source-{index}.json"
                source.write_bytes(raw)
                paths.append(str(source))
                result = response()
                if passed:
                    result["data"]["migration"]["sourceVersion"] = version
                else:
                    result.update(
                        {
                            "pass": False,
                            "status": "FAIL",
                            "data": None,
                            "issues": [
                                {
                                    "code": "invalid_json",
                                    "severity": "error",
                                    "path": "",
                                    "message": "Invalid definition",
                                    "details": {},
                                }
                            ],
                        }
                    )
                outcomes.append(
                    subprocess.CompletedProcess([], 0, json.dumps(result).encode(), b"")
                )
            output = root / "report"
            with (
                patch.object(report.subprocess, "run", side_effect=outcomes),
                redirect_stdout(io.StringIO()),
            ):
                self.assertEqual(
                    0,
                    report.main(
                        [*paths, "--driver", str(driver), "--output", str(output)]
                    ),
                )
            manifest = json.loads((output / "manifest.json").read_text())
            self.assertEqual("completed", manifest["status"])
            rows = json.loads((output / "results.json").read_text())["cases"]
            for row, (_, version, passed) in zip(rows, candidates, strict=True):
                self.assertEqual(passed, row["structuralPass"])
                if passed:
                    self.assertEqual(version, row["migration"]["sourceVersion"])
                    self.assertEqual(4, row["migration"]["targetVersion"])
                else:
                    self.assertIsNone(row["migration"])

    def test_report_rejects_definition_data_for_unrecognized_candidate_schema(self):
        for raw in (
            b"not json",
            b"[]",
            b'{"schema":[]}',
            b'{"schema":"apsis-shipyard-v2"}',
        ):
            with (
                self.subTest(raw=raw),
                tempfile.TemporaryDirectory() as directory,
            ):
                root = Path(directory)
                driver = root / "adapter"
                driver.write_bytes(b"fake")
                source = root / "candidate.json"
                source.write_bytes(raw)
                output = root / "report"
                with (
                    patch.object(
                        report.subprocess,
                        "run",
                        return_value=subprocess.CompletedProcess(
                            [], 0, json.dumps(response()).encode(), b""
                        ),
                    ),
                    redirect_stdout(io.StringIO()),
                    redirect_stderr(io.StringIO()),
                ):
                    self.assertEqual(
                        2,
                        report.main(
                            [
                                str(source),
                                "--driver",
                                str(driver),
                                "--output",
                                str(output),
                            ]
                        ),
                    )
                manifest = json.loads((output / "manifest.json").read_text())
                self.assertEqual("failed", manifest["status"])
                self.assertIn("migration", manifest["error"])
                self.assertEqual({output / "manifest.json"}, set(output.iterdir()))

    def test_markdown_escapes_untrusted_names(self):
        self.assertEqual(
            "&lt;script&gt;&#124;&#96; line", report.markdown_text("<script>|`\nline")
        )


@unittest.skipUnless(
    os.environ.get("APSIS_SHIPYARD_VALIDATE"),
    "set APSIS_SHIPYARD_VALIDATE to native adapter",
)
class NativeReportTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.driver = Path(os.environ["APSIS_SHIPYARD_VALIDATE"]).resolve()

    def invoke(self, source=None, rules=RULES, *, stdin=None, stdout=subprocess.PIPE):
        return subprocess.run(
            [str(self.driver), str(SCHEMAS), str(rules)],
            input=source,
            stdin=stdin,
            stdout=stdout,
            stderr=subprocess.PIPE,
            timeout=30,
            check=False,
        )

    def run_report(self, output, *arguments):
        completed = subprocess.run(
            [
                sys.executable,
                str(ROOT / "tools/shipyard_report.py"),
                *map(str, arguments),
                "--driver",
                str(self.driver),
                "--output",
                str(output),
            ],
            capture_output=True,
            timeout=30,
            check=False,
        )
        self.assertEqual(0, completed.returncode, completed.stderr)
        manifest = json.loads((output / "manifest.json").read_text())
        self.assertEqual("completed", manifest["status"])
        results = json.loads((output / "results.json").read_text())
        self.assertEqual(results["summary"], manifest["summary"])
        return results

    def test_canonical_corpus_uses_existing_validator(self):
        results = {}
        for path in sorted(FIXTURES.glob("*definition-v3.json")):
            completed = self.invoke(path.read_bytes())
            self.assertEqual(0, completed.returncode, completed.stderr)
            value = json.loads(completed.stdout)
            results[path.name] = value["pass"]
            self.assertEqual(report.digest(RULES.read_bytes()), value["rulesSha256"])
            self.assertIsNone(value["data"]["definition"]["validation"]["jumpReady"])
        self.assertEqual(4, sum(results.values()))
        self.assertFalse(results["apsis-rustbucket-definition-v3.json"])

    def test_invalid_definition_is_a_measurement_but_invalid_rules_are_operational_failure(
        self,
    ):
        completed = self.invoke(b"not json")
        self.assertEqual(0, completed.returncode)
        self.assertFalse(json.loads(completed.stdout)["pass"])
        self.assertIsNone(json.loads(completed.stdout)["data"])
        completed = self.invoke(SKIFF.read_bytes(), SKIFF)
        self.assertEqual(2, completed.returncode)
        self.assertEqual("rules_loading", json.loads(completed.stderr)["error"])

    @unittest.skipUnless(os.name == "posix", "requires POSIX descriptors")
    def test_adapter_distinguishes_failed_stdin_read_from_empty_input(self):
        empty = self.invoke(b"")
        self.assertEqual(0, empty.returncode, empty.stderr)
        result = json.loads(empty.stdout)
        self.assertEqual("FAIL", result["status"])
        self.assertEqual(
            ["invalid_json"], [issue["code"] for issue in result["issues"]]
        )

        descriptor = os.open(SCHEMAS, os.O_RDONLY)
        try:
            directory = self.invoke(stdin=descriptor)
        finally:
            os.close(descriptor)
        closed = subprocess.run(
            [
                "sh",
                "-c",
                'exec "$@" <&-',
                "sh",
                *map(str, (self.driver, SCHEMAS, RULES)),
            ],
            capture_output=True,
            timeout=30,
            check=False,
        )
        for input_kind, failed in (("directory", directory), ("closed", closed)):
            with self.subTest(input_kind=input_kind):
                self.assertEqual(2, failed.returncode)
                self.assertEqual(b"", failed.stdout)
                self.assertEqual(
                    {"error": "adapter_error", "message": "stdin read failed"},
                    json.loads(failed.stderr),
                )

    @unittest.skipUnless(Path("/dev/full").exists(), "requires /dev/full")
    def test_adapter_reports_failed_stdout_write(self):
        with Path("/dev/full").open("wb") as stdout:
            completed = self.invoke(b"not json", stdout=stdout)

        self.assertEqual(2, completed.returncode)
        self.assertEqual(
            {"error": "adapter_error", "message": "stdout write failed"},
            json.loads(completed.stderr),
        )

    @unittest.skipUnless(os.name == "posix", "requires POSIX pipes")
    def test_adapter_reports_broken_stdout_pipe(self):
        read_fd, write_fd = os.pipe()
        os.close(read_fd)
        with os.fdopen(write_fd, "wb") as stdout:
            completed = self.invoke(b"not json", stdout=stdout)

        self.assertEqual(2, completed.returncode)
        self.assertEqual("stdout write failed", json.loads(completed.stderr)["message"])

    def test_report_corpus_measures_original_source_bytes(self):
        sources = {
            "bom.json": b"\xef\xbb\xbf" + SKIFF.read_bytes(),
            "malformed.json": b"not json",
            "array.json": b"[]",
        }
        with tempfile.TemporaryDirectory() as directory:
            paths = []
            for name, raw in sources.items():
                source = Path(directory) / name
                source.write_bytes(raw)
                paths.append(source)
            results = self.run_report(Path(directory) / "corpus", *paths)
        cases = results["cases"]
        self.assertEqual(["PASS", "FAIL", "FAIL"], [case["status"] for case in cases])
        for case, raw in zip(cases, sources.values(), strict=True):
            self.assertEqual(report.digest(raw), case["sourceSha256"])
            self.assertEqual(report.digest(raw), case["candidateSha256"])
        self.assertEqual(
            ["invalid_json"], [issue["code"] for issue in cases[1]["issues"]]
        )
        self.assertEqual(
            ["unsupported_schema"], [issue["code"] for issue in cases[2]["issues"]]
        )

    def test_report_migration_versions_follow_raw_and_wrapped_candidates(self):
        source_v3 = json.loads(SKIFF.read_bytes())
        completed = self.invoke(SKIFF.read_bytes())
        self.assertEqual(0, completed.returncode, completed.stderr)
        source_v4 = json.loads(completed.stdout)["data"]["definition"]
        candidates = (
            source_v3,
            source_v3["blueprint"],
            source_v4,
            source_v4["blueprint"],
        )
        with tempfile.TemporaryDirectory() as directory:
            root = Path(directory)
            paths = []
            for index, document in enumerate(candidates):
                path = root / f"candidate-{index}.json"
                path.write_text(json.dumps(document))
                paths.append(path)
            results = self.run_report(root / "versions", *paths)
        self.assertEqual(
            [(3, 4), (3, 4), (4, 4), (4, 4)],
            [
                (row["migration"]["sourceVersion"], row["migration"]["targetVersion"])
                for row in results["cases"]
            ],
        )
        self.assertTrue(all(row["structuralPass"] for row in results["cases"]))

    def test_mixed_report_exports_readiness_and_totals(self):
        rustbucket = FIXTURES / "apsis-rustbucket-definition-v3.json"
        with tempfile.TemporaryDirectory() as directory:
            output = Path(directory) / "mixed"
            results = self.run_report(
                output, SKIFF, rustbucket, "--axis", "/blueprint/loads/cargo=[0,99]"
            )
            with (output / "results.csv").open(newline="") as stream:
                rows = list(csv.DictReader(stream))
        self.assertEqual(
            {
                "cases": 4,
                "structuralPass": 1,
                "structuralFail": 3,
                "issueOccurrences": {
                    "missing_airlock": 1,
                    "pending_performance": 2,
                    "schema_error": 2,
                    "unreachable_component": 3,
                },
            },
            results["summary"],
        )
        expected = [
            ("PASS", None, "", True),
            ("FAIL", None, "", False),
            ("FAIL", False, "False", True),
            ("FAIL", None, "", False),
        ]
        for case, row, (status, ready, csv_ready, has_totals) in zip(
            results["cases"], rows, expected, strict=True
        ):
            with self.subTest(case=case["id"]):
                self.assertEqual(status, case["status"])
                self.assertEqual(status, row["status"])
                self.assertIs(ready, case["ready"])
                self.assertEqual(csv_ready, row["ready"])
                self.assertIsNone(case["jumpReady"])
                self.assertEqual("", row["jumpReady"])
                self.assertEqual(
                    ";".join(issue["code"] for issue in case["issues"]), row["issues"]
                )
                if has_totals:
                    for key in report.TOTALS:
                        self.assertIn(type(case["totals"][key]), (int, float))
                        self.assertEqual(str(case["totals"][key]), row[key])
                else:
                    self.assertEqual({}, case["totals"])
                    self.assertEqual(
                        [""] * len(report.TOTALS), [row[key] for key in report.TOTALS]
                    )

    def test_imported_caches_cannot_forge_report(self):
        source = json.loads(SKIFF.read_bytes())
        baseline = json.loads(self.invoke(SKIFF.read_bytes()).stdout)
        source["derived"] = {"cost": -1, "currentMass": -1}
        source["validation"] = {"ready": True, "jumpReady": True, "issues": []}
        self.assertEqual(
            baseline, json.loads(self.invoke(json.dumps(source).encode()).stdout)
        )

    def test_load_grid_changes_measured_mass_without_writing_source(self):
        source = FIXTURES / "apsis-wren-definition-v3.json"
        before = source.read_bytes()
        with tempfile.TemporaryDirectory() as directory, redirect_stdout(io.StringIO()):
            output = Path(directory) / "loads"
            result = report.main(
                [
                    str(source),
                    "--driver",
                    str(self.driver),
                    "--output",
                    str(output),
                    "--axis",
                    "/blueprint/loads/cargo=[0,0.5,1]",
                    "--axis",
                    "/blueprint/loads/jumpFuel=[0,1]",
                ]
            )
            self.assertEqual(0, result)
            cases = json.loads((output / "results.json").read_text())["cases"]
        self.assertEqual(before, source.read_bytes())
        self.assertEqual(6, len(cases))
        self.assertTrue(all(case["structuralPass"] for case in cases))
        masses = [case["totals"]["currentMass"] for case in cases]
        self.assertGreater(masses[-1], masses[0])
        self.assertEqual(1, len({case["totals"]["cost"] for case in cases}))
        self.assertTrue(all(case["ready"] is None for case in cases))

    def test_grid_accepts_utf8_bom_and_hashes_original_source(self):
        raw = b"\xef\xbb\xbf" + SKIFF.read_bytes()
        with tempfile.TemporaryDirectory() as directory:
            source = Path(directory) / "bom.json"
            source.write_bytes(raw)
            output = Path(directory) / "grid"
            results = self.run_report(
                output, source, "--axis", "/blueprint/loads/cargo=[0,0.5]"
            )
            manifest = json.loads((output / "manifest.json").read_text())
            self.assertEqual(raw, source.read_bytes())

        source_hash = report.digest(raw)
        self.assertEqual(source_hash, manifest["sources"][0]["sha256"])
        cases = results["cases"]
        self.assertEqual(["PASS", "PASS"], [case["status"] for case in cases])
        self.assertEqual(
            [source_hash, source_hash], [case["sourceSha256"] for case in cases]
        )


if __name__ == "__main__":
    unittest.main()
