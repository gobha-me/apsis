"""Report a failed nightly Mull run or a recovery with no baseline change."""

import json
import os
import subprocess
import sys
from pathlib import Path
from textwrap import indent

BASELINE = "shipyard/mull-baseline.json"
WORKFLOW = "mull-nightly.yml"


def api(path, *args):
    return subprocess.check_output(
        ["gh", "api", f"repos/{os.environ['GITHUB_REPOSITORY']}/{path}", *args],
        text=True,
    )


def capture_evidence(log_path):
    if not log_path.is_file():
        return

    evidence = []
    size = 0
    with log_path.open() as log:
        for line in log:
            if not evidence and not line.startswith("Measured mutation score: "):
                continue
            # mutation.py prints one sorted JSON object per survivor directly after the score.
            if evidence and not line.startswith('{"column":'):
                break
            if size + len(line) > 55_000:
                evidence.append("[More survivor identities in the linked run log.]\n")
                break
            evidence.append(line)
            size += len(line)
    if evidence:
        # Use a single output line even when the score is followed by survivor identities.
        with Path(os.environ["GITHUB_OUTPUT"]).open("a") as output:
            print(f"mull_log={json.dumps(''.join(evidence))}", file=output)


def upsert_regression(body):
    title = "Nightly Mull regression on main"
    pages = json.loads(api("issues?state=open&per_page=100", "--paginate", "--slurp"))
    for page in pages:
        for issue in page:
            if issue["title"] == title and "pull_request" not in issue:
                api(
                    f"issues/{issue['number']}/comments",
                    "--method",
                    "POST",
                    "-f",
                    f"body={body}",
                )
                return
    api("issues", "--method", "POST", "-f", f"title={title}", "-f", f"body={body}")


def previous_scheduled_run(run, run_number):
    created_at = json.loads(api(f"actions/runs/{run}"))["created_at"]
    pages = json.loads(
        api(
            f"actions/workflows/{WORKFLOW}/runs",
            "--method",
            "GET",
            "-f",
            "branch=main",
            "-f",
            "event=schedule",
            "-f",
            f"created=<={created_at}",
            "-F",
            "per_page=100",
            "--paginate",
            "--slurp",
        )
    )
    return max(
        (
            entry
            for page in pages
            for entry in page["workflow_runs"]
            if entry["run_number"] < run_number
        ),
        key=lambda entry: entry["run_number"],
        default=None,
    )


def baseline_unchanged(previous_head, head):
    ancestor = subprocess.run(
        ["git", "merge-base", "--is-ancestor", previous_head, head], check=False
    )
    if ancestor.returncode == 1:
        return False
    ancestor.check_returncode()
    # Inspect main's history so that a baseline edit followed by a revert still counts.
    changes = subprocess.check_output(
        [
            "git",
            "log",
            "--first-parent",
            "--format=%H",
            f"{previous_head}..{head}",
            "--",
            BASELINE,
        ],
        text=True,
    )
    return not changes


def main():
    run = os.environ["GITHUB_RUN_ID"]
    attempt = os.environ["GITHUB_RUN_ATTEMPT"]
    repository = os.environ["GITHUB_REPOSITORY"]
    head = os.environ["GITHUB_SHA"]
    url = f"{os.environ['GITHUB_SERVER_URL']}/{repository}/actions/runs/{run}/attempts/{attempt}"
    if os.environ["MULL_RESULT"] == "failure":
        captured = os.environ["MULL_EVIDENCE"]
        evidence = (
            indent(json.loads(captured), "    ")
            if captured
            else "No measured score or survivor identities were captured. See the linked run log."
        )
        upsert_regression(f"Run: {url}\n\nHead SHA: {head}\n\n{evidence}")
        return

    previous = previous_scheduled_run(run, int(os.environ["GITHUB_RUN_NUMBER"]))
    if (
        previous
        and previous["conclusion"] == "failure"
        and baseline_unchanged(previous["head_sha"], head)
    ):
        body = (
            f"Failed scheduled run: {previous['html_url']}\n\n"
            f"Successful run: {url}\n\n"
            f"{BASELINE} was unchanged between the runs."
        )
        api(
            "issues",
            "--method",
            "POST",
            "-f",
            "title=Nightly Mull flake on main",
            "-f",
            f"body={body}",
        )


if __name__ == "__main__":
    if len(sys.argv) == 2:
        capture_evidence(Path(sys.argv[1]))
    else:
        main()
