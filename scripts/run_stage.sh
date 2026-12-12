#!/bin/bash
set -e

if [ "$#" -lt 2 ]; then
    echo "Usage: $0 <stage_id> <scenario_dir> [args...]" >&2
    exit 1
fi

STAGE_ID="$1"
SCRIPT_DIR=$(cd "$2" && pwd)
shift 2

PLUGIN_ROOT=$(cd "$SCRIPT_DIR/../.." && pwd)

if [ -f "$SCRIPT_DIR/pilot.py" ]; then
    PILOT_SCRIPT="$SCRIPT_DIR/pilot.py"
else
    PILOT_SCRIPT="$SCRIPT_DIR/pilot.default.py"
fi

PLANT_PID=""
PILOT_PID=""
SOCK_PATH="${FBB_PLANT_SOCK:-/tmp/fbb_plant_io.sock}"

cleanup() {
    trap - EXIT INT TERM
    if [ -n "$PILOT_PID" ] && kill -0 "$PILOT_PID" 2>/dev/null; then
        kill -9 "$PILOT_PID" 2>/dev/null || true
    fi
    if [ -n "$PLANT_PID" ] && kill -0 "$PLANT_PID" 2>/dev/null; then
        kill -TERM "$PLANT_PID" 2>/dev/null || true
        sleep 0.2
        kill -9 "$PLANT_PID" 2>/dev/null || true
    fi
    rm -f "$SOCK_PATH"
}
trap cleanup EXIT INT TERM

if [ "$FBB_ACTIVE" = "1" ]; then
    echo "[SpaceGuidance] F-BB Lab environment active (Stage $STAGE_ID: RTL Plant-in-the-Loop)."
    pkill -9 -f "space_physics_plant" 2>/dev/null || true
    pkill -9 -f "pilot.py" 2>/dev/null || true
    rm -f "$SOCK_PATH" /tmp/fbb_scenario_telemetry.json /tmp/space_guidance_telemetry.json
    sleep 0.1

    if [ ! -f "$PLUGIN_ROOT/bin/libsg_avionics.so" ]; then
        echo "[SpaceGuidance] Building Rust sg_avionics library..."
        ( cd "$PLUGIN_ROOT/avionics_rs" && cargo build --release )
        mkdir -p "$PLUGIN_ROOT/bin"
        cp "$PLUGIN_ROOT/avionics_rs/target/release/libsg_avionics.so" "$PLUGIN_ROOT/bin/libsg_avionics.so"
    fi

    if [ ! -f "$PLUGIN_ROOT/bin/space_physics_plant" ]; then
        echo "[SpaceGuidance] Building space_physics_plant via CMake..."
        cmake -B "$PLUGIN_ROOT/build" -S "$PLUGIN_ROOT" >/dev/null
        cmake --build "$PLUGIN_ROOT/build" --target space_physics_plant >/dev/null
    fi

    echo "[SpaceGuidance] Launching external space_physics_plant (Stage $STAGE_ID)..."
    ( unset LD_PRELOAD; exec "$PLUGIN_ROOT/bin/space_physics_plant" --stage "$STAGE_ID" --socket "$SOCK_PATH" "$@" ) &
    PLANT_PID=$!

    for _ in $(seq 1 60); do
        if [ -S "$SOCK_PATH" ]; then
            break
        fi
        if ! kill -0 "$PLANT_PID" 2>/dev/null; then
            echo "[SpaceGuidance Error] space_physics_plant exited prematurely!"
            exit 1
        fi
        sleep 0.05
    done
    if [ ! -S "$SOCK_PATH" ]; then
        echo "[SpaceGuidance Error] Timed out waiting for $SOCK_PATH"
        exit 1
    fi

    echo "[SpaceGuidance] Launching Stage $STAGE_ID Autopilot ($PILOT_SCRIPT) via /dev/uio0..."
    python3 "$PILOT_SCRIPT" "$@" &
    PILOT_PID=$!
    wait $PILOT_PID
    EXIT_CODE=$?
    echo "[SpaceGuidance] Autopilot finished (rc=$EXIT_CODE). Stopping external plant."
    cleanup
    exit $EXIT_CODE
else
    FBB_ROOT=$(cd "$PLUGIN_ROOT/../.." && pwd)
    if [ -x "$FBB_ROOT/bin/fbb" ]; then
        exec "$FBB_ROOT/bin/fbb" test "$SCRIPT_DIR" "$@"
    elif [ -x "/workspaces/FPGA-BoardlessBench/bin/fbb" ]; then
        exec "/workspaces/FPGA-BoardlessBench/bin/fbb" test "$SCRIPT_DIR" "$@"
    else
        echo "[SpaceGuidance Error] Run inside F-BB: fbb test $SCRIPT_DIR"
        exit 1
    fi
fi
