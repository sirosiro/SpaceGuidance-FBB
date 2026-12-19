#!/usr/bin/env python3
# @intent:responsibility Stage 4 Deep Space Laser Docking 4-Phase FSM autopilot (pilot.default.py is revert baseline)
# SpaceGuidance-FBB: Stage 4 Deep Space Laser Docking (RTL /dev/uio0 + Rust sg_avionics)

import math
import os
import sys
import time

script_dir = os.path.dirname(os.path.abspath(__file__))
sys.path.append(os.path.abspath(os.path.join(script_dir, "..", "..", "ros2", "nodes")))
sys.path.append(os.path.abspath(os.path.join(script_dir, "..", "ros2", "nodes")))
from sg_avionics import SgAvionics, UartTee


def run_pilot():
    tee = UartTee("/dev/ttyPS1")
    hw = SgAvionics("/dev/uio0")
    print("[Pilot] Stage 4: Deep Space Optical Laser Docking System Online (PL /dev/uio0 via Rust sg_avionics).")
    print("[Pilot] Range: 50m Approach Corridor. Target: Rotating Port #01.")
    print("[Pilot] Sensors: 4-Quadrant Photodiode (QPD) + Minimum-Impulse RCS.\n")

    STEP_US = 10_000  # 100Hz

    # === TUNE ZONE 1: 光軸追従・姿勢同期ゲイン ===
    kp_los = 1.60
    kd_los = 0.95
    kp_att = 3.50
    kd_att = 1.80

    # === TUNE ZONE 2: ドッキング接触速度 ===
    v_contact_target = 0.018

    checkpoint_dist = [40.0, 30.0, 20.0, 10.0, 5.0, 2.0, 1.0]
    checked = [False] * len(checkpoint_dist)

    PHASE_HEADING_ALIGN = 1
    PHASE_SPIN_SYNC = 2
    PHASE_AXIS_CENTERING = 3
    PHASE_FINAL_GLIDESLOPE = 4
    flight_phase = PHASE_HEADING_ALIGN
    phase_confirm = 0
    dock_confirm = 0

    print("[Phase 1/4: HEADING ALIGN] Canceling 360-degree initial attitude tilt...")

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

            dist = 50.0 - nav.pos_x
            approach_vel = nav.vel_x
            qpd_err = nav.cross_track_err
            vel_y = nav.vel_y
            yaw = nav.yaw
            omega_yaw = nav.omega_z
            rel_angle = nav.aux_0
            rel_omega = nav.aux_1

            for c_idx, c_d in enumerate(checkpoint_dist):
                if not checked[c_idx] and dist <= c_d:
                    checked[c_idx] = True
                    align_cm = abs(qpd_err) * 100.0
                    ang_err_deg = abs(rel_angle) * (180.0 / math.pi)
                    print(f"[NAV RANGE {c_d:4.1f}m] Align Err: {align_cm:4.1f}cm | Att Err: {ang_err_deg:3.1f}deg | Vel: {approach_vel:.3f}m/s")

            if flight_phase == PHASE_FINAL_GLIDESLOPE and -0.5 <= dist <= 0.05:
                dock_confirm += 1
                if dock_confirm >= 3:
                    hw.wait_sim_us(30_000, kick_wdt=True)
                    print(f"\n[Pilot] Stage 4 Docking Contact Complete! Pos={nav.pos_x:.2f}m | Fuel={nav.fuel_pct:.1f}%")
                    break
            else:
                dock_confirm = 0

            yaw_err = math.atan2(math.sin(yaw), math.cos(yaw))
            tau_yaw = max(-1.0, min(1.0, -(yaw_err * kp_att + omega_yaw * kd_att)))

            roll_err = math.atan2(math.sin(rel_angle), math.cos(rel_angle))
            tau_roll = max(-1.0, min(1.0, -(roll_err * kp_att + rel_omega * kd_att)))

            if flight_phase == PHASE_HEADING_ALIGN:
                if abs(yaw_err) < 0.06 and abs(omega_yaw) < 0.04:
                    phase_confirm += 1
                    if phase_confirm >= 3:
                        phase_confirm = 0
                        flight_phase = PHASE_SPIN_SYNC
                        est_target_omega = nav.omega_x - rel_omega
                        print(f"[Phase 2/4: SPIN SYNC] Heading locked! Tracking station spin (Omega={est_target_omega:.3f} rad/s)...")
                else:
                    phase_confirm = 0
            elif flight_phase == PHASE_SPIN_SYNC:
                if abs(roll_err) < 0.035 and abs(rel_omega) < 0.025 and abs(yaw_err) < 0.06:
                    phase_confirm += 1
                    if phase_confirm >= 3:
                        phase_confirm = 0
                        flight_phase = PHASE_AXIS_CENTERING
                        print("[Phase 3/4: AXIS CENTERING] Spin synchronized! Aligning with ISS laser glideslope corridor (|Y| < 3cm)...")
                else:
                    phase_confirm = 0
            elif flight_phase == PHASE_AXIS_CENTERING:
                if abs(qpd_err) < 0.030 and abs(vel_y) < 0.025 and abs(yaw_err) < 0.05 and abs(roll_err) < 0.035:
                    phase_confirm += 1
                    if phase_confirm >= 3:
                        phase_confirm = 0
                        flight_phase = PHASE_FINAL_GLIDESLOPE
                        print("[Phase 4/4: FINAL GLIDESLOPE] Corridor locked! Initiating forward approach to ISS PMA-2...")
                else:
                    phase_confirm = 0

            fy_world = -(qpd_err * kp_los + vel_y * kd_los)

            if flight_phase in (PHASE_HEADING_ALIGN, PHASE_SPIN_SYNC, PHASE_AXIS_CENTERING):
                fx_world = -approach_vel * 2.5
            else:
                if dist < 3.0:
                    desired_vel = max(v_contact_target, dist * 0.18)
                    fx_world = (desired_vel - approach_vel) * 3.5
                else:
                    desired_vel = max(v_contact_target, min(2.5, math.sqrt(dist * 0.28)))
                    fx_world = (desired_vel - approach_vel) * 2.0

            cos_a = math.cos(yaw)
            sin_a = math.sin(yaw)
            f_forward = max(-1.0, min(1.0, fx_world * cos_a + fy_world * sin_a))
            f_lateral = max(-0.8, min(0.8, -fx_world * sin_a + fy_world * cos_a))

            hw.write_cmd(
                thrust_x=f_forward,
                thrust_y=f_lateral,
                torque_z=tau_yaw,
                torque_x=tau_roll,
            )

    except KeyboardInterrupt:
        print("\n[Pilot] User aborted mission.")
    finally:
        hw.stop()
        hw.close()
        if tee:
            tee.close()


if __name__ == "__main__":
    run_pilot()
