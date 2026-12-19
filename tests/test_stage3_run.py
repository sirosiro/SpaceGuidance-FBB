#!/usr/bin/env python3
# @intent:responsibility Stage 3 end-to-end automated verification and score assertion test
import json
import os
import subprocess
import sys

SG_ROOT = "/workspaces/SpaceGuidance-FBB"
FBB_ROOT = "/workspaces/FPGA-BoardlessBench"
SCENARIO_DIR = os.path.join(SG_ROOT, "scenario", "03_iss_truss")
TELEM_PATH = "/tmp/fbb_scenario_telemetry.json"


def test_stage3_mission():
    print("==========================================================")
    print("  [TEST] SpaceGuidance Stage 3: ISS Truss Inspector (F-BB RTL)")
    print("==========================================================")

    env = os.environ.copy()
    env["FBB_PLANT_REALTIME"] = "0"
    env["FBB_CHAOS_SEED"] = "0x1337"

    res = subprocess.run(
        [os.path.join(FBB_ROOT, "bin", "fbb"), "test", SCENARIO_DIR],
        cwd=FBB_ROOT,
        env=env,
        capture_output=True,
        text=True,
        timeout=150,
    )
    print(res.stdout)
    if res.returncode != 0:
        print(res.stderr, file=sys.stderr)
        raise AssertionError(f"fbb test exited with code {res.returncode}")

    assert os.path.exists(TELEM_PATH), f"Missing telemetry JSON at {TELEM_PATH}"
    with open(TELEM_PATH, "r") as f:
        tlm = json.load(f)

    det_cnt = tlm.get("debris_hits", 0)
    print("\n--- Official Referee Verification ---")
    print(f"  Stage ID            : {tlm.get('stage_id')}")
    print(f"  Passed Checkpoints  : {tlm.get('passed_checkpoints')} / {tlm.get('total_checkpoints')}")
    print(f"  Defects Detected    : {det_cnt} / 3")
    print(f"  Final Score         : {tlm.get('score')} pts")
    print(f"  Official Grade      : {tlm.get('official_grade')}")
    print(f"  Mission Status      : {tlm.get('mission_status')}")
    print(f"  Remaining Battery   : {tlm.get('fuel', 0.0):.1f}%\n")

    assert tlm.get("stage_id") == 3, f"Stage ID mismatch: {tlm.get('stage_id')}"
    assert tlm.get("passed_checkpoints") == 4, f"Failed checkpoints: {tlm.get('passed_checkpoints')} / 4"
    assert det_cnt == 3, f"Expected 3 defects detected, got {det_cnt}"
    assert tlm.get("mission_status") == "COMPLETE", f"Expected COMPLETE, got {tlm.get('mission_status')}"
    assert tlm.get("score") >= 8000, f"Score {tlm.get('score')} < 8000 (GRADE S threshold)"
    assert "GRADE S" in tlm.get("official_grade", ""), f"Grade is {tlm.get('official_grade')}, expected GRADE S"
    print("✨ STAGE 3 E2E RTL INTEGRATION TEST: 100% PASS (GRADE S)!")


if __name__ == "__main__":
    test_stage3_mission()
