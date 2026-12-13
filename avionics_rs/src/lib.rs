//! Zero-dependency Rust Avionics HAL & Navigator Library for SpaceGuidance-FBB

pub mod regs;
pub mod hal;
pub mod navigator;
pub mod ffi;

pub use ffi::*;
pub use hal::{RegBus, SgControlCmd, SgRawRegs, UioMmio};
pub use navigator::{Navigator, SgNavState};
pub use regs::{f64_to_q16, q16_to_f64};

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
            }
        }
    }
}
