// @intent:responsibility Pure-Rust sensor fusion / navigation state estimator (Navigator, SgNavState)
use core::f64::consts::PI;

use crate::hal::SgRawRegs;
use crate::regs::*;

#[repr(C)]
#[derive(Clone, Copy, Debug, Default)]
pub struct SgNavState {
    pub timestamp_us: u64,
    pub dt_s: f64,
    pub pos_x: f64,
    pub pos_y: f64,
    pub pos_z: f64,
    pub vel_x: f64,
    pub vel_y: f64,
    pub vel_z: f64,
    pub roll: f64,
    pub pitch: f64,
    pub yaw: f64,
    pub omega_x: f64,
    pub omega_y: f64,
    pub omega_z: f64,
    pub accel_x: f64,
    pub accel_y: f64,
    pub accel_z: f64,
    pub rw_rpm_x: f64,
    pub rw_rpm_y: f64,
    pub rw_rpm_z: f64,
    pub fuel_pct: f64,
    pub load_cell: f64,
    pub aux_0: f64,
    pub aux_1: f64,
    pub sensor_edge_q16: f64,
    pub cross_track_err: f64,
    pub sensor_raw: u32,
    pub sensor_edge_raw: i32,
    pub sr_status: u32,
    pub hw_cap_info: u32,
    pub enabled: u8,
    pub estop_tripped: u8,
    pub seu_alert: u8,
    pub wdg_timeout: u8,
    pub sensor_saturated: u8,
    pub stage_profile: u8,
    pub nav_glitch_detected: u8,
    pub _pad: u8,
}

#[inline]
fn wrap_pi(angle: f64) -> f64 {
    let two_pi = 2.0 * PI;
    let mut a = (angle + PI) % two_pi;
    if a < 0.0 {
        a += two_pi;
    }
    a - PI
}

#[derive(Clone, Copy, Debug)]
struct ChannelConfig {
    abs_min: f64,
    abs_max: f64,
    max_step_delta: f64,
    dt_slope: f64,
    wrap_pi: bool,
}

/// Physical-envelope + step-innovation + 2-step persistence gate for a scalar sensor channel.
#[derive(Clone, Copy, Debug, Default)]
struct ChannelFilter {
    initialized: bool,
    valid: f64,
    has_pending: bool,
    pending: f64,
}

impl ChannelFilter {
    fn update(&mut self, raw_val: f64, cfg: &ChannelConfig, dt_s: f64) -> (f64, bool) {
        if !raw_val.is_finite() {
            return (if self.initialized { self.valid } else { 0.0 }, true);
        }
        let in_bounds = raw_val >= cfg.abs_min && raw_val <= cfg.abs_max;
        if !self.initialized {
            if in_bounds {
                self.valid = raw_val;
                self.initialized = true;
                self.has_pending = false;
                return (raw_val, false);
            }
            return (0.0, true);
        }

        if !in_bounds {
            // Physically impossible value: discard immediately without seeding persistence
            self.has_pending = false;
            return (self.valid, true);
        }

        let allowed = cfg.max_step_delta + cfg.dt_slope * dt_s;
        let delta = if cfg.wrap_pi {
            wrap_pi(raw_val - self.valid).abs()
        } else {
            (raw_val - self.valid).abs()
        };

        if delta <= allowed {
            self.valid = raw_val;
            self.has_pending = false;
            return (raw_val, false);
        }

        if self.has_pending {
            let p_delta = if cfg.wrap_pi {
                wrap_pi(raw_val - self.pending).abs()
            } else {
                (raw_val - self.pending).abs()
            };
            if p_delta <= allowed {
                self.valid = raw_val;
                self.has_pending = false;
                return (raw_val, false);
            }
        }

        self.pending = raw_val;
        self.has_pending = true;
        (self.valid, true)
    }
}

pub struct Navigator {
    initialized: bool,
    latched_stage_profile: u8,
    prev_ts_us: u64,
    last_raw_ts_us: u64,
    prev_pos: [f64; 3],
    vel_est: [f64; 3],
    pos_f: [ChannelFilter; 3],
    att_f: [ChannelFilter; 3],
    gyro_f: [ChannelFilter; 3],
    accel_f: [ChannelFilter; 3],
    rw_f: [ChannelFilter; 3],
    fuel_f: ChannelFilter,
    load_f: ChannelFilter,
    aux_f: [ChannelFilter; 2],
    edge_f: ChannelFilter,
    last_state: SgNavState,
}

impl Navigator {
    pub fn new() -> Self {
        Self {
            initialized: false,
            latched_stage_profile: 0,
            prev_ts_us: 0,
            last_raw_ts_us: 0,
            prev_pos: [0.0; 3],
            vel_est: [0.0; 3],
            pos_f: [ChannelFilter::default(); 3],
            att_f: [ChannelFilter::default(); 3],
            gyro_f: [ChannelFilter::default(); 3],
            accel_f: [ChannelFilter::default(); 3],
            rw_f: [ChannelFilter::default(); 3],
            fuel_f: ChannelFilter::default(),
            load_f: ChannelFilter::default(),
            aux_f: [ChannelFilter::default(); 2],
            edge_f: ChannelFilter::default(),
            last_state: SgNavState::default(),
        }
    }

    pub fn update(&mut self, raw: &SgRawRegs) -> SgNavState {
        let st = raw.sr_status;
        let raw_stage = (raw.hw_cap_info & 0xFF) as u8;
        let mut glitch = false;

        if self.latched_stage_profile == 0 {
            if (1..=5).contains(&raw_stage) {
                self.latched_stage_profile = raw_stage;
            }
        } else if raw_stage != self.latched_stage_profile {
            glitch = true;
        }
        let stage_profile = if self.latched_stage_profile != 0 {
            self.latched_stage_profile
        } else {
            raw_stage
        };

        // Wait cleanly while hardware plant has not ticked yet
        if !self.initialized && raw.hw_timestamp_us == 0 {
            let mut boot = SgNavState {
                sensor_raw: raw.sensor_raw,
                sensor_edge_raw: raw.sensor_edge,
                sr_status: st,
                hw_cap_info: raw.hw_cap_info,
                enabled: u8::from((st & SR_ENABLED) != 0),
                estop_tripped: u8::from((st & SR_ESTOP_TRIPPED) != 0),
                seu_alert: u8::from((st & SR_SEU_ALERT) != 0),
                wdg_timeout: u8::from((st & SR_WDG_TIMEOUT) != 0),
                sensor_saturated: u8::from((st & SR_SENSOR_SATURATED) != 0),
                stage_profile,
                ..Default::default()
            };
            boot.nav_glitch_detected = u8::from(glitch);
            return boot;
        }

        // Ignore duplicate polling within the same plant step so 2-step persistence is step-based
        if self.initialized && raw.hw_timestamp_us == self.last_raw_ts_us {
            let mut cached = self.last_state;
            cached.sr_status = st;
            cached.hw_cap_info = raw.hw_cap_info;
            cached.enabled = u8::from((st & SR_ENABLED) != 0);
            cached.estop_tripped = u8::from((st & SR_ESTOP_TRIPPED) != 0);
            cached.seu_alert = u8::from((st & SR_SEU_ALERT) != 0);
            cached.wdg_timeout = u8::from((st & SR_WDG_TIMEOUT) != 0);
            cached.sensor_saturated = u8::from((st & SR_SENSOR_SATURATED) != 0);
            return cached;
        }
        self.last_raw_ts_us = raw.hw_timestamp_us;

        // 1. HW_TIMESTAMP monotonicity & forward-jump guard (advance 10ms on glitch to prevent Lockstep deadlock)
        let was_initialized = self.initialized;
        let valid_ts_us = if !was_initialized {
            self.initialized = true;
            if raw.hw_timestamp_us > 10_000_000 {
                glitch = true;
                10_000
            } else {
                raw.hw_timestamp_us
            }
        } else if raw.hw_timestamp_us <= self.prev_ts_us || (raw.hw_timestamp_us - self.prev_ts_us) > 500_000 {
            glitch = true;
            self.prev_ts_us.saturating_add(10_000)
        } else {
            raw.hw_timestamp_us
        };

        let dt_s = if was_initialized && valid_ts_us > self.prev_ts_us {
            ((valid_ts_us - self.prev_ts_us) as f64) * 1e-6
        } else {
            0.0
        };
        let eff_dt = if dt_s >= 1e-4 && dt_s <= 0.5 { dt_s } else { 0.01 };

        // 2. Physical envelope + innovation gates across all telemetry channels
        let pos_cfg = ChannelConfig { abs_min: -50.0, abs_max: 200.0, max_step_delta: 0.5, dt_slope: 25.0, wrap_pi: false };
        let att_cfg = ChannelConfig { abs_min: -12.6, abs_max: 12.6, max_step_delta: 1.5, dt_slope: 20.0, wrap_pi: true };
        let gyro_cfg = ChannelConfig { abs_min: -25.0, abs_max: 25.0, max_step_delta: 5.0, dt_slope: 50.0, wrap_pi: false };
        let accel_cfg = ChannelConfig { abs_min: -100.0, abs_max: 100.0, max_step_delta: 80.0, dt_slope: 0.0, wrap_pi: false };
        let rw_cfg = ChannelConfig { abs_min: -12000.0, abs_max: 12000.0, max_step_delta: 2000.0, dt_slope: 10000.0, wrap_pi: false };
        let fuel_cfg = ChannelConfig { abs_min: 0.0, abs_max: 100.5, max_step_delta: 5.0, dt_slope: 10.0, wrap_pi: false };
        let load_cfg = if stage_profile == 2 {
            ChannelConfig { abs_min: 0.0, abs_max: 25000.0, max_step_delta: 6000.0, dt_slope: 0.0, wrap_pi: false }
        } else {
            ChannelConfig { abs_min: -1500.0, abs_max: 1500.0, max_step_delta: 1200.0, dt_slope: 0.0, wrap_pi: false }
        };
        let aux0_cfg = ChannelConfig {
            abs_min: -12.6,
            abs_max: 12.6,
            max_step_delta: 1.5,
            dt_slope: 20.0,
            wrap_pi: stage_profile == 4,
        };
        let aux1_cfg = if stage_profile == 3 {
            ChannelConfig { abs_min: 0.0, abs_max: 1200.0, max_step_delta: 1200.0, dt_slope: 0.0, wrap_pi: false }
        } else {
            gyro_cfg
        };
        let edge_cfg = ChannelConfig { abs_min: -10.0, abs_max: 10.0, max_step_delta: 5.0, dt_slope: 20.0, wrap_pi: false };

        let mut accel = [0.0f64; 3];
        let mut gyro = [0.0f64; 3];
        let mut att = [0.0f64; 3];
        let mut rw = [0.0f64; 3];
        let mut pos = [0.0f64; 3];

        for i in 0..3 {
            let (a, ga) = self.accel_f[i].update(q16_to_f64(raw.imu_accel_q16[i] as u32), &accel_cfg, eff_dt);
            let (g, gg) = self.gyro_f[i].update(q16_to_f64(raw.imu_gyro_q16[i] as u32), &gyro_cfg, eff_dt);
            let (r, gr) = self.att_f[i].update(q16_to_f64(raw.star_att_q16[i] as u32), &att_cfg, eff_dt);
            let (w, gw) = self.rw_f[i].update(q16_to_f64(raw.rw_tach_q16[i] as u32), &rw_cfg, eff_dt);
            let (p, gp) = self.pos_f[i].update(q16_to_f64(raw.range_q16[i] as u32), &pos_cfg, eff_dt);
            accel[i] = a;
            gyro[i] = g;
            att[i] = r;
            rw[i] = w;
            if ga || gg || gr || gw || gp {
                glitch = true;
            }
            if dt_s >= 1e-4 && dt_s <= 0.5 {
                let v_pred = self.vel_est[i] + a * dt_s;
                if gp {
                    // Do not pollute finite-difference velocity on a range glitch; extrapolate cleanly
                    self.vel_est[i] = v_pred;
                    pos[i] = (p + v_pred * dt_s).clamp(pos_cfg.abs_min, pos_cfg.abs_max);
                } else {
                    let v_meas = (p - self.prev_pos[i]) / dt_s;
                    self.vel_est[i] = 0.15 * v_pred + 0.85 * v_meas;
                    pos[i] = p;
                }
            } else {
                pos[i] = p;
            }
        }

        self.prev_ts_us = valid_ts_us;
        self.prev_pos = pos;

        let (fuel_pct, gf) = self.fuel_f.update(uq16_to_f64(raw.tank_fuel_q16), &fuel_cfg, eff_dt);
        let (load_cell, gl) = self.load_f.update(q16_to_f64(raw.load_cell_q16 as u32), &load_cfg, eff_dt);
        let (aux_0, g0) = self.aux_f[0].update(q16_to_f64(raw.aux_sensor_0_q16 as u32), &aux0_cfg, eff_dt);
        let (aux_1, g1) = self.aux_f[1].update(q16_to_f64(raw.aux_sensor_1_q16 as u32), &aux1_cfg, eff_dt);
        let (sensor_edge_q16, ge) = if stage_profile == 1 || stage_profile == 4 {
            let eff_edge_cfg = if stage_profile == 4 {
                ChannelConfig { abs_min: -50.0, abs_max: 50.0, max_step_delta: 5.0, dt_slope: 20.0, wrap_pi: false }
            } else {
                edge_cfg
            };
            self.edge_f.update(q16_to_f64(raw.sensor_edge as u32), &eff_edge_cfg, eff_dt)
        } else {
            // Stages 2/3/5 pack integer/bitfield telemetry (or 0) into SENSOR_EDGE; skip Q16.16 range gate
            (q16_to_f64(raw.sensor_edge as u32), false)
        };
        if gf || gl || g0 || g1 || ge {
            glitch = true;
        }

        let (pos_x, pos_y, pos_z) = (pos[0], pos[1], pos[2]);
        let cross_track_err = match stage_profile {
            2 => aux_0,
            3 => load_cell,
            4 | 5 => {
                let r = (pos_y * pos_y + pos_z * pos_z).sqrt();
                if pos_y >= 0.0 { r } else { -r }
            }
            _ => {
                let (nom_y, nom_z) = if pos_x > 10.0 && pos_x <= 25.0 {
                    let ph = (pos_x - 10.0) / 15.0 * PI;
                    (2.5 * ph.sin(), 1.5 * ph.sin())
                } else if pos_x > 25.0 && pos_x <= 40.0 {
                    let ph = (pos_x - 25.0) / 15.0 * PI;
                    (-2.5 * ph.sin(), 1.5 * ph.sin())
                } else {
                    (0.0, 0.0)
                };
                let dy = pos_y - nom_y;
                let dz = pos_z - nom_z;
                let d3d = (dy * dy + dz * dz).sqrt();
                if dy >= 0.0 { d3d } else { -d3d }
            }
        };

        let out = SgNavState {
            timestamp_us: valid_ts_us,
            dt_s,
            pos_x,
            pos_y,
            pos_z,
            vel_x: self.vel_est[0],
            vel_y: self.vel_est[1],
            vel_z: self.vel_est[2],
            roll: att[0],
            pitch: att[1],
            yaw: att[2],
            omega_x: gyro[0],
            omega_y: gyro[1],
            omega_z: gyro[2],
            accel_x: accel[0],
            accel_y: accel[1],
            accel_z: accel[2],
            rw_rpm_x: rw[0],
            rw_rpm_y: rw[1],
            rw_rpm_z: rw[2],
            fuel_pct,
            load_cell,
            aux_0,
            aux_1,
            sensor_edge_q16,
            cross_track_err,
            sensor_raw: raw.sensor_raw,
            sensor_edge_raw: raw.sensor_edge,
            sr_status: st,
            hw_cap_info: raw.hw_cap_info,
            enabled: u8::from((st & SR_ENABLED) != 0),
            estop_tripped: u8::from((st & SR_ESTOP_TRIPPED) != 0),
            seu_alert: u8::from((st & SR_SEU_ALERT) != 0),
            wdg_timeout: u8::from((st & SR_WDG_TIMEOUT) != 0),
            sensor_saturated: u8::from((st & SR_SENSOR_SATURATED) != 0),
            stage_profile,
            nav_glitch_detected: u8::from(glitch),
            _pad: 0,
        };
        self.last_state = out;
        out
    }
}
