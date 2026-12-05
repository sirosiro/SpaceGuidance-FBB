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
    pub _pad: [u8; 2],
}

pub struct Navigator {
    initialized: bool,
    prev_ts_us: u64,
    prev_pos: [f64; 3],
    vel_est: [f64; 3],
}

impl Navigator {
    pub fn new() -> Self {
        Self {
            initialized: false,
            prev_ts_us: 0,
            prev_pos: [0.0; 3],
            vel_est: [0.0; 3],
        }
    }

    pub fn update(&mut self, raw: &SgRawRegs) -> SgNavState {
        let pos_x = q16_to_f64(raw.range_q16[0] as u32);
        let pos_y = q16_to_f64(raw.range_q16[1] as u32);
        let pos_z = q16_to_f64(raw.range_q16[2] as u32);

        let accel_x = q16_to_f64(raw.imu_accel_q16[0] as u32);
        let accel_y = q16_to_f64(raw.imu_accel_q16[1] as u32);
        let accel_z = q16_to_f64(raw.imu_accel_q16[2] as u32);

        let mut dt_s = 0.0;
        if self.initialized && raw.hw_timestamp_us > self.prev_ts_us {
            dt_s = ((raw.hw_timestamp_us - self.prev_ts_us) as f64) * 1e-6;
            if dt_s >= 1e-4 && dt_s <= 0.5 {
                let vx_pred = self.vel_est[0] + accel_x * dt_s;
                let vy_pred = self.vel_est[1] + accel_y * dt_s;
                let vz_pred = self.vel_est[2] + accel_z * dt_s;

                let vx_meas = (pos_x - self.prev_pos[0]) / dt_s;
                let vy_meas = (pos_y - self.prev_pos[1]) / dt_s;
                let vz_meas = (pos_z - self.prev_pos[2]) / dt_s;

                // Complementary blend of IMU acceleration integration and range finite-difference
                self.vel_est[0] = 0.15 * vx_pred + 0.85 * vx_meas;
                self.vel_est[1] = 0.15 * vy_pred + 0.85 * vy_meas;
                self.vel_est[2] = 0.15 * vz_pred + 0.85 * vz_meas;
            }
        } else if !self.initialized {
            self.initialized = true;
        }
        self.prev_ts_us = raw.hw_timestamp_us;
        self.prev_pos = [pos_x, pos_y, pos_z];

        let stage_profile = (raw.hw_cap_info & 0xFF) as u8;
        let load_cell = q16_to_f64(raw.load_cell_q16 as u32);
        let aux_0 = q16_to_f64(raw.aux_sensor_0_q16 as u32);
        let aux_1 = q16_to_f64(raw.aux_sensor_1_q16 as u32);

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

        let st = raw.sr_status;
        SgNavState {
            timestamp_us: raw.hw_timestamp_us,
            dt_s,
            pos_x,
            pos_y,
            pos_z,
            vel_x: self.vel_est[0],
            vel_y: self.vel_est[1],
            vel_z: self.vel_est[2],
            roll: q16_to_f64(raw.star_att_q16[0] as u32),
            pitch: q16_to_f64(raw.star_att_q16[1] as u32),
            yaw: q16_to_f64(raw.star_att_q16[2] as u32),
            omega_x: q16_to_f64(raw.imu_gyro_q16[0] as u32),
            omega_y: q16_to_f64(raw.imu_gyro_q16[1] as u32),
            omega_z: q16_to_f64(raw.imu_gyro_q16[2] as u32),
            accel_x,
            accel_y,
            accel_z,
            rw_rpm_x: q16_to_f64(raw.rw_tach_q16[0] as u32),
            rw_rpm_y: q16_to_f64(raw.rw_tach_q16[1] as u32),
            rw_rpm_z: q16_to_f64(raw.rw_tach_q16[2] as u32),
            fuel_pct: q16_to_f64(raw.tank_fuel_q16),
            load_cell,
            aux_0,
            aux_1,
            sensor_edge_q16: q16_to_f64(raw.sensor_edge as u32),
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
            _pad: [0; 2],
        }
    }
}
