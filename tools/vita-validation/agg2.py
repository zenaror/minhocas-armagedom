"""Compare separate natural-match groups using the same strict cut."""
import argparse
from pathlib import Path
import subprocess
import sys

parser = argparse.ArgumentParser(description=__doc__)
parser.add_argument("prefix", nargs="+", help="One prefix per group")
args = parser.parse_args()
status = 0
for prefix in args.prefix:
    print(f"Group {prefix}", flush=True)
    rc = subprocess.call([sys.executable, str(Path(__file__).with_name("agg.py")), prefix])
    status = max(status, rc)
raise SystemExit(status)
