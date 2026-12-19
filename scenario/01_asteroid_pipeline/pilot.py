#!/usr/bin/env python3
# @intent:responsibility Stage 1 Asteroid Pipeline autopilot (pilot.default.py is revert baseline)
# ==============================================================================
# SpaceGuidance-FBB: Stage 1 Asteroid Pipeline Inspector (3D Bank-to-Translate)
# ==============================================================================
# 本スクリプトは PS サポートライブラリ `sg_avionics` (Rustコア + ctypes) を通じて
# `/dev/uio0` (PL 側 Verilator RTL / Zynq AXI4-Lite IP) のみと通信します。
# 物理エミュレータや外部観測 JSON を直接参照する迂回経路は一切存在しません。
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
    print("[Pilot] Space Guidance System Online (PL /dev/uio0 via Rust sg_avionics).")
    print("[Pilot] 9 Checkpoint Gates active along 50m asteroid corridor.")
    print("[Pilot] Actuators Active: Dual Main Engines + 8ch RCS Thrusters + Reaction Wheel.\n")

    # 制御周期: 50Hz (20,000 us hardware clock cadence)
    STEP_US = 20_000
    dt = 0.02

    # === TUNE ZONE 1: 制御ゲインのチューニング (3D Bank-to-Translate 最適化) ===
    kp = 1.20
    kd = 0.60
    kp_roll = 2.80
    kd_roll = 3.20
    klat = 1.40
    kvlat = 2.80

    # === TUNE ZONE 2: 巡航速度の設定 ===
    target_vx = 1.15

    def calc_target_bank(x: float) -> float:
        BANK_MAX = 0.5404  # 31.0 deg (arctan(1.5 / 2.5))
        if x < 5.2:
            return 0.0
        elif x < 9.0:
            t = (x - 5.2) / 3.8
            return BANK_MAX * math.sin(t * math.pi * 0.5)
        elif x < 19.5:
            return BANK_MAX
        elif x < 24.5:
            t = (x - 19.5) / 5.0
            return BANK_MAX * math.cos(t * math.pi)
        elif x < 35.0:
            return -BANK_MAX
        elif x < 39.5:
            t = (x - 35.0) / 4.5
            return -BANK_MAX * math.cos(t * math.pi * 0.5)
        else:
            return 0.0

    gate_x_list = [5.0, 10.0, 15.0, 20.0, 25.0, 30.0, 35.0, 40.0, 45.0]
    passed_gates = set()
    in_desat = False
    goal_confirm = 0

    MAX_SLEW_RATE = 8.0
    prev_thrust_x = 0.0
    prev_lat_thrust = 0.0
    prev_vert_thrust = 0.0
    prev_rcs_torque = 0.0

    def apply_slew_rate(cmd: float, prev_cmd: float, max_rate: float, step_dt: float) -> float:
        max_delta = max_rate * step_dt
        return max(prev_cmd - max_delta, min(prev_cmd + max_delta, cmd))

    try:
        # ハードウェア安全インターロック解除 & 公式計時トリガ (CR_CTRL ENABLE | MISSION_ENGAGE)
        hw.kick_watchdog()
        hw.engage(mission_engage=True)

        # 初回ハードウェアクロック同期待ち
        wait_deadline = time.monotonic() + 5.0
        nav = hw.read_nav()
        while nav.timestamp_us == 0 and time.monotonic() < wait_deadline:
            hw.kick_watchdog()
            time.sleep(0.002)
            nav = hw.read_nav()

        prev_ctrl_ts_us = nav.timestamp_us

        while True:
            # HW_TIMESTAMP に同期して 50Hz で制御ステップを実行 (STEP_COMMIT 対応)
            nav = hw.wait_sim_us(STEP_US, kick_wdt=True)
            ctrl_dt = (nav.timestamp_us - prev_ctrl_ts_us) * 1e-6 if nav.timestamp_us > prev_ctrl_ts_us else dt
            prev_ctrl_ts_us = nav.timestamp_us

            pos_x = nav.pos_x
            pos_y = nav.pos_y
            pos_z = nav.pos_z
            vel_x = nav.vel_x
            vel_y = nav.vel_y
            vel_z = nav.vel_z
            angle = nav.yaw
            omega = nav.omega_z
            roll = nav.roll
            omega_x = nav.omega_x
            wheel_rpm = nav.rw_rpm_z
            cross_track_err = nav.cross_track_err

            nom_y = 0.0
            nom_z = 0.0
            v_lat_nom = 0.0
            v_z_nom = 0.0
            ff_ay = 0.0
            ff_az = 0.0
            k_w = math.pi / 15.0
            if 10.0 <= pos_x <= 25.0:
                ph = (pos_x - 10.0) * k_w
                nom_y = 2.5 * math.sin(ph)
                nom_z = 1.5 * math.sin(ph)
                v_lat_nom = 2.5 * k_w * math.cos(ph) * vel_x
                v_z_nom = 1.5 * k_w * math.cos(ph) * vel_x
                ff_ay = -2.5 * (k_w ** 2) * math.sin(ph) * (vel_x ** 2)
                ff_az = -1.5 * (k_w ** 2) * math.sin(ph) * (vel_x ** 2)
            elif 25.0 < pos_x <= 40.0:
                ph = (pos_x - 25.0) * k_w
                nom_y = -2.5 * math.sin(ph)
                nom_z = 1.5 * math.sin(ph)
                v_lat_nom = -2.5 * k_w * math.cos(ph) * vel_x
                v_z_nom = 1.5 * k_w * math.cos(ph) * vel_x
                ff_ay = +2.5 * (k_w ** 2) * math.sin(ph) * (vel_x ** 2)
                ff_az = -1.5 * (k_w ** 2) * math.sin(ph) * (vel_x ** 2)

            if nav.sensor_raw != 0 and nav.sensor_saturated == 0 and abs(nav.sensor_edge_q16) <= 5.0:
                error = nav.sensor_edge_q16
            else:
                dy = pos_y - nom_y
                dz = pos_z - nom_z
                error = -(dy * math.cos(roll) + dz * math.sin(roll))

            for gate_x in gate_x_list:
                if gate_x not in passed_gates and pos_x >= gate_x:
                    passed_gates.add(gate_x)
                    gate_idx = int(gate_x / 5.0)
                    dev_m = abs(cross_track_err)
                    print(
                        f"[NAV GATE {gate_idx:02d}] Reached X={gate_x:4.1f}m | "
                        f"Dev: {dev_m*100:4.1f}cm | Bank: {roll*180/math.pi:+5.1f}° | "
                        f"RW-Z: {wheel_rpm:5.0f} RPM"
                    )

            if pos_x >= 49.0:
                goal_confirm += 1
                if goal_confirm >= 3:
                    print(
                        f"\n[Pilot] Stage 1 Goal Reached! X={pos_x:.2f}m | "
                        f"Fuel: {nav.fuel_pct:.1f}% | t={nav.timestamp_us/1e6:.2f}s"
                    )
                    break
            else:
                goal_confirm = 0

            fdir_mode = 1 if nav.sensor_saturated else 0

            lookahead_x = pos_x + max(0.4, vel_x * 0.6)
            target_bank = calc_target_bank(lookahead_x)

            roll_err = target_bank - roll
            target_torque_x = (kp_roll * roll_err) - (kd_roll * omega_x)
            wheel_torque_x = -target_torque_x

            cos_a = math.cos(angle)
            sin_a = math.sin(angle)
            v_lat = -vel_x * sin_a + vel_y * cos_a
            v_fwd = vel_x * cos_a + vel_y * sin_a

            target_torque = -(kp * angle + kd * omega)

            if in_desat:
                if abs(wheel_rpm) < 1800.0:
                    in_desat = False
            else:
                if abs(wheel_rpm) > 5200.0:
                    in_desat = True

            if not in_desat:
                wheel_torque_cmd = -target_torque
                raw_rcs_torque = 0.0
            else:
                wheel_brake = -0.15 if wheel_rpm > 0 else +0.15
                wheel_torque_cmd = wheel_brake
                raw_rcs_torque = target_torque + wheel_brake

            cos_p = math.cos(roll)
            sin_p = math.sin(roll)
            ff_thrust_lat = (100.0 * (ff_ay * cos_p + ff_az * sin_p)) / 50.0
            lat_cmd = ff_thrust_lat + (klat * error) - kvlat * (v_lat - v_lat_nom)
            raw_lat_thrust = max(-1.0, min(1.0, lat_cmd))

            z_err = nom_z - pos_z
            ff_thrust_vert = (100.0 * (-ff_ay * sin_p + ff_az * cos_p)) / 50.0
            vert_cmd = ff_thrust_vert + 2.50 * z_err - 2.50 * (vel_z - v_z_nom)
            raw_vert_thrust = max(-1.0, min(1.0, vert_cmd))

            raw_thrust_x = max(-0.25, min(0.35, 0.35 * (target_vx - v_fwd)))

            step_dt = ctrl_dt if (0.005 <= ctrl_dt <= 0.1) else dt
            thrust_x = apply_slew_rate(raw_thrust_x, prev_thrust_x, MAX_SLEW_RATE, step_dt)
            lat_thrust = apply_slew_rate(raw_lat_thrust, prev_lat_thrust, MAX_SLEW_RATE, step_dt)
            vert_thrust = apply_slew_rate(raw_vert_thrust, prev_vert_thrust, MAX_SLEW_RATE, step_dt)
            rcs_torque_cmd = apply_slew_rate(raw_rcs_torque, prev_rcs_torque, MAX_SLEW_RATE, step_dt)

            prev_thrust_x = thrust_x
            prev_lat_thrust = lat_thrust
            prev_vert_thrust = vert_thrust
            prev_rcs_torque = rcs_torque_cmd

            hw.write_cmd(
                thrust_x=thrust_x,
                thrust_y=lat_thrust,
                thrust_z=vert_thrust,
                torque_z=rcs_torque_cmd,
                wheel_torque_x=wheel_torque_x,
                wheel_torque_z=wheel_torque_cmd,
                actuator_mode=fdir_mode,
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
