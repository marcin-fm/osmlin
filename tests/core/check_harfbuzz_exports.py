#!/usr/bin/env python3
"""Verify that the shared core does not export its bundled HarfBuzz ABI."""

import subprocess
import sys

result = subprocess.run(
    ["readelf", "--dyn-syms", "--wide", sys.argv[1]],
    check=True,
    text=True,
    errors="replace",
    capture_output=True,
)
exports = []
for line in result.stdout.splitlines():
    fields = line.split()
    if len(fields) >= 8 and fields[0].endswith(":"):
        _, _, _, _, binding, visibility, section, name = fields[:8]
        if binding in ("GLOBAL", "WEAK") and visibility in ("DEFAULT", "PROTECTED") and section != "UND":
            exports.append(name.split("@", 1)[0])
leaked = [name for name in exports if name.startswith("hb_")]
if leaked:
    raise SystemExit("Bundled HarfBuzz symbols exported: " + ", ".join(leaked[:20]))
if not any("OsmAnd" in name for name in exports):
    raise SystemExit("Expected OsmAnd core API exports are missing")
