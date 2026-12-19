#!/usr/bin/env python3
# @intent:responsibility Stage 2 Orbital Tether Climber autopilot (pilot.default.py is revert baseline)
# SpaceGuidance-FBB: Stage 2 Orbital Tether Climber (RTL /dev/uio0 + Rust sg_avionics)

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
    print("[Pilot] Stage 2: Orbital Tether Climber System Online (PL /dev/uio0 via Rust sg_avionics).")
    print("[Pilot] 100m Carbon Nanotube Cable active. Destination: GEO Orbital Dock.")
    print("[Pilot] Drive Actuators: Dual Pinch Motor Drive + Resonance Notch Filter.\n")

    STEP_US = 20_000  # 50Hz

    # 🎯 TUNE ZONE 1: 目標昇降速度と加減速ゲイン
    target_velocity = 2.5
    kp_speed = 0.85
    max_accel_step = 0.04
    brake_dist = 22.0

    # ⚡ TUNE ZONE 2: テザー振動アクティブ抑制ゲイン
    kvib_damping = 0.40

    beacon_spacing = 10.0
    total_beacons = 9
    checked_beacons = [False] * total_beacons
    current_drive_cmd = 0.0
    rupture_confirm = 0
    ruptured = False
    rupture_coast_ticks = 0
    dock_confirm = 0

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

            altitude = nav.pos_x
            velocity = nav.vel_x
            vibration = nav.aux_0
            tension = nav.load_cell if nav.load_cell > 0.0 else (10000.0 + 100.0 * max(0.0, velocity) + 50000.0 * abs(vibration))
            fuel = nav.fuel_pct

            if ruptured:
                hw.write_cmd(thrust_x=0.0)
                rupture_coast_ticks += 1
                if rupture_coast_ticks >= 125:  # 2.5s @ 50Hz free-drift telemetry coast-down
                    break
                continue

            if tension > 15000.0:
                rupture_confirm += 1
                if rupture_confirm >= 3:
                    ruptured = True
                    print(f"\n🚨 [CABLE RUPTURE] Tension exceeded limit ({tension:.0f} N > 15000 N)! Mission Failed. Coasting free-drift...")
                    hw.write_cmd(thrust_x=0.0)
                    continue
            else:
                rupture_confirm = 0

            if altitude >= 99.8:
                dock_confirm += 1
                if dock_confirm >= 3:
                    print(f"\n[Pilot] Stage 2 GEO Dock Reached! Alt={altitude:.2f}m | Fuel: {fuel:.1f}% | t={nav.timestamp_us/1e6:.2f}s")
                    break
            else:
                dock_confirm = 0

            for b_idx in range(total_beacons):
                target_alt = (b_idx + 1) * beacon_spacing
                if not checked_beacons[b_idx] and altitude >= target_alt:
                    checked_beacons[b_idx] = True
                    dev = abs(vibration)
                    print(f"[NAV BEACON {b_idx+1:02d}] Alt={target_alt:4.1f}m | Vib={dev*100:4.1f}cm | Tension={tension:5.0f}N")

            remaining_dist = max(0.0, 100.0 - altitude)
            if remaining_dist < brake_dist:
                eff_target_vel = max(0.25, min(target_velocity, 0.25 + (target_velocity - 0.25) * (remaining_dist / brake_dist)))
            else:
                eff_target_vel = target_velocity

            target_force = (eff_target_vel - velocity) * kp_speed + 0.04
            target_force = max(-0.45, min(0.95, target_force))

            delta = target_force - current_drive_cmd
            delta = max(-max_accel_step, min(max_accel_step, delta))
            current_drive_cmd += delta

            damped_drive = current_drive_cmd - (vibration * kvib_damping * 0.1)
            damped_drive = max(-1.0, min(1.0, damped_drive))

            hw.write_cmd(thrust_x=damped_drive)

    except KeyboardInterrupt:
        print("\n[Pilot] User aborted mission.")
    finally:
        hw.stop()
        hw.close()
        if tee:
            tee.close()


if __name__ == "__main__":
    run_pilot()
