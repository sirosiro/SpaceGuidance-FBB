#!/usr/bin/env python3
# @intent:responsibility Stage 4 end-to-end automated verification and score assertion test
import json
import os
import subprocess
import sys
import time

SG_ROOT = "/workspaces/SpaceGuidance-FBB"
FBB_ROOT = "/workspaces/FPGA-BoardlessBench"
SCENARIO_DIR = os.path.join(SG_ROOT, "scenario", "04_laser_docking")
TELEM_PATH = "/tmp/fbb_scenario_telemetry.json"


def test_stage4_nominal_mission():
    print("\n==========================================================")
    print("  [TEST 1] Stage 4: Nominal Autopilot Flight (F-BB RTL, Grade S)")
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

    print("\n--- Official Referee Verification ---")
    print(f"  Stage ID            : {tlm.get('stage_id')}")
    print(f"  Passed Checkpoints  : {tlm.get('passed_checkpoints')} / {tlm.get('total_checkpoints')}")
    print(f"  Final Score         : {tlm.get('score')} pts")
    print(f"  Official Grade      : {tlm.get('official_grade')}")
    print(f"  Mission Status      : {tlm.get('mission_status')}")
    print(f"  Remaining Fuel      : {tlm.get('fuel', 0.0):.1f}%\n")

    assert tlm.get("stage_id") == 4, f"Stage ID mismatch: {tlm.get('stage_id')}"
    assert tlm.get("passed_checkpoints") == 7, f"Failed checkpoints: {tlm.get('passed_checkpoints')} / 7"
    assert tlm.get("mission_status") == "COMPLETE", f"Expected COMPLETE, got {tlm.get('mission_status')}"
    assert tlm.get("score") >= 8000, f"Score {tlm.get('score')} < 8000 (GRADE S threshold)"
    assert "GRADE S" in tlm.get("official_grade", ""), f"Grade is {tlm.get('official_grade')}, expected GRADE S"
    print(">> Nominal Mission Test: PASS (GRADE S)")


def _run_crash_probe(label: str, probe_script: str):
    sock_path = "/tmp/fbb_plant_io_s4_crash.sock"
    telem_path = "/tmp/fbb_s4_crash_telemetry.json"
    for p in (sock_path, telem_path):
        if os.path.exists(p):
            os.unlink(p)

    plant_env = os.environ.copy()
    plant_env.pop("LD_PRELOAD", None)
    plant_proc = subprocess.Popen(
        [os.path.join(SG_ROOT, "bin", "space_physics_plant"),
         "--stage", "4", "--seed", "0x1337", "--socket", sock_path, "--telemetry", telem_path],
        env=plant_env,
        stdout=subprocess.PIPE,
        stderr=subprocess.STDOUT,
    )
    sim_proc = None
    try:
        for _ in range(60):
            if os.path.exists(sock_path):
                break
            time.sleep(0.05)
        assert os.path.exists(sock_path), "Plant socket failed to appear"

        sim_env = os.environ.copy()
        sim_env["FBB_PLANT_SOCK"] = sock_path
        sim_env["FBB_PLANT_REALTIME"] = "0"
        sim_proc = subprocess.Popen(
            [os.path.join(FBB_ROOT, "vfpga_sim")],
            cwd=FBB_ROOT,
            env=sim_env,
            stdout=subprocess.PIPE,
            stderr=subprocess.STDOUT,
        )
        time.sleep(0.4)

        probe_env = os.environ.copy()
        probe_env["LD_PRELOAD"] = os.path.join(FBB_ROOT, "libfpgashim.so")
        probe_env["FBB_PLANT_REALTIME"] = "0"
        res = subprocess.run(
            ["python3", "-c", probe_script],
            env=probe_env,
            capture_output=True,
            text=True,
            timeout=60,
        )
        if res.returncode != 0:
            print(res.stdout)
            print(res.stderr, file=sys.stderr)
            raise AssertionError(f"{label} probe failed: rc={res.returncode}")

        time.sleep(0.1)
        with open(telem_path, "r") as f:
            tlm = json.load(f)

        print(f"  {label}: status={tlm['mission_status']} score={tlm['score']} grade={tlm['official_grade']}")
        assert tlm["mission_status"] == "FAILED", f"Expected FAILED, got {tlm['mission_status']}"
        assert tlm["score"] == 0, f"Expected score 0, got {tlm['score']}"
        assert "DISQUALIFIED (DOCKING CRASH)" in tlm["official_grade"], f"Unexpected grade: {tlm['official_grade']}"
    finally:
        if sim_proc and sim_proc.poll() is None:
            sim_proc.terminate()
            sim_proc.wait(timeout=5)
        if plant_proc.poll() is None:
            plant_proc.terminate()
            plant_proc.wait(timeout=5)
        for p in (sock_path, telem_path):
            if os.path.exists(p):
                os.unlink(p)


def test_stage4_speed_crash_disqualification():
    print("\n[TEST 2] Stage 4: High-Speed Impact Crash Disqualification (RTL)")
    probe = """
import math, sys, time
sys.path.insert(0, '/workspaces/SpaceGuidance-FBB/ros2/nodes')
from sg_avionics import SgAvionics

hw = SgAvionics('/dev/uio0')
hw.kick_watchdog()
hw.engage(True)
nav = hw.read_nav()
while nav.timestamp_us == 0:
    hw.kick_watchdog()
    time.sleep(0.002)
    nav = hw.read_nav()

for _ in range(3000):
    nav = hw.wait_sim_us(10_000, kick_wdt=True)
    if nav.pos_x >= 49.95:
        hw.wait_sim_us(40_000, kick_wdt=True)
        break
    yaw_err = math.atan2(math.sin(nav.yaw), math.cos(nav.yaw))
    tau_yaw = max(-1.0, min(1.0, -(yaw_err * 3.0 + nav.omega_z * 2.0)))
    fx_world = 1.0
    fy_world = -nav.pos_y * 2.0 - nav.vel_y * 1.0
    c, s = math.cos(nav.yaw), math.sin(nav.yaw)
    f_fwd = max(-1.0, min(1.0, fx_world * c + fy_world * s))
    f_lat = max(-0.8, min(0.8, -fx_world * s + fy_world * c))
    hw.write_cmd(thrust_x=f_fwd, thrust_y=f_lat, torque_z=tau_yaw)
hw.stop()
hw.close()
"""
    _run_crash_probe("High-Speed Crash", probe)


def test_stage4_offaxis_crash_disqualification():
    print("\n[TEST 3] Stage 4: Off-Axis (>6.0cm) Crash Disqualification (RTL)")
    probe = """
import math, sys, time
sys.path.insert(0, '/workspaces/SpaceGuidance-FBB/ros2/nodes')
from sg_avionics import SgAvionics

hw = SgAvionics('/dev/uio0')
hw.kick_watchdog()
hw.engage(True)
nav = hw.read_nav()
while nav.timestamp_us == 0:
    hw.kick_watchdog()
    time.sleep(0.002)
    nav = hw.read_nav()

for _ in range(5000):
    nav = hw.wait_sim_us(10_000, kick_wdt=True)
    if nav.pos_x >= 49.95:
        hw.wait_sim_us(40_000, kick_wdt=True)
        break
    dist = 50.0 - nav.pos_x
    target_vx = 3.0 if dist > 5.0 else (1.0 if dist > 1.0 else 0.03)
    yaw_err = math.atan2(math.sin(nav.yaw), math.cos(nav.yaw))
    tau_yaw = max(-1.0, min(1.0, -(yaw_err * 3.0 + nav.omega_z * 2.0)))
    fx_world = max(-1.0, min(1.0, (target_vx - nav.vel_x) * 1.5))
    fy_world = max(-0.8, min(0.8, (0.15 - nav.pos_y) * 1.5 - nav.vel_y * 1.0))
    c, s = math.cos(nav.yaw), math.sin(nav.yaw)
    f_fwd = max(-1.0, min(1.0, fx_world * c + fy_world * s))
    f_lat = max(-0.8, min(0.8, -fx_world * s + fy_world * c))
    hw.write_cmd(thrust_x=f_fwd, thrust_y=f_lat, torque_z=tau_yaw)
hw.stop()
hw.close()
"""
    _run_crash_probe("Off-Axis Crash", probe)


def test_stage4_spin_mismatch_crash_disqualification():
    print("\n[TEST 4] Stage 4: Station Spin Mismatch Crash Disqualification (RTL)")
    probe = """
import math, sys, time
sys.path.insert(0, '/workspaces/SpaceGuidance-FBB/ros2/nodes')
from sg_avionics import SgAvionics

hw = SgAvionics('/dev/uio0')
hw.kick_watchdog()
hw.engage(True)
nav = hw.read_nav()
while nav.timestamp_us == 0:
    hw.kick_watchdog()
    time.sleep(0.002)
    nav = hw.read_nav()

for _ in range(5000):
    nav = hw.wait_sim_us(10_000, kick_wdt=True)
    if nav.pos_x >= 49.95:
        hw.wait_sim_us(40_000, kick_wdt=True)
        break
    dist = 50.0 - nav.pos_x
    target_vx = 3.0 if dist > 5.0 else (1.0 if dist > 1.0 else 0.04)
    yaw_err = math.atan2(math.sin(nav.yaw), math.cos(nav.yaw))
    tau_yaw = max(-1.0, min(1.0, -(yaw_err * 3.0 + nav.omega_z * 2.0)))
    fx_world = max(-1.0, min(1.0, (target_vx - nav.vel_x) * 2.5))
    fy_world = max(-0.8, min(0.8, -nav.pos_y * 2.5 - nav.vel_y * 1.5))
    c, s = math.cos(nav.yaw), math.sin(nav.yaw)
    f_fwd = max(-1.0, min(1.0, fx_world * c + fy_world * s))
    f_lat = max(-0.8, min(0.8, -fx_world * s + fy_world * c))
    hw.write_cmd(thrust_x=f_fwd, thrust_y=f_lat, torque_z=tau_yaw, torque_x=0.0)
hw.stop()
hw.close()
"""
    _run_crash_probe("Spin Mismatch Crash", probe)


if __name__ == "__main__":
    test_stage4_nominal_mission()
    test_stage4_speed_crash_disqualification()
    test_stage4_offaxis_crash_disqualification()
    test_stage4_spin_mismatch_crash_disqualification()
    print("\n==========================================================")
    print("✨ STAGE 4 E2E RTL INTEGRATION SUITE: 100% PASS (ALL 4 TESTS)")
    print("==========================================================")
