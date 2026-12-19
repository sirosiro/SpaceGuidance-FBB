#!/usr/bin/env python3
# @intent:responsibility Stage 1 end-to-end automated verification and score assertion test
import json
import os
import subprocess
import sys
import time

SG_ROOT = "/workspaces/SpaceGuidance-FBB"
FBB_ROOT = "/workspaces/FPGA-BoardlessBench"
SCENARIO_DIR = os.path.join(SG_ROOT, "scenario", "01_asteroid_pipeline")
TELEM_PATH = "/tmp/fbb_scenario_telemetry.json"


def test_stage1_fbb_e2e():
    print("[TEST STAGE 1 E2E] Running Stage 1 Asteroid Pipeline through Verilator RTL + Rust sg_avionics + space_physics_plant...")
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

    pos_x = tlm["pos_x"]
    score = tlm["score"]
    passed = tlm["passed_checkpoints"]
    fuel = tlm["fuel"]
    grade = tlm["official_grade"]
    status = tlm["mission_status"]
    print(f"  ✓ E2E Flight Complete: X={pos_x:.2f}m, Gates={passed}/9, Score={score} ({grade}), Fuel={fuel:.1f}%")
    assert status == "COMPLETE", f"Expected COMPLETE, got {status}"
    assert pos_x >= 49.0, f"Expected pos_x >= 49.0, got {pos_x}"
    assert passed == 9, f"Expected 9/9 gates, got {passed}"
    assert score >= 7000, f"Expected score >= 7000, got {score}"
    assert fuel > 70.0, f"Expected fuel > 70.0%, got {fuel}"


def test_hardware_interlock_no_bypass():
    print("\n[TEST SAFETY] Verifying RTL E-STOP and Watchdog Timeout physically halt spacecraft...")
    sock_path = "/tmp/fbb_plant_io_safety_test.sock"
    telem_path = "/tmp/fbb_safety_test_telemetry.json"
    for p in (sock_path, telem_path):
        if os.path.exists(p):
            os.unlink(p)

    plant_env = os.environ.copy()
    plant_env.pop("LD_PRELOAD", None)
    plant_proc = subprocess.Popen(
        [os.path.join(SG_ROOT, "bin", "space_physics_plant"),
         "--stage", "1", "--socket", sock_path, "--telemetry", telem_path],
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
        sim_env["FBB_PLANT_SYNC_MODE"] = "commit"
        sim_proc = subprocess.Popen(
            [os.path.join(FBB_ROOT, "vfpga_sim")],
            cwd=FBB_ROOT,
            env=sim_env,
            stdout=subprocess.PIPE,
            stderr=subprocess.STDOUT,
        )
        time.sleep(0.4)

        probe_code = """
import os, sys, time
sys.path.insert(0, '/workspaces/SpaceGuidance-FBB/ros2/nodes')
from sg_avionics import SgAvionics

hw = SgAvionics('/dev/uio0')
hw.kick_watchdog()
hw.engage(True)
nav = hw.wait_sim_us(20_000, kick_wdt=True, timeout_s=5.0)
assert nav.timestamp_us > 0, "Plant bridge did not advance HW_TIMESTAMP"

# 1. Command +1.0 thrust_x and kick WDT -> velocity must increase
hw.write_cmd(thrust_x=1.0)
nav = hw.wait_sim_us(300_000, kick_wdt=True, timeout_s=5.0)
assert nav.vel_x > 0.08, f"Spacecraft did not accelerate under RTL PWM! vel_x={nav.vel_x}"
assert nav.estop_tripped == 0, f"Unexpected estop before fault test: sr=0x{nav.sr_status:x}"
v_active = nav.vel_x

# 2. Assert MANUAL_ESTOP while keeping thrust_x=1.0 -> RTL must cut PWM and freeze vel_x
hw.estop()
nav_estop = hw.wait_sim_us(250_000, kick_wdt=False, timeout_s=5.0)
assert nav_estop.estop_tripped == 1, f"MANUAL_ESTOP not reflected in SR_STATUS! sr=0x{nav_estop.sr_status:x}"
v_after_estop = nav_estop.vel_x
nav_estop2 = hw.wait_sim_us(200_000, kick_wdt=False, timeout_s=5.0)
assert abs(nav_estop2.vel_x - v_after_estop) < 0.02, f"Velocity continued changing under E-STOP: {v_after_estop} -> {nav_estop2.vel_x}"

# 3. Clear faults (commit a step so FAULT_CLEAR latches before engage overwrites CR_CTRL), then let WDT trip
hw.clear_faults()
hw.kick_watchdog()
nav_clr = hw.wait_sim_us(20_000, kick_wdt=True, timeout_s=5.0)
assert nav_clr.estop_tripped == 0, f"FAULT_CLEAR failed to clear E-STOP! sr=0x{nav_clr.sr_status:x}"
hw.engage(True)
hw.write_cmd(thrust_x=1.0)
nav_wdt = hw.wait_sim_us(2_600_000, kick_wdt=False, timeout_s=10.0)
assert nav_wdt.wdg_timeout == 1, f"Watchdog failed to timeout without kicks! sr=0x{nav_wdt.sr_status:x}"
assert nav_wdt.estop_tripped == 1, f"E-STOP not tripped after WDT! sr=0x{nav_wdt.sr_status:x}"
v_wdt1 = nav_wdt.vel_x
nav_wdt2 = hw.wait_sim_us(200_000, kick_wdt=False, timeout_s=5.0)
assert abs(nav_wdt2.vel_x - v_wdt1) < 0.02, f"Spacecraft kept accelerating after WDT cutoff: {v_wdt1} -> {v_wdt2}"
print(f"SAFETY_OK v_active={v_active:.3f} v_estop={v_after_estop:.3f} v_wdt={v_wdt1:.3f}")
hw.close()
"""
        probe_env = os.environ.copy()
        probe_env["LD_PRELOAD"] = os.path.join(FBB_ROOT, "libfpgashim.so")
        probe_env["FBB_PLANT_REALTIME"] = "0"
        probe_env["FBB_PLANT_SYNC_MODE"] = "commit"
        res = subprocess.run(
            ["python3", "-c", probe_code],
            env=probe_env,
            capture_output=True,
            text=True,
            timeout=30,
        )
        print(" ", res.stdout.strip())
        if res.returncode != 0:
            print(res.stderr, file=sys.stderr)
            raise AssertionError(f"Hardware safety probe failed: rc={res.returncode}")
        assert "SAFETY_OK" in res.stdout

        # Also confirm telemetry JSON recorded real RTL safety flags
        with open(telem_path, "r") as f:
            tlm = json.load(f)
        assert tlm["rtl_wdg"] is True and tlm["rtl_estop"] is True, f"Telemetry did not reflect RTL WDT/ESTOP: {tlm}"
        print("  ✓ Real RTL Manual E-STOP & Watchdog Cutoff Verified (Zero Bypass)!")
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


if __name__ == "__main__":
    test_stage1_fbb_e2e()
    test_hardware_interlock_no_bypass()
    print("\n✨ ALL STAGE 1 E2E & HARDWARE INTERLOCK TESTS PASSED!")
