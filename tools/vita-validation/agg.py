"""Aggregate complete live Vita matches by directory prefix."""
import argparse
from pathlib import Path
import subprocess
import sys

parser = argparse.ArgumentParser(description=__doc__)
parser.add_argument("prefix", nargs="+", help="Prefixes of run directories, including their parent path")
args = parser.parse_args()
logs = set()
for prefix in args.prefix:
    path = Path(prefix)
    logs.update(p / "perf-video.log" for p in path.parent.glob(path.name + "-*")
                if (p / "perf-video.log").is_file())
if not logs:
    parser.error("no matching perf-video.log")
raise SystemExit(subprocess.call([sys.executable, str(Path(__file__).with_name("natural-summary.py")),
                                 *map(str, sorted(logs))]))
