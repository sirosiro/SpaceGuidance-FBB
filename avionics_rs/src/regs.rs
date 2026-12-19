// @intent:responsibility /dev/uio0 MMIO register offsets (0x00-0xA0), bitmasks, and Q16.16 helpers
//! Hardware MMIO Register Offsets (space_guidance_top.v, Base 0x43C0_0000)

pub const UIO_MAP_SIZE: usize = 4096;

pub const REG_CR_CTRL: usize = 0x00;
pub const REG_SR_STATUS: usize = 0x04;
pub const REG_SENSOR_RAW: usize = 0x08;
pub const REG_SENSOR_EDGE: usize = 0x0C;
pub const REG_THRUST_CMD_X: usize = 0x10;
pub const REG_THRUST_CMD_Y: usize = 0x14;
pub const REG_THRUST_CMD_Z: usize = 0x18;
pub const REG_TORQUE_CMD: usize = 0x1C;
pub const REG_SAFETY_LIMIT: usize = 0x20;
pub const REG_WATCHDOG_KICK: usize = 0x24;
pub const REG_CHAOS_FAULT_INJ: usize = 0x28;
pub const REG_WHEEL_TORQUE_CMD: usize = 0x2C;
pub const REG_TORQUE_CMD_X: usize = 0x30;
pub const REG_TORQUE_CMD_Y: usize = 0x34;
pub const REG_WHEEL_TORQUE_X: usize = 0x38;
pub const REG_WHEEL_TORQUE_Y: usize = 0x3C;
pub const REG_RCS_PULSE_MASK: usize = 0x40;
pub const REG_ACTUATOR_MODE: usize = 0x44;

pub const REG_HW_TIMESTAMP_LO: usize = 0x48;
pub const REG_HW_TIMESTAMP_HI: usize = 0x4C;
pub const REG_IMU_GYRO_X: usize = 0x50;
pub const REG_IMU_GYRO_Y: usize = 0x54;
pub const REG_IMU_GYRO_Z: usize = 0x58;
pub const REG_IMU_ACCEL_X: usize = 0x5C;
pub const REG_IMU_ACCEL_Y: usize = 0x60;
pub const REG_IMU_ACCEL_Z: usize = 0x64;
pub const REG_STAR_ROLL: usize = 0x68;
pub const REG_STAR_PITCH: usize = 0x6C;
pub const REG_STAR_YAW: usize = 0x70;
pub const REG_RANGE_X: usize = 0x74;
pub const REG_RANGE_Y: usize = 0x78;
pub const REG_RANGE_Z: usize = 0x7C;
pub const REG_RW_TACH_X: usize = 0x80;
pub const REG_RW_TACH_Y: usize = 0x84;
pub const REG_RW_TACH_Z: usize = 0x88;
pub const REG_TANK_FUEL_Q16: usize = 0x8C;
pub const REG_LOAD_CELL_Q16: usize = 0x90;
pub const REG_AUX_SENSOR_0: usize = 0x94;
pub const REG_AUX_SENSOR_1: usize = 0x98;
pub const REG_HW_CAP_INFO: usize = 0x9C;
pub const REG_STEP_COMMIT: usize = 0xA0;

// CR_CTRL Bits
pub const CR_ENABLE: u32 = 1 << 0;
pub const CR_MANUAL_ESTOP: u32 = 1 << 1;
pub const CR_FAULT_CLEAR: u32 = 1 << 2;
pub const CR_MISSION_ENGAGE: u32 = 1 << 3;

// SR_STATUS Bits
pub const SR_ENABLED: u32 = 1 << 0;
pub const SR_ESTOP_TRIPPED: u32 = 1 << 1;
pub const SR_SEU_ALERT: u32 = 1 << 2;
pub const SR_WDG_TIMEOUT: u32 = 1 << 3;
pub const SR_SENSOR_SATURATED: u32 = 1 << 4;

#[inline]
pub fn q16_to_f64(raw: u32) -> f64 {
    (raw as i32 as f64) / 65536.0
}

/// Unsigned Q16.16 fixed-point decode (0.0 .. 65535.99998) for strictly non-negative channels (e.g., `TANK_FUEL_Q16`).
#[inline]
pub fn uq16_to_f64(raw: u32) -> f64 {
    (raw as f64) / 65536.0
}

#[inline]
pub fn f64_to_q16(val: f64) -> u32 {
    let scaled = (val * 65536.0).round();
    let clamped = if scaled > 2147483647.0 {
        2147483647.0
    } else if scaled < -2147483648.0 {
        -2147483648.0
    } else {
        scaled
    };
    (clamped as i32) as u32
}
