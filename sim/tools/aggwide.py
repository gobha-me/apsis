"""Run the wide report from a checkout or a standalone simulation tree."""

from pathlib import Path
from runpy import run_path

if __name__ == "__main__":
    launcher = Path(__file__).resolve()
    report = launcher.parents[2] / "tools" / "aggwide.py"
    if not report.is_file():
        # Standalone simulation exports carry the original layer 4a report.
        report = launcher.with_name("_aggwide_layer4a.py")
    run_path(str(report), run_name="__main__")
