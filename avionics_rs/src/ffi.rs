// @intent:responsibility C-ABI (extern C) bindings exported in libsg_avionics.so for Python/C++ callers
use core::ffi::{c_char, CStr};

use crate::hal::{commit_step, read_raw_regs, write_control_cmd, RegBus, SgControlCmd, SgRawRegs, UioMmio};
use crate::navigator::{Navigator, SgNavState};
use crate::regs::*;

pub struct SgHandle {
    pub(crate) mmio: UioMmio,
    pub(crate) nav: Navigator,
}

#[no_mangle]
pub unsafe extern "C" fn sg_open(uio_path: *const c_char) -> *mut SgHandle {
    let path_str = if uio_path.is_null() {
        "/dev/uio0"
    } else {
        match CStr::from_ptr(uio_path).to_str() {
            Ok(s) => s,
            Err(_) => return core::ptr::null_mut(),
        }
    };
    match UioMmio::open(path_str) {
        Ok(mmio) => Box::into_raw(Box::new(SgHandle {
            mmio,
            nav: Navigator::new(),
        })),
        Err(_) => core::ptr::null_mut(),
    }
}

#[no_mangle]
pub unsafe extern "C" fn sg_close(handle: *mut SgHandle) {
    if !handle.is_null() {
        drop(Box::from_raw(handle));
    }
}

#[no_mangle]
pub unsafe extern "C" fn sg_read_raw(handle: *mut SgHandle, out: *mut SgRawRegs) -> i32 {
    if handle.is_null() || out.is_null() {
        return -1;
    }
    let h = &*handle;
    *out = read_raw_regs(&h.mmio);
    0
}

#[no_mangle]
pub unsafe extern "C" fn sg_read_nav(handle: *mut SgHandle, out: *mut SgNavState) -> i32 {
    if handle.is_null() || out.is_null() {
        return -1;
    }
    let h = &mut *handle;
    let raw = read_raw_regs(&h.mmio);
    *out = h.nav.update(&raw);
    0
}

#[no_mangle]
pub unsafe extern "C" fn sg_write_cmd(handle: *mut SgHandle, cmd: *const SgControlCmd) -> i32 {
    if handle.is_null() || cmd.is_null() {
        return -1;
    }
    let h = &*handle;
    write_control_cmd(&h.mmio, &*cmd);
    0
}

#[no_mangle]
pub unsafe extern "C" fn sg_kick_watchdog(handle: *mut SgHandle) -> i32 {
    if handle.is_null() {
        return -1;
    }
    (&*handle).mmio.write_u32(REG_WATCHDOG_KICK, 1);
    0
}

#[no_mangle]
pub unsafe extern "C" fn sg_set_enable(handle: *mut SgHandle, enable: u8, mission_engage: u8) -> i32 {
    if handle.is_null() {
        return -1;
    }
    let mut val = 0u32;
    if enable != 0 {
        val |= CR_ENABLE;
    }
    if mission_engage != 0 {
        val |= CR_MISSION_ENGAGE;
    }
    (&*handle).mmio.write_u32(REG_CR_CTRL, val);
    0
}

#[no_mangle]
pub unsafe extern "C" fn sg_trigger_estop(handle: *mut SgHandle) -> i32 {
    if handle.is_null() {
        return -1;
    }
    (&*handle).mmio.write_u32(REG_CR_CTRL, CR_ENABLE | CR_MANUAL_ESTOP);
    0
}

#[no_mangle]
pub unsafe extern "C" fn sg_clear_faults(handle: *mut SgHandle) -> i32 {
    if handle.is_null() {
        return -1;
    }
    let mmio = &(&*handle).mmio;
    mmio.write_u32(REG_CHAOS_FAULT_INJ, 0);
    mmio.write_u32(REG_CR_CTRL, CR_ENABLE | CR_FAULT_CLEAR);
    0
}

#[no_mangle]
pub unsafe extern "C" fn sg_inject_seu(handle: *mut SgHandle, enable: u8) -> i32 {
    if handle.is_null() {
        return -1;
    }
    (&*handle).mmio.write_u32(REG_CHAOS_FAULT_INJ, if enable != 0 { 1 } else { 0 });
    0
}

#[no_mangle]
pub unsafe extern "C" fn sg_set_safety_limit(handle: *mut SgHandle, limit: f64) -> i32 {
    if handle.is_null() {
        return -1;
    }
    (&*handle).mmio.write_u32(REG_SAFETY_LIMIT, f64_to_q16(limit.abs()));
    0
}

#[no_mangle]
pub unsafe extern "C" fn sg_commit_step(handle: *mut SgHandle) -> i32 {
    if handle.is_null() {
        return -1;
    }
    commit_step(&(&*handle).mmio);
    0
}
