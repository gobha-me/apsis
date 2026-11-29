"""Run the repository's wide-report implementation from the legacy path."""

import sys
from pathlib import Path

if __name__ == "__main__":
    sys.path.insert(0, str(Path(__file__).resolve().parents[2]))
    from tools.aggwide import main

    main()
