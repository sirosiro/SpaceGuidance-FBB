#!/bin/bash
# @intent:responsibility Per-stage thin launcher delegating to scripts/run_stage.sh 4
set -e
SCRIPT_DIR=$(cd "$(dirname "$0")" && pwd)
exec "$SCRIPT_DIR/../../scripts/run_stage.sh" 4 "$SCRIPT_DIR" "$@"
