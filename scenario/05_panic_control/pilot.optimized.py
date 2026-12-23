#!/usr/bin/env python3
# @intent:responsibility Stage EX Panic Control detumble + 12-ch Online SysID + escape autopilot (pilot.default.py is revert baseline)
# ==============================================================================
# SpaceGuidance-FBB: Stage EX Panic Control Autopilot (RTL /dev/uio0 + Rust sg_avionics)
# ==============================================================================
# `thruster_health` 等への神視点アクセスは完全に遮断されています。
# 12ch RCS スラスタの故障特定は、実 RTL の `RCS_PULSE_MASK` パルス噴射と
# `HW_TIMESTAMP` 同期下の `IMU_GYRO_X/Y/Z` 応答による純正 Online SysID で行います。
# ==============================================================================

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

    print("\n======================================================================")
    print("  🚨 STAGE EX: EMERGENCY DEBRIS IMPACT - PANIC CONTROL AUTOPILOT 🚨   ")
    print("======================================================================")
    print("  Interface: PL /dev/uio0 via Rust sg_avionics (Zero-Oracle SysID)")
    print("  Objective: Detumble -> Online 12-ch SysID -> Escape Safe Orbit")
    print("======================================================================\n")

    STEP_US = 20_000  # 50Hz

    # === TUNE ZONE 1: デタンブル制動ゲイン ===
    kd_detumble = 2.5
    rw_gain = 1.0

    # === TUNE ZONE 2: 脱出巡航パラメータ ===
    escape_speed_target = 2.00

    THRUSTER_PROPERTIES = [
        {"name": "T0:Aft-L (Fwd)",   "fx": +20.0, "fy":   0.0, "fz":   0.0, "tau_z": -20.0},
        {"name": "T1:Aft-R (Fwd)",   "fx": +20.0, "fy":   0.0, "fz":   0.0, "tau_z": +20.0},
        {"name": "T2:Fwd-L (Rev)",   "fx": -20.0, "fy":   0.0, "fz":   0.0, "tau_z": +20.0},
        {"name": "T3:Fwd-R (Rev)",   "fx": -20.0, "fy":   0.0, "fz":   0.0, "tau_z": -20.0},
        {"name": "T4:Aft-P (Lat)",   "fx":   0.0, "fy": +20.0, "fz":   0.0, "tau_z": -20.0},
        {"name": "T5:Fwd-P (Lat)",   "fx":   0.0, "fy": +20.0, "fz":   0.0, "tau_z": +20.0},
        {"name": "T6:Aft-S (Lat)",   "fx":   0.0, "fy": -20.0, "fz":   0.0, "tau_z": +20.0},
        {"name": "T7:Fwd-S (Lat)",   "fx":   0.0, "fy": -20.0, "fz":   0.0, "tau_z": -20.0},
        {"name": "T8:Dor-F (Pitch)", "fx":   0.0, "fy":   0.0, "fz": +20.0, "tau_y": -25.0},
        {"name": "T9:Ven-F (Pitch)", "fx":   0.0, "fy":   0.0, "fz": -20.0, "tau_y": +25.0},
        {"name": "T10:Dor-A(Pitch)", "fx":   0.0, "fy":   0.0, "fz": +20.0, "tau_y": +25.0},
        {"name": "T11:Ven-A(Pitch)", "fx":   0.0, "fy":   0.0, "fz": -20.0, "tau_y": -25.0},
    ]

    healthy_thrusters = set()
    phase = 0  # 0: Panic Prologue, 1: 3D Detumble, 2: 12-ch SysID, 3: 6-DoF Escape
    detumble_hold_start_us = None
    detumble_glitch_strikes = 0
    last_logged_x = -1
    escape_confirm = 0
    fuel_confirm = 0
    panic_confirm = 0

    try:
        hw.kick_watchdog()
        hw.engage(mission_engage=True)

        wait_deadline = time.monotonic() + 5.0
        nav = hw.read_nav()
        while nav.timestamp_us == 0 and time.monotonic() < wait_deadline:
            hw.kick_watchdog()
            time.sleep(0.002)
            nav = hw.read_nav()

        start_ts_us = nav.timestamp_us

        while True:
            nav = hw.wait_sim_us(STEP_US, kick_wdt=True)

            pos_x = nav.pos_x
            pos_y = nav.pos_y
            pos_z = nav.pos_z
            vel_x = nav.vel_x
            vel_y = nav.vel_y
            vel_z = nav.vel_z
            angle = nav.yaw
            omega_x = nav.omega_x
            omega_y = nav.omega_y
            omega_z = nav.omega_z
            roll = nav.roll
            pitch = nav.pitch
            fuel = nav.fuel_pct

            omega_mag = math.sqrt(omega_x**2 + omega_y**2 + omega_z**2)

            if phase == 3 and pos_x >= 35.0:
                escape_confirm += 1
                if escape_confirm >= 3:
                    hw.wait_sim_us(30_000, kick_wdt=True)
                    print(f"\n[Pilot] Stage EX Escape Complete! Pos=({pos_x:.2f}, {pos_y:+.2f}, {pos_z:+.2f})m | Fuel={fuel:.1f}%")
                    break
            else:
                escape_confirm = 0

            if fuel <= 0.0:
                fuel_confirm += 1
                if fuel_confirm >= 3:
                    print("\n[EMERGENCY] Propellant depleted! Mission Failed.")
                    break
            else:
                fuel_confirm = 0

            if phase == 0:
                elapsed_panic = (nav.timestamp_us - start_ts_us) * 1e-6
                hw.write_cmd(actuator_mode=0)
                if elapsed_panic >= 0.62 and omega_mag > 0.8:
                    panic_confirm += 1
                    if panic_confirm >= 1:
                        panic_confirm = 0
                        print("\n\n[PHASE 1 ENGAGED] Autonomous 6-DoF Recovery: Engaging 3-Axis Reaction Wheels & RCS Damping!")
                        phase = 1
                else:
                    panic_confirm = 0

            elif phase == 1:
                rw_torque_z = -rw_gain * math.copysign(1.0, omega_z) if abs(omega_z) > 0.02 else 0.0
                rw_torque_x = -rw_gain * math.copysign(1.0, omega_x) if abs(omega_x) > 0.02 else 0.0
                rw_torque_y = -rw_gain * math.copysign(1.0, omega_y) if abs(omega_y) > 0.02 else 0.0

                rcs_torque_z = -kd_detumble * omega_z
                rcs_torque_y = -kd_detumble * omega_y

                hw.write_cmd(
                    torque_z=rcs_torque_z,
                    torque_y=rcs_torque_y,
                    wheel_torque_x=rw_torque_x,
                    wheel_torque_y=rw_torque_y,
                    wheel_torque_z=rw_torque_z,
                    actuator_mode=1,
                )

                if omega_mag < 0.05:
                    detumble_glitch_strikes = 0
                    if detumble_hold_start_us is None:
                        detumble_hold_start_us = nav.timestamp_us
                    elif (nav.timestamp_us - detumble_hold_start_us) >= 550_000:
                        print(f"\n[PHASE 1 COMPLETE] Spacecraft 3D Detumbled! (|omega|={omega_mag:.4f} rad/s)")
                        print("[PHASE 2 ENGAGED] Starting Online System Identification (12-ch SysID)...")
                        phase = 2
                        detumble_hold_start_us = None
                else:
                    detumble_glitch_strikes += 1
                    if detumble_glitch_strikes >= 2:
                        detumble_hold_start_us = None

            elif phase == 2:
                hw.write_cmd(actuator_mode=2)
                hw.wait_sim_us(30_000, kick_wdt=True)

                for idx in range(12):
                    wa_x = wa_y = wa_z = delta_w = 0.0
                    for _attempt in range(2):
                        hw.kick_watchdog()
                        nav_b = hw.read_nav()
                        wb_x, wb_y, wb_z = nav_b.omega_x, nav_b.omega_y, nav_b.omega_z

                        hw.write_cmd(rcs_pulse_mask=(1 << idx), actuator_mode=2)
                        nav_a = hw.wait_sim_us(30_000, kick_wdt=True)
                        hw.write_cmd(rcs_pulse_mask=0, actuator_mode=2)

                        wa_x, wa_y, wa_z = nav_a.omega_x, nav_a.omega_y, nav_a.omega_z
                        delta_w = math.sqrt((wa_x - wb_x)**2 + (wa_y - wb_y)**2 + (wa_z - wb_z)**2)
                        if delta_w <= 0.80:
                            break
                        hw.wait_sim_us(20_000, kick_wdt=True)
                    is_ok = 0.010 < delta_w <= 0.80
                    name = THRUSTER_PROPERTIES[idx]["name"]
                    if is_ok:
                        healthy_thrusters.add(idx)
                        print(f"  ✓ Thruster {name}: HEALTHY (Response |Δω| = {delta_w:+.4f} rad/s)")
                    else:
                        print(f"  ✗ Thruster {name}: DAMAGED / DEAD (Zero response)")

                    hw.write_cmd(
                        wheel_torque_x=max(-0.6, min(0.6, -2.0 * wa_x)),
                        wheel_torque_y=max(-0.6, min(0.6, -2.0 * wa_y)),
                        wheel_torque_z=max(-0.6, min(0.6, -2.0 * wa_z)),
                        actuator_mode=2,
                    )
                    hw.wait_sim_us(20_000, kick_wdt=True)
                    hw.write_cmd(actuator_mode=2)

                print(f"\n[PHASE 2 COMPLETE] Healthy Thrusters Identified: {sorted(list(healthy_thrusters))}")
                print("[PHASE 3 ENGAGED] Initiating Control Allocation & 6-DoF Escape Burn...")
                phase = 3

            elif phase == 3:
                burn_mask = 0
                target_att = 0.0

                if 0 in healthy_thrusters and 1 in healthy_thrusters:
                    burn_mask = (1 << 0) | (1 << 1)
                    target_att = 0.0
                elif 0 in healthy_thrusters and 5 in healthy_thrusters:
                    burn_mask = (1 << 0) | (1 << 5)
                    target_att = -math.pi / 4.0
                elif 0 in healthy_thrusters and 6 in healthy_thrusters:
                    burn_mask = (1 << 0) | (1 << 6)
                    target_att = math.pi / 4.0
                elif 1 in healthy_thrusters and 4 in healthy_thrusters:
                    burn_mask = (1 << 1) | (1 << 4)
                    target_att = -math.pi / 4.0
                elif 1 in healthy_thrusters and 7 in healthy_thrusters:
                    burn_mask = (1 << 1) | (1 << 7)
                    target_att = math.pi / 4.0
                elif 4 in healthy_thrusters and 5 in healthy_thrusters:
                    burn_mask = (1 << 4) | (1 << 5)
                    target_att = -math.pi / 2.0
                elif 6 in healthy_thrusters and 7 in healthy_thrusters:
                    burn_mask = (1 << 6) | (1 << 7)
                    target_att = math.pi / 2.0
                else:
                    burn_mask = (1 << 0) if 0 in healthy_thrusters else (1 << 1)
                    target_att = 0.0

                vy_desired = max(-0.45, min(0.45, -0.50 * pos_y))
                vy_err = vy_desired - vel_y
                vz_desired = max(-0.25, min(0.25, -0.50 * pos_z))
                vz_err = vz_desired - vel_z

                los_bias = 0.70 * vy_err - 0.25 * pos_y
                steer_target = max(target_att - 0.65, min(target_att + 0.65, target_att + los_bias))

                att_err = steer_target - angle
                while att_err > math.pi:
                    att_err -= 2.0 * math.pi
                while att_err < -math.pi:
                    att_err += 2.0 * math.pi

                wheel_cmd_z = max(-0.8, min(0.8, 1.8 * att_err - 0.9 * omega_z))
                wheel_cmd_x = max(-0.8, min(0.8, -1.5 * roll - 0.8 * omega_x))
                wheel_cmd_y = max(-0.8, min(0.8, -1.5 * pitch - 0.8 * omega_y))

                # Z-axis (dorsal/ventral) control allocation with single-thruster fallback
                # Compensate induced pitch torque on RW-Y when firing an asymmetric single thruster.
                vert_mask = 0
                vz_deadband = 0.12
                if vz_err > vz_deadband:
                    if 8 in healthy_thrusters and 10 in healthy_thrusters:
                        vert_mask = (1 << 8) | (1 << 10)
                    elif 8 in healthy_thrusters:
                        vert_mask = (1 << 8)
                        wheel_cmd_y = max(-1.0, min(1.0, wheel_cmd_y + 0.5))
                    elif 10 in healthy_thrusters:
                        vert_mask = (1 << 10)
                        wheel_cmd_y = max(-1.0, min(1.0, wheel_cmd_y - 0.5))
                elif vz_err < -vz_deadband:
                    if 9 in healthy_thrusters and 11 in healthy_thrusters:
                        vert_mask = (1 << 9) | (1 << 11)
                    elif 9 in healthy_thrusters:
                        vert_mask = (1 << 9)
                        wheel_cmd_y = max(-1.0, min(1.0, wheel_cmd_y - 0.5))
                    elif 11 in healthy_thrusters:
                        vert_mask = (1 << 11)
                        wheel_cmd_y = max(-1.0, min(1.0, wheel_cmd_y + 0.5))

                is_aligned = abs(att_err) < 0.14
                needs_cross_corr = (abs(pos_y) > 0.20 or abs(vel_y) > 0.08) and vel_x < 2.8
                fwd_burn = burn_mask if (is_aligned and (vel_x < escape_speed_target or needs_cross_corr)) else 0
                active_burn = fwd_burn | vert_mask

                hw.write_cmd(
                    wheel_torque_x=wheel_cmd_x,
                    wheel_torque_y=wheel_cmd_y,
                    wheel_torque_z=wheel_cmd_z,
                    rcs_pulse_mask=active_burn,
                    actuator_mode=3,
                )

                if int(pos_x) % 5 == 0 and int(pos_x) != last_logged_x:
                    last_logged_x = int(pos_x)
                    r_c = math.sqrt(pos_y**2 + pos_z**2)
                    print(
                        f"  [CRUISE] X={pos_x:4.1f}m | Y={pos_y:+5.2f}m Z={pos_z:+5.2f}m (r={r_c:4.2f}m) | "
                        f"Vx={vel_x:4.2f} Vy={vel_y:+4.2f} Vz={vel_z:+4.2f} m/s | Yaw={angle*57.3:+5.1f}° | Burn=0x{active_burn:03X}"
                    )

    except KeyboardInterrupt:
        print("\n[Pilot] Manual abort.")
    finally:
        hw.stop()
        hw.close()
        if tee:
            tee.close()


if __name__ == "__main__":
    run_pilot()
