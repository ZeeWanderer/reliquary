"""Run one partition of a Qt test executable using its own list of test slots."""

import os
import subprocess
import sys


binary, part, parts = sys.argv[1:]
part, parts = int(part), int(parts)
slots = subprocess.check_output([binary, "-functions"], text=True).splitlines()
if not 0 <= part < parts <= len(slots) or any(not s.endswith("()") for s in slots):
    sys.exit("Invalid test partition or unexpected Qt test list")
# Spread expensive panels across processes. Each new slot is picked up once.
cases = [s[:-2] for s in slots[part::parts]]
os.execv(binary, [binary, *cases])
