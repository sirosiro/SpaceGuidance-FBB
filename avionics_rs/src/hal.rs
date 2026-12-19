// @intent:responsibility RegBus trait, /dev/uio0 mmap driver, command writes, and commit_step()
use core::ffi::{c_char, c_int, c_void};
use core::ptr::{read_volatile, write_volatile};
use core::sync::atomic::{fence, Ordering};
use std::ffi::CString;

use crate::regs::*;

const O_RDWR: c_int = 2;
const PROT_READ: c_int = 1;
const PROT_WRITE: c_int = 2;
const MAP_SHARED: c_int = 1;
const MAP_FAILED: *mut c_void = (!0usize) as *mut c_void;

extern "C" {
    fn open(pathname: *const c_char, flags: c_int, ...) -> c_int;
    fn close(fd: c_int) -> c_int;
    fn mmap(
        addr: *mut c_void,
        length: usize,
        prot: c_int,
        flags: c_int,
        fd: c_int,
        offset: isize,
    ) -> *mut c_void;
    fn munmap(addr: *mut c_void, length: usize) -> c_int;
}

#[repr(C)]
#[derive(Clone, Copy, Debug, Default)]
pub struct SgRawRegs {
    pub hw_timestamp_us: u64,
    pub cr_ctrl: u32,
    pub sr_status: u32,
    pub sensor_raw: u32,
    pub sensor_edge: i32,
    pub imu_gyro_q16: [i32; 3],
    pub imu_accel_q16: [i32; 3],
    pub star_att_q16: [i32; 3],
    pub range_q16: [i32; 3],
    pub rw_tach_q16: [i32; 3],
    pub tank_fuel_q16: u32,
    pub load_cell_q16: i32,
    pub aux_sensor_0_q16: i32,
    pub aux_sensor_1_q16: i32,
    pub hw_cap_info: u32,
}

#[repr(C)]
#[derive(Clone, Copy, Debug, Default)]
pub struct SgControlCmd {
    pub thrust_x: f64,
    pub thrust_y: f64,
    pub thrust_z: f64,
    pub torque_x: f64,
    pub torque_y: f64,
    pub torque_z: f64,
    pub wheel_torque_x: f64,
    pub wheel_torque_y: f64,
    pub wheel_torque_z: f64,
    pub rcs_pulse_mask: u32,
    pub actuator_mode: u32,
    pub ctrl_flags: u32,
}

pub trait RegBus {
    fn read_u32(&self, offset: usize) -> u32;
    fn write_u32(&self, offset: usize, val: u32);
}

pub struct UioMmio {
    fd: c_int,
    ptr: *mut u8,
    size: usize,
}

unsafe impl Send for UioMmio {}

impl UioMmio {
    pub fn open(path: &str) -> Result<Self, i32> {
        let c_path = CString::new(path).map_err(|_| -22)?;
        let fd = unsafe { open(c_path.as_ptr(), O_RDWR) };
        if fd < 0 {
            return Err(-1);
        }
        let mapped = unsafe {
            mmap(
                core::ptr::null_mut(),
                UIO_MAP_SIZE,
                PROT_READ | PROT_WRITE,
                MAP_SHARED,
                fd,
                0,
            )
        };
        if mapped == MAP_FAILED || mapped.is_null() {
            unsafe {
                close(fd);
            }
            return Err(-2);
        }
        Ok(Self {
            fd,
            ptr: mapped as *mut u8,
            size: UIO_MAP_SIZE,
        })
    }
}

impl Drop for UioMmio {
    fn drop(&mut self) {
        if !self.ptr.is_null() && self.ptr as *mut c_void != MAP_FAILED {
            unsafe {
                munmap(self.ptr as *mut c_void, self.size);
            }
        }
        if self.fd >= 0 {
            unsafe {
                close(self.fd);
            }
        }
    }
}

impl RegBus for UioMmio {
    #[inline]
    fn read_u32(&self, offset: usize) -> u32 {
        assert!(offset + 4 <= self.size && (offset & 3) == 0);
        unsafe { read_volatile(self.ptr.add(offset) as *const u32) }
    }

    #[inline]
    fn write_u32(&self, offset: usize, val: u32) {
        assert!(offset + 4 <= self.size && (offset & 3) == 0);
        unsafe { write_volatile(self.ptr.add(offset) as *mut u32, val) }
    }
}

pub fn read_raw_regs<B: RegBus>(bus: &B) -> SgRawRegs {
    // Torn-read safe 64-bit hardware timestamp read
    let mut ts_hi = bus.read_u32(REG_HW_TIMESTAMP_HI);
    let mut ts_lo = bus.read_u32(REG_HW_TIMESTAMP_LO);
    for _ in 0..3 {
        let hi2 = bus.read_u32(REG_HW_TIMESTAMP_HI);
        if hi2 == ts_hi {
            break;
        }
        ts_hi = hi2;
        ts_lo = bus.read_u32(REG_HW_TIMESTAMP_LO);
    }

    SgRawRegs {
        hw_timestamp_us: ((ts_hi as u64) << 32) | (ts_lo as u64),
        cr_ctrl: bus.read_u32(REG_CR_CTRL),
        sr_status: bus.read_u32(REG_SR_STATUS),
        sensor_raw: bus.read_u32(REG_SENSOR_RAW),
        sensor_edge: bus.read_u32(REG_SENSOR_EDGE) as i32,
        imu_gyro_q16: [
            bus.read_u32(REG_IMU_GYRO_X) as i32,
            bus.read_u32(REG_IMU_GYRO_Y) as i32,
            bus.read_u32(REG_IMU_GYRO_Z) as i32,
        ],
        imu_accel_q16: [
            bus.read_u32(REG_IMU_ACCEL_X) as i32,
            bus.read_u32(REG_IMU_ACCEL_Y) as i32,
            bus.read_u32(REG_IMU_ACCEL_Z) as i32,
        ],
        star_att_q16: [
            bus.read_u32(REG_STAR_ROLL) as i32,
            bus.read_u32(REG_STAR_PITCH) as i32,
            bus.read_u32(REG_STAR_YAW) as i32,
        ],
        range_q16: [
            bus.read_u32(REG_RANGE_X) as i32,
            bus.read_u32(REG_RANGE_Y) as i32,
            bus.read_u32(REG_RANGE_Z) as i32,
        ],
        rw_tach_q16: [
            bus.read_u32(REG_RW_TACH_X) as i32,
            bus.read_u32(REG_RW_TACH_Y) as i32,
            bus.read_u32(REG_RW_TACH_Z) as i32,
        ],
        tank_fuel_q16: bus.read_u32(REG_TANK_FUEL_Q16),
        load_cell_q16: bus.read_u32(REG_LOAD_CELL_Q16) as i32,
        aux_sensor_0_q16: bus.read_u32(REG_AUX_SENSOR_0) as i32,
        aux_sensor_1_q16: bus.read_u32(REG_AUX_SENSOR_1) as i32,
        hw_cap_info: bus.read_u32(REG_HW_CAP_INFO),
    }
}

pub fn write_control_cmd<B: RegBus>(bus: &B, cmd: &SgControlCmd) {
    bus.write_u32(REG_THRUST_CMD_X, f64_to_q16(cmd.thrust_x));
    bus.write_u32(REG_THRUST_CMD_Y, f64_to_q16(cmd.thrust_y));
    bus.write_u32(REG_THRUST_CMD_Z, f64_to_q16(cmd.thrust_z));
    bus.write_u32(REG_TORQUE_CMD, f64_to_q16(cmd.torque_z));
    bus.write_u32(REG_TORQUE_CMD_X, f64_to_q16(cmd.torque_x));
    bus.write_u32(REG_TORQUE_CMD_Y, f64_to_q16(cmd.torque_y));
    bus.write_u32(REG_WHEEL_TORQUE_CMD, f64_to_q16(cmd.wheel_torque_z));
    bus.write_u32(REG_WHEEL_TORQUE_X, f64_to_q16(cmd.wheel_torque_x));
    bus.write_u32(REG_WHEEL_TORQUE_Y, f64_to_q16(cmd.wheel_torque_y));
    bus.write_u32(REG_RCS_PULSE_MASK, cmd.rcs_pulse_mask & 0x0FFF);
    bus.write_u32(REG_ACTUATOR_MODE, cmd.actuator_mode);
    if cmd.ctrl_flags != 0 {
        bus.write_u32(REG_CR_CTRL, cmd.ctrl_flags);
    }
}

pub fn commit_step<B: RegBus>(bus: &B) {
    fence(Ordering::Release);
    bus.write_u32(REG_STEP_COMMIT, 1);
}
