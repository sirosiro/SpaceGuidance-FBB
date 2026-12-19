#!/usr/bin/env python3
# @intent:responsibility Python ctypes wrapper (SgAvionics, UartTee) for libsg_avionics.so
"""
Python ctypes wrapper for the zero-dependency Rust `sg_avionics` library (`libsg_avionics.so`).

All hardware access flows exclusively through `/dev/uio0` (PL AXI4-Lite MMIO via F-BB C-Shim
or physical Zynq UIO kernel driver) — zero direct shared memory or JSON telemetry bypass.
"""

import ctypes
import os
import sys
import time
from typing import Optional


def _find_lib_path() -> str:
    env_path = os.getenv("SG_AVIONICS_LIB", "")
    if env_path and os.path.exists(env_path):
        return env_path
    here = os.path.dirname(os.path.abspath(__file__))
    candidates = [
        os.path.abspath(os.path.join(here, "..", "..", "bin", "libsg_avionics.so")),
        os.path.abspath(os.path.join(here, "..", "..", "avionics_rs", "target", "release", "libsg_avionics.so")),
        "/workspaces/SpaceGuidance-FBB/bin/libsg_avionics.so",
    ]
    for path in candidates:
        if os.path.exists(path):
            return path
    raise FileNotFoundError(
        "libsg_avionics.so not found. Build with: cd avionics_rs && cargo build --release"
    )


_LIB = ctypes.CDLL(_find_lib_path())


class SgRawRegs(ctypes.Structure):
    _fields_ = [
        ("hw_timestamp_us", ctypes.c_uint64),
        ("cr_ctrl", ctypes.c_uint32),
        ("sr_status", ctypes.c_uint32),
        ("sensor_raw", ctypes.c_uint32),
        ("sensor_edge", ctypes.c_int32),
        ("imu_gyro_q16", ctypes.c_int32 * 3),
        ("imu_accel_q16", ctypes.c_int32 * 3),
        ("star_att_q16", ctypes.c_int32 * 3),
        ("range_q16", ctypes.c_int32 * 3),
        ("rw_tach_q16", ctypes.c_int32 * 3),
        ("tank_fuel_q16", ctypes.c_uint32),
        ("load_cell_q16", ctypes.c_int32),
        ("aux_sensor_0_q16", ctypes.c_int32),
        ("aux_sensor_1_q16", ctypes.c_int32),
        ("hw_cap_info", ctypes.c_uint32),
    ]


class SgControlCmd(ctypes.Structure):
    _fields_ = [
        ("thrust_x", ctypes.c_double),
        ("thrust_y", ctypes.c_double),
        ("thrust_z", ctypes.c_double),
        ("torque_x", ctypes.c_double),
        ("torque_y", ctypes.c_double),
        ("torque_z", ctypes.c_double),
        ("wheel_torque_x", ctypes.c_double),
        ("wheel_torque_y", ctypes.c_double),
        ("wheel_torque_z", ctypes.c_double),
        ("rcs_pulse_mask", ctypes.c_uint32),
        ("actuator_mode", ctypes.c_uint32),
        ("ctrl_flags", ctypes.c_uint32),
    ]


class SgNavState(ctypes.Structure):
    _fields_ = [
        ("timestamp_us", ctypes.c_uint64),
        ("dt_s", ctypes.c_double),
        ("pos_x", ctypes.c_double),
        ("pos_y", ctypes.c_double),
        ("pos_z", ctypes.c_double),
        ("vel_x", ctypes.c_double),
        ("vel_y", ctypes.c_double),
        ("vel_z", ctypes.c_double),
        ("roll", ctypes.c_double),
        ("pitch", ctypes.c_double),
        ("yaw", ctypes.c_double),
        ("omega_x", ctypes.c_double),
        ("omega_y", ctypes.c_double),
        ("omega_z", ctypes.c_double),
        ("accel_x", ctypes.c_double),
        ("accel_y", ctypes.c_double),
        ("accel_z", ctypes.c_double),
        ("rw_rpm_x", ctypes.c_double),
        ("rw_rpm_y", ctypes.c_double),
        ("rw_rpm_z", ctypes.c_double),
        ("fuel_pct", ctypes.c_double),
        ("load_cell", ctypes.c_double),
        ("aux_0", ctypes.c_double),
        ("aux_1", ctypes.c_double),
        ("sensor_edge_q16", ctypes.c_double),
        ("cross_track_err", ctypes.c_double),
        ("sensor_raw", ctypes.c_uint32),
        ("sensor_edge_raw", ctypes.c_int32),
        ("sr_status", ctypes.c_uint32),
        ("hw_cap_info", ctypes.c_uint32),
        ("enabled", ctypes.c_uint8),
        ("estop_tripped", ctypes.c_uint8),
        ("seu_alert", ctypes.c_uint8),
        ("wdg_timeout", ctypes.c_uint8),
        ("sensor_saturated", ctypes.c_uint8),
        ("stage_profile", ctypes.c_uint8),
        ("nav_glitch_detected", ctypes.c_uint8),
        ("_pad", ctypes.c_uint8),
    ]


_LIB.sg_open.argtypes = [ctypes.c_char_p]
_LIB.sg_open.restype = ctypes.c_void_p

_LIB.sg_close.argtypes = [ctypes.c_void_p]
_LIB.sg_close.restype = None

_LIB.sg_read_raw.argtypes = [ctypes.c_void_p, ctypes.POINTER(SgRawRegs)]
_LIB.sg_read_raw.restype = ctypes.c_int32

_LIB.sg_read_nav.argtypes = [ctypes.c_void_p, ctypes.POINTER(SgNavState)]
_LIB.sg_read_nav.restype = ctypes.c_int32

_LIB.sg_write_cmd.argtypes = [ctypes.c_void_p, ctypes.POINTER(SgControlCmd)]
_LIB.sg_write_cmd.restype = ctypes.c_int32

_LIB.sg_kick_watchdog.argtypes = [ctypes.c_void_p]
_LIB.sg_kick_watchdog.restype = ctypes.c_int32

_LIB.sg_set_enable.argtypes = [ctypes.c_void_p, ctypes.c_uint8, ctypes.c_uint8]
_LIB.sg_set_enable.restype = ctypes.c_int32

_LIB.sg_trigger_estop.argtypes = [ctypes.c_void_p]
_LIB.sg_trigger_estop.restype = ctypes.c_int32

_LIB.sg_clear_faults.argtypes = [ctypes.c_void_p]
_LIB.sg_clear_faults.restype = ctypes.c_int32

_LIB.sg_inject_seu.argtypes = [ctypes.c_void_p, ctypes.c_uint8]
_LIB.sg_inject_seu.restype = ctypes.c_int32

_LIB.sg_set_safety_limit.argtypes = [ctypes.c_void_p, ctypes.c_double]
_LIB.sg_set_safety_limit.restype = ctypes.c_int32

_LIB.sg_commit_step.argtypes = [ctypes.c_void_p]
_LIB.sg_commit_step.restype = ctypes.c_int32


class UartTee:
    """
    Sim-to-Real Telemetry Mirror (Terminal + Zynq PS UART1 /dev/ttyPS1)
    """
    def __init__(self, uart_dev: str = "/dev/ttyPS1", auto_redirect: bool = True):
        self.uart_dev = uart_dev
        self.auto_redirect = auto_redirect
        self.stdout = sys.__stdout__
        self.uart_fd: Optional[int] = None
        try:
            self.uart_fd = os.open(uart_dev, os.O_RDWR | os.O_NOCTTY)
        except Exception:
            self.uart_fd = None

        if self.auto_redirect:
            sys.stdout = self

    def write(self, data: str):
        self.stdout.write(data)
        if self.uart_fd is not None:
            try:
                formatted = data.replace("\r\n", "\n").replace("\r", "")
                os.write(self.uart_fd, formatted.encode("utf-8"))
            except Exception:
                pass

    def flush(self):
        self.stdout.flush()

    def close(self):
        if self.auto_redirect and sys.stdout is self:
            sys.stdout = self.stdout
        if self.uart_fd is not None:
            try:
                os.close(self.uart_fd)
            except Exception:
                pass
            self.uart_fd = None

    def __enter__(self):
        if not self.auto_redirect:
            sys.stdout = self
        return self

    def __exit__(self, exc_type, exc_val, exc_tb):
        self.close()


class SgAvionics:
    """
    PS Support Library interface backed by Rust `libsg_avionics.so` and `/dev/uio0`.
    """

    def __init__(self, uio_path: str = "/dev/uio0"):
        self.uio_path = uio_path
        self._handle = _LIB.sg_open(uio_path.encode("utf-8"))
        if not self._handle:
            raise OSError(f"[SgAvionics] Failed to open UIO device: {uio_path}")

    def close(self):
        if getattr(self, "_handle", None):
            _LIB.sg_close(self._handle)
            self._handle = None

    def __del__(self):
        self.close()

    def __enter__(self):
        return self

    def __exit__(self, exc_type, exc_val, exc_tb):
        self.close()

    def read_raw(self) -> SgRawRegs:
        raw = SgRawRegs()
        rc = _LIB.sg_read_raw(self._handle, ctypes.byref(raw))
        if rc != 0:
            raise RuntimeError(f"sg_read_raw failed with code {rc}")
        return raw

    def read_nav(self) -> SgNavState:
        nav = SgNavState()
        rc = _LIB.sg_read_nav(self._handle, ctypes.byref(nav))
        if rc != 0:
            raise RuntimeError(f"sg_read_nav failed with code {rc}")
        return nav

    def commit_step(self):
        rc = _LIB.sg_commit_step(self._handle)
        if rc != 0:
            raise RuntimeError(f"sg_commit_step failed with code {rc}")

    def engage(self, mission_engage: bool = True):
        _LIB.sg_set_enable(self._handle, 1, 1 if mission_engage else 0)
        self.commit_step()

    def stop(self):
        self.write_cmd()
        _LIB.sg_set_enable(self._handle, 0, 0)

    def estop(self):
        _LIB.sg_trigger_estop(self._handle)

    def kick_watchdog(self):
        _LIB.sg_kick_watchdog(self._handle)

    def clear_faults(self):
        _LIB.sg_clear_faults(self._handle)

    def inject_seu(self, enable: bool = True):
        _LIB.sg_inject_seu(self._handle, 1 if enable else 0)

    def set_safety_limit(self, limit: float):
        _LIB.sg_set_safety_limit(self._handle, float(limit))

    def write_cmd(
        self,
        thrust_x: float = 0.0,
        thrust_y: float = 0.0,
        thrust_z: float = 0.0,
        torque_x: float = 0.0,
        torque_y: float = 0.0,
        torque_z: float = 0.0,
        wheel_torque_x: float = 0.0,
        wheel_torque_y: float = 0.0,
        wheel_torque_z: float = 0.0,
        rcs_pulse_mask: int = 0,
        actuator_mode: int = 0,
        ctrl_flags: int = 0,
    ):
        cmd = SgControlCmd(
            thrust_x=float(thrust_x),
            thrust_y=float(thrust_y),
            thrust_z=float(thrust_z),
            torque_x=float(torque_x),
            torque_y=float(torque_y),
            torque_z=float(torque_z),
            wheel_torque_x=float(wheel_torque_x),
            wheel_torque_y=float(wheel_torque_y),
            wheel_torque_z=float(wheel_torque_z),
            rcs_pulse_mask=int(rcs_pulse_mask) & 0x0FFF,
            actuator_mode=int(actuator_mode),
            ctrl_flags=int(ctrl_flags),
        )
        rc = _LIB.sg_write_cmd(self._handle, ctypes.byref(cmd))
        if rc != 0:
            raise RuntimeError(f"sg_write_cmd failed with code {rc}")

    def wait_sim_us(self, delta_us: int, kick_wdt: bool = True, timeout_s: float = 3.0) -> SgNavState:
        """Poll HW_TIMESTAMP via /dev/uio0 until delta_us microseconds elapse in simulation clock."""
        nav = self.read_nav()
        target_ts = nav.timestamp_us + int(delta_us)
        poll_sleep = 0.0002 if os.getenv("FBB_PLANT_REALTIME") == "0" else 0.002
        deadline = time.monotonic() + timeout_s
        sync_commit = os.getenv("FBB_PLANT_SYNC_MODE", "").lower() in ("commit", "lockstep")
        last_ts = nav.timestamp_us
        last_kick = time.monotonic()

        if nav.timestamp_us < target_ts:
            if kick_wdt:
                self.kick_watchdog()
                last_kick = time.monotonic()
            self.commit_step()

        while nav.timestamp_us < target_ts and time.monotonic() < deadline:
            time.sleep(poll_sleep)
            nav = self.read_nav()
            if nav.timestamp_us >= target_ts:
                break
            if nav.timestamp_us > last_ts:
                last_ts = nav.timestamp_us
                if kick_wdt:
                    self.kick_watchdog()
                    last_kick = time.monotonic()
                self.commit_step()
            elif not sync_commit and kick_wdt and (time.monotonic() - last_kick) >= 0.002:
                self.kick_watchdog()
                last_kick = time.monotonic()
        return nav

    def set_inspection_scan(
        self,
        angle_deg: float,
        beam_width_deg: float,
        drive_thrust: float = 0.0,
        actuator_mode: int = 1,
    ):
        """Normalize Stage 3 scanner angle/FOV within [-1.0, +1.0] SAFETY_LIMIT."""
        norm_angle = (float(angle_deg) % 360.0) / 360.0
        norm_beam = min(1.0, max(0.0, float(beam_width_deg) / 90.0))
        self.write_cmd(
            thrust_x=float(drive_thrust),
            thrust_y=norm_angle,
            torque_z=norm_beam,
            actuator_mode=int(actuator_mode),
        )
