#!/bin/bash
# @intent:responsibility Unified stage runner launching space_physics_plant, Verilator RTL, and pilot.py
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
PLANT_PID_FILE="/tmp/sg_fbb_plant.pid"
PILOT_PID_FILE="/tmp/sg_fbb_pilot.pid"
SOCK_PATH="${FBB_PLANT_SOCK:-/tmp/fbb_plant_io.sock}"

stop_pid_gracefully() {
    local pid="$1"
    [ -n "$pid" ] || return 0
    [[ "$pid" =~ ^[0-9]+$ ]] || return 0
    if [ "$pid" -eq "$$" ] || [ "$pid" -eq "$PPID" ]; then
        return 0
    fi
    if kill -0 "$pid" 2>/dev/null; then
        kill -TERM "$pid" 2>/dev/null || true
        for _ in 1 2 3 4 5 6; do
            if ! kill -0 "$pid" 2>/dev/null; then
                return 0
            fi
            sleep 0.05
        done
        kill -9 "$pid" 2>/dev/null || true
    fi
}

stop_pid_file() {
    local pid_file="$1"
    if [ -f "$pid_file" ]; then
        local pid
        pid=$(cat "$pid_file" 2>/dev/null || true)
        stop_pid_gracefully "$pid"
        rm -f "$pid_file"
    fi
}

cleanup() {
    trap - EXIT INT TERM
    stop_pid_gracefully "$PILOT_PID"
    stop_pid_gracefully "$PLANT_PID"
    rm -f "$PILOT_PID_FILE" "$PLANT_PID_FILE" "$SOCK_PATH"
}
trap cleanup EXIT INT TERM

if [ "$FBB_ACTIVE" = "1" ]; then
    echo "[SpaceGuidance] F-BB Lab environment active (Stage $STAGE_ID: RTL Plant-in-the-Loop)."
    stop_pid_file "$PILOT_PID_FILE"
    stop_pid_file "$PLANT_PID_FILE"
    pkill -TERM -x "space_physics_plant" 2>/dev/null || true
    sleep 0.1
    pkill -9 -x "space_physics_plant" 2>/dev/null || true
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
    echo "$PLANT_PID" > "$PLANT_PID_FILE"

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
    echo "$PILOT_PID" > "$PILOT_PID_FILE"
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
