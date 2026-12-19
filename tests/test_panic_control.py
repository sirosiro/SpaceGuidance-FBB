#!/usr/bin/env python3
# @intent:responsibility Stage EX end-to-end automated verification and score assertion test
import json
import os
import subprocess
import sys

SG_ROOT = "/workspaces/SpaceGuidance-FBB"
FBB_ROOT = "/workspaces/FPGA-BoardlessBench"
SCENARIO_DIR = os.path.join(SG_ROOT, "scenario", "05_panic_control")
TELEM_PATH = "/tmp/fbb_scenario_telemetry.json"


def test_stage_ex_panic_control():
    print("======================================================================")
    print(" [TEST STAGE EX] Panic Control & Zero-Oracle Online SysID (F-BB RTL)  ")
    print("======================================================================")

    env = os.environ.copy()
    env["FBB_PLANT_REALTIME"] = "0"
    env["FBB_CHAOS_SEED"] = "0x1337"

    res = subprocess.run(
        [os.path.join(FBB_ROOT, "bin", "fbb"), "test", SCENARIO_DIR],
        cwd=FBB_ROOT,
        env=env,
        capture_output=True,
        text=True,
        timeout=180,
    )
    print(res.stdout)
    if res.returncode != 0:
        print(res.stderr, file=sys.stderr)
        raise AssertionError(f"fbb test exited with code {res.returncode}")

    assert "Healthy Thrusters Identified: [0, 2, 3, 4, 5, 7, 8, 9, 10, 11]" in res.stdout, (
        "Online SysID did not accurately isolate damaged thrusters T1 and T6!"
    )

    assert os.path.exists(TELEM_PATH), f"Missing telemetry JSON at {TELEM_PATH}"
    with open(TELEM_PATH, "r") as f:
        tlm = json.load(f)

    print("\n--- Official Referee Verification ---")
    print(f"  Stage ID            : {tlm.get('stage_id')}")
    print(f"  Escape Position X   : {tlm.get('pos_x', 0.0):.2f} m")
    print(f"  Detumbled           : {tlm.get('is_detumbled')} ({tlm.get('detumble_time', 0.0):.2f}s)")
    print(f"  Passed Checkpoints  : {tlm.get('passed_checkpoints')} / {tlm.get('total_checkpoints')}")
    print(f"  Final Score         : {tlm.get('score')} pts")
    print(f"  Official Grade      : {tlm.get('official_grade')}")
    print(f"  Mission Status      : {tlm.get('mission_status')}")
    print(f"  Remaining Propellant: {tlm.get('fuel', 0.0):.1f}%\n")

    assert tlm.get("stage_id") == 5, f"Stage ID mismatch: {tlm.get('stage_id')}"
    assert tlm.get("mission_status") == "COMPLETE", f"Expected COMPLETE, got {tlm.get('mission_status')}"
    assert tlm.get("pos_x", 0.0) >= 35.0, f"Failed to reach X >= 35.0m (X={tlm.get('pos_x')})"
    assert tlm.get("is_detumbled") == 1, "Detumble milestone not recorded!"
    assert tlm.get("passed_checkpoints") == 3, f"Expected 3/3 checkpoints, got {tlm.get('passed_checkpoints')}"
    assert tlm.get("score") >= 6500, f"Score {tlm.get('score')} below 6500 threshold"
    print("======================================================================")
    print("✨ STAGE EX PANIC CONTROL E2E RTL TEST VERIFIED (100% PASS)")
    print("======================================================================")


if __name__ == "__main__":
    test_stage_ex_panic_control()
