#!/bin/bash
set -euo pipefail
PREFLIGHT=1 bash "$OSMLIN_SOURCE_DIR/tests/mapview/map/gesture-replay/run-matched-tail.sh"
