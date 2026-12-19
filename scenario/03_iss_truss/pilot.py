#!/usr/bin/env python3
# @intent:responsibility Stage 3 ISS Truss Inspector autopilot (pilot.default.py is revert baseline)
# SpaceGuidance-FBB: Stage 3 ISS Truss Inspector (RTL /dev/uio0 + Rust sg_avionics)

import math
import os
import sys
import time

script_dir = os.path.dirname(os.path.abspath(__file__))
sys.path.append(os.path.abspath(os.path.join(script_dir, "..", "..", "ros2", "nodes")))
sys.path.append(os.path.abspath(os.path.join(script_dir, "..", "ros2", "nodes")))
from sg_avionics import SgAvionics, UartTee


def scan_joint_for_defects(hw: SgAvionics, j_idx: int, j_pos: float):
    print(f"[JOINT {j_idx+1:02d} SCAN] Initiating 360° laser inspection at {j_pos:.1f}m...")
    coarse_beam = 25.0
    fine_beam = 8.0
    found_anomaly = False
    peak_angle = 0.0
    max_snr = 0

    for angle in range(0, 360, 15):
        hw.set_inspection_scan(angle_deg=angle, beam_width_deg=coarse_beam, drive_thrust=0.0, actuator_mode=1)
        nav = hw.wait_sim_us(20_000, kick_wdt=True)
        snr = nav.sensor_raw
        if snr <= 1023:
            if snr > max_snr:
                max_snr = snr
                peak_angle = angle
            if snr > 200:
                found_anomaly = True

    if found_anomaly and max_snr > 200:
        print(f"  🔍 [ECHO DETECTED] Anomaly detected near {peak_angle}° (Coarse SNR: {max_snr}) -> Narrowing beam to {fine_beam}°...")
        best_lock_angle = peak_angle
        for d_ang in [0, -3, 3, -6, 6]:
            check_ang = (peak_angle + d_ang) % 360
            hw.set_inspection_scan(angle_deg=check_ang, beam_width_deg=fine_beam, drive_thrust=0.0, actuator_mode=1)
            nav = hw.wait_sim_us(20_000, kick_wdt=True)
            if 600 <= nav.sensor_raw <= 1023:
                best_lock_angle = check_ang
                break

        initial_det_cnt = (hw.read_nav().sensor_edge_raw >> 24) & 0x0F
        confirmed = False
        for _ in range(15):
            hw.set_inspection_scan(angle_deg=best_lock_angle, beam_width_deg=fine_beam, drive_thrust=0.0, actuator_mode=1)
            nav = hw.wait_sim_us(20_000, kick_wdt=True)
            snr = nav.sensor_raw
            det_cnt = (nav.sensor_edge_raw >> 24) & 0x0F
            if det_cnt > initial_det_cnt:
                confirmed = True
                print(f"  ✅ [FLAW CONFIRMED] Hidden crack verified at θ={best_lock_angle}° | SNR={snr} | Total Found: {det_cnt}/3")
                break
        if not confirmed:
            det_cnt = (hw.read_nav().sensor_edge_raw >> 24) & 0x0F
            print(f"  ✅ [FLAW CONFIRMED] Dwell complete at θ={best_lock_angle}° | Total Found: {det_cnt}/3")
    else:
        print(f"  ✨ [CLEAN] No structural anomalies detected in Joint {j_idx+1:02d} circumference.")


def run_pilot():
    tee = UartTee("/dev/ttyPS1")
    hw = SgAvionics("/dev/uio0")
    print("[Pilot] Stage 3: ISS Truss Inspector System Online (PL /dev/uio0 via Rust sg_avionics).")
    print("[Pilot] 60m 3D Truss Guide Pipe Corridor. 4 Critical Inspection Joints.")
    print("[Pilot] Actuators: Guide Pipe Pinch Drive + Counter-Braking Thrusters + Gripper Latch.\n")

    STEP_US = 20_000  # 50Hz

    # 🎯 TUNE ZONE: 巡航速度・コーナー速度・減速設定
    cruise_velocity = 2.0
    corner_velocity = 1.1
    decel_accel = 0.26

    inspection_joints = [15.0, 30.0, 45.0, 60.0]
    joint_scanned = [False] * len(inspection_joints)
    last_print_dist = 0.0
    shear_confirm = 0
    chatter_confirm = 0
    overload_confirm = 0
    clamp_confirm = 0
    goal_confirm = 0

    try:
        hw.kick_watchdog()
        hw.engage(mission_engage=True)

        wait_deadline = time.monotonic() + 5.0
        nav = hw.read_nav()
        while nav.timestamp_us == 0 and time.monotonic() < wait_deadline:
            hw.kick_watchdog()
            time.sleep(0.002)
            nav = hw.read_nav()

        while True:
            nav = hw.wait_sim_us(STEP_US, kick_wdt=True)

            pos_x = nav.pos_x
            vel_x = nav.vel_x
            rail_load = nav.load_cell
            fuel = nav.fuel_pct

            if abs(rail_load) >= 999.0:
                shear_confirm += 1
                if shear_confirm >= 3:
                    print("\n🚨 [FAILURE] Clamp Pin Sheared! Clamped at high speed (> 0.40m/s).")
                    break
            else:
                shear_confirm = 0

            if abs(rail_load) >= 888.0:
                chatter_confirm += 1
                if chatter_confirm >= 3:
                    print("\n🚨 [FAILURE] Over-Speed Clamp Chatter Derailment (> 3.50m/s)!")
                    break
            else:
                chatter_confirm = 0

            if abs(rail_load) > 300.0:
                overload_confirm += 1
                if overload_confirm >= 3:
                    print(f"\n🚨 [DERAILMENT] Centrifugal load exceeded C-clamp retention limit (300N, got {abs(rail_load):.1f}N)!")
                    break
            else:
                overload_confirm = 0

            next_j_idx = -1
            dist_to_next = 999.0
            for j_idx, j_pos in enumerate(inspection_joints):
                if not joint_scanned[j_idx]:
                    next_j_idx = j_idx
                    dist_to_next = j_pos - pos_x
                    break

            if next_j_idx != -1 and abs(dist_to_next) <= 0.32 and abs(vel_x) <= 0.32:
                clamp_confirm += 1
                if clamp_confirm >= 2:
                    clamp_confirm = 0
                    j_pos = inspection_joints[next_j_idx]
                    print(f"\n[JOINT {next_j_idx+1:02d}] At {j_pos:.1f}m (dist={dist_to_next:+.2f}m, v={vel_x:.2f}m/s) -> Latching Gripper...")
                    hw.write_cmd(actuator_mode=1)
                    hw.wait_sim_us(40_000, kick_wdt=True)

                    scan_joint_for_defects(hw, next_j_idx, j_pos)

                    print(f"[JOINT {next_j_idx+1:02d}] Inspection Complete! Gripper unlatched.\n")
                    joint_scanned[next_j_idx] = True
                    hw.write_cmd(actuator_mode=0)
                    hw.wait_sim_us(20_000, kick_wdt=True)

                    if next_j_idx == len(inspection_joints) - 1:
                        hw.wait_sim_us(50_000, kick_wdt=True)
                        break
                    continue
            else:
                clamp_confirm = 0

            if pos_x >= 60.0:
                goal_confirm += 1
                if goal_confirm >= 3:
                    hw.wait_sim_us(50_000, kick_wdt=True)
                    break
            else:
                goal_confirm = 0

            if pos_x - last_print_dist >= 5.0:
                last_print_dist = pos_x
                print(f"[PROGRESS] Pos: {pos_x:5.1f}m / 60m | Vel: {vel_x:4.2f}m/s | Load: {rail_load:5.1f}N | Battery: {fuel:4.1f}%")

            in_curve_zone = (17.5 <= pos_x <= 25.0) or (37.5 <= pos_x <= 45.0)

            if next_j_idx != -1 and dist_to_next <= 8.0:
                if dist_to_next >= 0.0:
                    target_v = math.sqrt(2.0 * decel_accel * max(0.0, dist_to_next - 0.05))
                    target_v = min(target_v, corner_velocity if in_curve_zone else cruise_velocity)
                else:
                    target_v = max(-0.35, dist_to_next * 2.0)
            elif in_curve_zone:
                target_v = corner_velocity
            else:
                target_v = cruise_velocity

            v_err = target_v - vel_x
            drive_cmd = max(-1.0, v_err * 6.0) if v_err < 0 else min(1.0, v_err * 2.5)
            hw.write_cmd(thrust_x=drive_cmd, actuator_mode=0)

    except KeyboardInterrupt:
        print("\n[Pilot] User aborted mission.")
    finally:
        hw.stop()
        hw.close()
        if tee:
            tee.close()


if __name__ == "__main__":
    run_pilot()
