// @intent:responsibility Zero-dependency Rust avionics HAL, navigator, and C-FFI crate entry point
//! Zero-dependency Rust Avionics HAL & Navigator Library for SpaceGuidance-FBB

pub mod regs;
pub mod hal;
pub mod navigator;
pub mod ffi;

pub use ffi::*;
pub use hal::{RegBus, SgControlCmd, SgRawRegs, UioMmio};
pub use navigator::{Navigator, SgNavState};
pub use regs::{f64_to_q16, q16_to_f64, uq16_to_f64};

#[cfg(test)]
mod tests {
    use super::*;
    use core::cell::RefCell;

    struct MockBus {
        words: RefCell<[u32; 64]>,
    }

    impl MockBus {
        fn new() -> Self {
            Self {
                words: RefCell::new([0u32; 64]),
            }
        }
    }

    impl RegBus for MockBus {
        fn read_u32(&self, offset: usize) -> u32 {
            self.words.borrow()[offset >> 2]
        }
        fn write_u32(&self, offset: usize, val: u32) {
            self.words.borrow_mut()[offset >> 2] = val;
        }
    }

    #[test]
    fn test_q16_roundtrip() {
        for &v in &[0.0, 1.0, -1.0, 0.5404, -3.14159, 49.5] {
            let encoded = f64_to_q16(v);
            let decoded = q16_to_f64(encoded);
            assert!((decoded - v).abs() < 2e-5, "v={v} decoded={decoded}");
        }
    }

    #[test]
    fn test_hal_write_and_read() {
        let bus = MockBus::new();
        let cmd = SgControlCmd {
            thrust_x: 0.5,
            thrust_y: -0.25,
            thrust_z: 0.125,
            torque_x: 0.1,
            torque_y: -0.2,
            torque_z: 0.75,
            wheel_torque_x: -0.5,
            wheel_torque_y: 0.25,
            wheel_torque_z: -0.75,
            rcs_pulse_mask: 0x1FFF, // masked to 12 bits
            actuator_mode: 2,
            ctrl_flags: regs::CR_ENABLE | regs::CR_MISSION_ENGAGE,
        };
        hal::write_control_cmd(&bus, &cmd);
        assert_eq!(bus.read_u32(regs::REG_THRUST_CMD_X), 0x0000_8000);
        assert!((q16_to_f64(bus.read_u32(regs::REG_THRUST_CMD_Y)) + 0.25).abs() < 1e-5);
        assert_eq!(bus.read_u32(regs::REG_RCS_PULSE_MASK), 0x0FFF);
        assert_eq!(bus.read_u32(regs::REG_CR_CTRL), regs::CR_ENABLE | regs::CR_MISSION_ENGAGE);
        hal::commit_step(&bus);
        assert_eq!(bus.read_u32(regs::REG_STEP_COMMIT), 1);
    }

    #[test]
    fn test_navigator_velocity_estimation() {
        let mut nav = Navigator::new();
        let mut raw = SgRawRegs {
            hw_cap_info: 0x5347_0201,
            sr_status: regs::SR_ENABLED,
            hw_timestamp_us: 10_000,
            range_q16: [0, 0, 0],
            imu_accel_q16: [f64_to_q16(1.0) as i32, 0, 0],
            ..Default::default()
        };
        let s0 = nav.update(&raw);
        assert_eq!(s0.enabled, 1);
        assert_eq!(s0.stage_profile, 1);
        assert_eq!(s0.vel_x, 0.0);

        // Simulate steady velocity 1.20 m/s over dt = 0.01s
        for k in 1..=20 {
            raw.hw_timestamp_us = 10_000 + k * 10_000;
            raw.range_q16[0] = f64_to_q16(1.20 * (k as f64) * 0.01) as i32;
            raw.imu_accel_q16[0] = 0;
            let st = nav.update(&raw);
            if k == 20 {
                assert!((st.vel_x - 1.20).abs() < 1e-3, "vel_x={}", st.vel_x);
                assert!((st.dt_s - 0.01).abs() < 1e-9);
                assert_eq!(st.nav_glitch_detected, 0);
            }
        }
    }

    #[test]
    fn test_navigator_fdir_bit26_pos_and_velocity_protection() {
        let mut nav = Navigator::new();
        let mut raw = SgRawRegs {
            hw_cap_info: 0x5347_0204, // stage 4
            sr_status: regs::SR_ENABLED,
            hw_timestamp_us: 10_000,
            tank_fuel_q16: f64_to_q16(99.9),
            ..Default::default()
        };
        let _ = nav.update(&raw);
        raw.hw_timestamp_us = 20_000;
        raw.range_q16[0] = 0x0000_02E0; // ~0.0112 m
        let s1 = nav.update(&raw);
        assert_eq!(s1.nav_glitch_detected, 0);

        // Inject exact bit-26 warp from incident (0x000002E0 -> 0x040002E0 = +1024.0112 m)
        raw.hw_timestamp_us = 30_000;
        raw.range_q16[0] = 0x0400_02E0_u32 as i32;
        let s2 = nav.update(&raw);
        assert_eq!(s2.nav_glitch_detected, 1);
        assert!(s2.pos_x < 1.0, "Warp pos_x leaked through: {}", s2.pos_x);
        assert!(s2.vel_x.abs() < 5.0, "Velocity polluted by warp: {}", s2.vel_x);

        // Recovery on next normal step
        raw.hw_timestamp_us = 40_000;
        raw.range_q16[0] = 0x0000_0300;
        let s3 = nav.update(&raw);
        assert_eq!(s3.nav_glitch_detected, 0);
        assert!(s3.pos_x < 1.0);
        assert!(s3.vel_x.abs() < 5.0);
    }

    #[test]
    fn test_navigator_fdir_fuel_timestamp_stage_wrap_and_debris() {
        let mut nav = Navigator::new();
        let mut raw = SgRawRegs {
            hw_cap_info: 0x5347_0205, // stage 5
            sr_status: regs::SR_ENABLED,
            hw_timestamp_us: 10_000,
            tank_fuel_q16: f64_to_q16(99.5),
            star_att_q16: [0, 0, f64_to_q16(3.12) as i32],
            ..Default::default()
        };
        let _ = nav.update(&raw);

        // Fuel bit-31 flip -> unsigned >100.5 -> rejected; timestamp bit-32 flip -> +10ms virtual step
        raw.hw_timestamp_us = 20_000 + (1u64 << 32);
        raw.tank_fuel_q16 = f64_to_q16(99.5) ^ 0x8000_0000;
        raw.hw_cap_info = 0x5347_0201; // corrupted stage profile
        // Debris impact impulse (~3.0 rad/s) inside Stage 5 envelope must pass cleanly
        raw.imu_gyro_q16[2] = f64_to_q16(3.0) as i32;
        // Yaw wrap across +pi -> -pi must pass cleanly
        raw.star_att_q16[2] = f64_to_q16(-3.13) as i32;

        let s = nav.update(&raw);
        assert_eq!(s.nav_glitch_detected, 1);
        assert_eq!(s.stage_profile, 5);
        assert_eq!(s.timestamp_us, 20_000);
        assert!((s.fuel_pct - 99.5).abs() < 1e-4, "fuel_pct={}", s.fuel_pct);
        assert!((s.omega_z - 3.0).abs() < 1e-4, "debris omega_z={}", s.omega_z);
        assert!((s.yaw + 3.13).abs() < 1e-4, "yaw wrap blocked: {}", s.yaw);

        // Duplicate poll with same raw timestamp must not count as 2nd step or drift timestamp
        let s_dup = nav.update(&raw);
        assert_eq!(s_dup.timestamp_us, 20_000);

        // Next real step resynchronizes seamlessly
        raw.hw_timestamp_us = 30_000;
        raw.tank_fuel_q16 = f64_to_q16(99.4);
        raw.hw_cap_info = 0x5347_0205;
        let s_next = nav.update(&raw);
        assert_eq!(s_next.timestamp_us, 30_000);
        assert_eq!(s_next.nav_glitch_detected, 0);
        assert!((s_next.fuel_pct - 99.4).abs() < 1e-4);
    }

    #[test]
    fn test_navigator_stage3_packed_sensor_edge_no_false_glitch() {
        let mut nav = Navigator::new();
        let packed_edge = ((2u32 << 24) | (3u32 << 20) | (1u32 << 16) | 3000u32) as i32;
        let raw = SgRawRegs {
            hw_cap_info: 0x5347_0203, // stage 3
            sr_status: regs::SR_ENABLED,
            hw_timestamp_us: 10_000,
            sensor_edge: packed_edge,
            tank_fuel_q16: f64_to_q16(100.0),
            ..Default::default()
        };
        let s = nav.update(&raw);
        assert_eq!(s.stage_profile, 3);
        assert_eq!(s.nav_glitch_detected, 0, "Stage 3 packed SENSOR_EDGE falsely tripped glitch flag!");
        assert_eq!(s.sensor_edge_raw, packed_edge);
    }
}
