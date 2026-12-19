#!/usr/bin/env python3
# @intent:responsibility Stage 2 end-to-end automated verification and score assertion test
import json
import os
import subprocess
import sys

SG_ROOT = "/workspaces/SpaceGuidance-FBB"
FBB_ROOT = "/workspaces/FPGA-BoardlessBench"
SCENARIO_DIR = os.path.join(SG_ROOT, "scenario", "02_tether_climber")
TELEM_PATH = "/tmp/fbb_scenario_telemetry.json"


def test_stage2_mission():
    print("==========================================================")
    print("  [TEST] SpaceGuidance Stage 2: Orbital Tether Climber (F-BB RTL)")
    print("==========================================================")

    env = os.environ.copy()
    env["FBB_PLANT_REALTIME"] = "0"

    res = subprocess.run(
        [os.path.join(FBB_ROOT, "bin", "fbb"), "test", SCENARIO_DIR],
        cwd=FBB_ROOT,
        env=env,
        capture_output=True,
        text=True,
        timeout=120,
    )
    print(res.stdout)
    if res.returncode != 0:
        print(res.stderr, file=sys.stderr)
        raise AssertionError(f"fbb test exited with code {res.returncode}")

    assert os.path.exists(TELEM_PATH), f"Missing telemetry JSON at {TELEM_PATH}"
    with open(TELEM_PATH, "r") as f:
        tlm = json.load(f)

    print("\n--- Official Referee Verification ---")
    print(f"  Stage ID            : {tlm.get('stage_id')}")
    print(f"  Final Altitude      : {tlm.get('pos_x', 0.0):.2f} m")
    print(f"  Passed Beacons      : {tlm.get('passed_checkpoints')} / {tlm.get('total_checkpoints')}")
    print(f"  Final Score         : {tlm.get('score')} pts")
    print(f"  Official Grade      : {tlm.get('official_grade')}")
    print(f"  Mission Status      : {tlm.get('mission_status')}")
    print(f"  Remaining Battery   : {tlm.get('fuel', 0.0):.1f}%\n")

    assert tlm.get("stage_id") == 2, f"Stage ID mismatch: {tlm.get('stage_id')}"
    assert tlm.get("pos_x", 0.0) >= 99.8, f"Climber did not reach 100m dock (alt={tlm.get('pos_x'):.2f}m)"
    assert tlm.get("passed_checkpoints") == 9, f"Failed beacons: {tlm.get('passed_checkpoints')} / 9"
    assert tlm.get("cable_snapped", 0) == 0, "Tether cable snapped during climb!"
    assert tlm.get("mission_status") == "COMPLETE", f"Expected COMPLETE, got {tlm.get('mission_status')}"
    assert tlm.get("score") >= 9500, f"Score {tlm.get('score')} < 9500 (GRADE A threshold)"
    assert ("GRADE S" in tlm.get("official_grade", "")) or ("GRADE A" in tlm.get("official_grade", "")), (
        f"Grade is {tlm.get('official_grade')}, expected GRADE S or A"
    )
    print("✨ STAGE 2 E2E RTL INTEGRATION TEST: 100% PASS!")


if __name__ == "__main__":
    test_stage2_mission()
