#!/bin/bash
# @intent:responsibility Per-stage thin launcher delegating to scripts/run_stage.sh 2
set -e
SCRIPT_DIR=$(cd "$(dirname "$0")" && pwd)
exec "$SCRIPT_DIR/../../scripts/run_stage.sh" 2 "$SCRIPT_DIR" "$@"
