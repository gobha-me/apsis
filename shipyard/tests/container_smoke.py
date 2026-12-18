"""Exercise the published entrypoint and HTTP service of a local Shipyard image."""

import hashlib
import json
import subprocess
import sys
import time
import unittest
from pathlib import Path
from urllib.error import HTTPError, URLError
from urllib.request import Request, urlopen


def docker(*args):
    return subprocess.check_output(["docker", *args], text=True, timeout=30).strip()


class ContainerSmoke(unittest.TestCase):
    def test_cli_and_read_only_service(self):
        source = Path(__file__).resolve().parents[1]
        rules_sha = hashlib.sha256((source / "rules/apsis-rules-v4.json").read_bytes()).hexdigest()
        image = json.loads(docker("image", "inspect", IMAGE))[0]
        image_id = image["Id"]
        config = image["Config"]
        self.assertEqual(config["User"], "65532:65532")
        self.assertRegex(config["Labels"]["org.opencontainers.image.revision"], r"^[a-f0-9]{40}$")
        self.assertEqual(config["Labels"]["org.apsis.shipyard.rules.sha256"], rules_sha)
        self.assertLess(image["Size"], 100_000_000)

        restricted = ("--read-only", "--cap-drop=ALL", "--security-opt=no-new-privileges")
        result = json.loads(docker("run", "--rm", "--network=none", *restricted, image_id, "selftest"))
        self.assertTrue(result["pass"])
        self.assertEqual(result["rulesSha256"], rules_sha)
        self.assertEqual(result["data"]["suiteVersion"], "apsis-shipyard-v4-1")
        self.assertEqual(
            {case["id"]: case["actual"] for case in result["data"]["cases"]},
            {"wren": "PASS", "skiff": "PASS", "kestrel-tender": "PASS",
             "wayfarer-anchorage": "PASS", "rustbucket": "FAIL"},
        )

        container = docker("run", "-d", *restricted, "-p", "127.0.0.1::8080", image_id)
        self.addCleanup(docker, "rm", "-f", container)
        base = "http://" + docker("port", container, "8080/tcp")
        for _ in range(50):
            try:
                with urlopen(base + "/readyz", timeout=1) as response:
                    ready = json.load(response)
                break
            except URLError:
                time.sleep(0.1)
        else:
            self.fail("Shipyard did not become ready:\n" + docker("logs", container))
        self.assertTrue(ready["pass"])
        self.assertEqual(ready["rulesSha256"], rules_sha)
        with urlopen(base + "/healthz", timeout=1) as response:
            self.assertTrue(json.load(response)["pass"])

        definition = json.loads((source / "stock/wayfarer-anchorage.json").read_bytes())
        body = json.dumps({"definition": definition, "options": {"width": 2048, "height": 1365}})
        request = Request(
            base + "/v1/render",
            data=body.encode().ljust(8 * 1024 * 1024),
            headers={"Content-Type": "application/json"},
        )
        with urlopen(request, timeout=7) as response:
            result = json.load(response)
        self.assertTrue(result["pass"])
        artifacts = {artifact["filename"]: artifact for artifact in result["data"]["artifacts"]}
        self.assertEqual(artifacts["stack.png"]["height"], 4095)
        self.assertTrue(artifacts["stack.zip"]["base64"])

        request.data = json.dumps({"definition": definition, "options": {"width": 2048, "height": 1366}}).encode()
        with self.assertRaises(HTTPError) as rejected:
            urlopen(request, timeout=7)
        with rejected.exception as response:
            self.assertEqual(response.code, 413)
            self.assertIn("render_resource_limit", [issue["code"] for issue in json.load(response)["issues"]])

        started = time.monotonic()
        docker("stop", "--timeout", "9", container)
        self.assertLess(time.monotonic() - started, 10)
        self.assertEqual(docker("inspect", "--format", "{{.State.ExitCode}}", container), "0")


if __name__ == "__main__":
    if len(sys.argv) != 2:
        sys.exit(f"Usage: {sys.argv[0]} IMAGE")
    IMAGE = sys.argv.pop()
    unittest.main()
