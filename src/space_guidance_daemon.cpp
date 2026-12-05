#include <cstring>
#include <iostream>
#include <fstream>
#include <chrono>
#include <thread>
#include <sys/mman.h>
#include <sys/stat.h>
#include <fcntl.h>
#include <unistd.h>
#include <vector>
#include <string>
#include <cmath>
#include <algorithm>
#include <random>
#include <atomic>
#include <csignal>
#include "space_physics.hpp"
#include "space_guidance_shm.h"
#include "official_referee.hpp"

static volatile sig_atomic_t g_daemon_running = 1;
static void daemon_signal_handler(int sig) {
    (void)sig;
    g_daemon_running = 0;
}

int main(int argc, char** argv) {
    int stage_id = 1;
    uint32_t chaos_seed = 0;
    bool explicit_seed = false;

    for (int i = 1; i < argc; ++i) {
        if (strncmp(argv[i], "--stage=", 8) == 0) {
            stage_id = atoi(argv[i] + 8);
        } else if (strcmp(argv[i], "--stage") == 0 && i + 1 < argc) {
            stage_id = atoi(argv[++i]);
        } else if (strncmp(argv[i], "--seed=", 7) == 0) {
            chaos_seed = static_cast<uint32_t>(strtoul(argv[i] + 7, nullptr, 0));
            explicit_seed = true;
        } else if (strcmp(argv[i], "--seed") == 0 && i + 1 < argc) {
            chaos_seed = static_cast<uint32_t>(strtoul(argv[++i], nullptr, 0));
            explicit_seed = true;
        }
    }
    if (const char* stage_env = getenv("SPACE_GUIDANCE_STAGE")) {
        stage_id = atoi(stage_env);
    } else if (const char* fbb_stage = getenv("FBB_STAGE")) {
        stage_id = atoi(fbb_stage);
    }

    if (!explicit_seed) {
        if (const char* env_s = getenv("FBB_CHAOS_SEED")) {
            chaos_seed = static_cast<uint32_t>(strtoul(env_s, nullptr, 0));
            explicit_seed = true;
        } else if (const char* env_cs = getenv("CHAOS_SEED")) {
            chaos_seed = static_cast<uint32_t>(strtoul(env_cs, nullptr, 0));
            explicit_seed = true;
        } else {
            std::ifstream sf("/tmp/fbb_chaos_seed.txt");
            if (sf.is_open()) {
                unsigned long long fseed = 0;
                if (sf >> fseed && fseed != 0) {
                    chaos_seed = static_cast<uint32_t>(fseed & 0xFFFFFFFF);
                    explicit_seed = true;
                }
            }
        }
    }

    if (!explicit_seed && (stage_id == 5 || stage_id == 4)) {
        // True dynamic randomness on every launch!
        std::random_device rd;
        auto now_ns = std::chrono::high_resolution_clock::now().time_since_epoch().count();
        chaos_seed = static_cast<uint32_t>((now_ns ^ (static_cast<uint64_t>(rd()) << 16)) & 0xFFFFFFFF);
        if (chaos_seed == 0 || chaos_seed == 0x1337) chaos_seed = 0x2026;
    }

    std::cout << "[SpaceGuidance Daemon] Initializing simulation daemon for Stage " << stage_id << "..." << std::endl;

    const char* shm_path = "/tmp/vfpga_reg";
    if (const char* env_path = getenv("FBB_SHM_PATH")) {
        shm_path = env_path;
    }

    int fd = open(shm_path, O_RDWR | O_CREAT, 0666);
    if (fd < 0) {
        std::cerr << "Failed to open shared memory file: " << shm_path << std::endl;
        return 1;
    }

    if (ftruncate(fd, 4096) != 0) {
        std::cerr << "Failed to truncate shared memory file" << std::endl;
        close(fd);
        return 1;
    }

    ShmSpaceGuidance* shm = (ShmSpaceGuidance*)mmap(NULL, 4096, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0);
    if (shm == MAP_FAILED) {
        std::cerr << "Failed to mmap shared memory" << std::endl;
        close(fd);
        return 1;
    }

    const char* legacy_shm_link = "/tmp/fbb_space_guidance_shm";
    struct stat st;
    if (lstat(legacy_shm_link, &st) == 0) {
        unlink(legacy_shm_link);
    }
    symlink(shm_path, legacy_shm_link);

    const char* dev_shm_link = "/dev/shm/fbb_space_guidance_shm";
    if (lstat(dev_shm_link, &st) == 0) {
        unlink(dev_shm_link);
    }
    symlink(shm_path, dev_shm_link);

    memset(shm, 0, 4096);
    shm->magic = SPACE_GUIDANCE_SHM_MAGIC;
    shm->seq_num = 0;

    SpacePhysicsEngine physics(100.0, 25.0, stage_id);
    if (stage_id == 5 || stage_id == 4 || stage_id == 3) {
        physics.set_chaos_seed(chaos_seed);
    }
    std::cout << "[SpaceGuidance Daemon] Ready. Running physics for Stage " << stage_id 
              << " (Chaos Seed: 0x" << std::hex << chaos_seed << std::dec << ") at 100Hz." << std::endl;

    signal(SIGINT, daemon_signal_handler);
    signal(SIGTERM, daemon_signal_handler);

    shm->cr_ctrl = 1;
    shm->safety_limit = 0x00010000;
    shm->fuel = 100.0;
    shm->stage_id = stage_id;
    shm->chaos_fault_inj = chaos_seed;
    shm->thrust_cmd_x = 0;
    shm->thrust_cmd_y = 0;
    shm->thrust_cmd_z = 0;
    shm->torque_cmd = 0;
    shm->wheel_torque_cmd = 0;

    auto start_tp = std::chrono::steady_clock::now();
    double t_start_sec = 0.0;
    OfficialReferee referee;
    referee.init(stage_id, t_start_sec);

    strncpy(shm->ext.official_grade, referee.official_grade.c_str(), sizeof(shm->ext.official_grade) - 1);
    shm->ext.official_grade[sizeof(shm->ext.official_grade) - 1] = '\0';
    strncpy(shm->ext.last_event, referee.last_event.c_str(), sizeof(shm->ext.last_event) - 1);
    shm->ext.last_event[sizeof(shm->ext.last_event) - 1] = '\0';

    int tick_cnt = 0;
    uint32_t current_seed = chaos_seed;
    while (g_daemon_running) {
        shm->cr_ctrl |= 0x01; // Maintain active peripheral status in MMIO
        auto now_tp = std::chrono::steady_clock::now();
        double t_now_sec = std::chrono::duration<double>(now_tp - start_tp).count();

        // Check for pilot action / explicit engagement trigger (ADR #002)
        bool has_first_action = (shm->cr_ctrl & 0x08) != 0 ||
                                (shm->thrust_cmd_x != 0) ||
                                (shm->thrust_cmd_y != 0) ||
                                (shm->thrust_cmd_z != 0) ||
                                (shm->torque_cmd != 0) ||
                                (shm->wheel_torque_cmd != 0) ||
                                (shm->fdir_mode != 0);

        double fx = (stage_id == 2) ? (static_cast<int32_t>(shm->thrust_cmd_x) / 65536.0 * 600.0)
                                    : (static_cast<int32_t>(shm->thrust_cmd_x) / 65536.0 * 50.0);
        double fy = (stage_id == 3) ? 0.0 : (static_cast<int32_t>(shm->thrust_cmd_y) / 65536.0 * 50.0);
        double tau_rcs = (stage_id == 3) ? 0.0 : (static_cast<int32_t>(shm->torque_cmd) / 65536.0 * 20.0);
        double tau_wheel = (stage_id == 3) ? 0.0 : (static_cast<int32_t>(shm->wheel_torque_cmd) / 65536.0 * 20.0);
        uint32_t direct_thruster_mask = shm->thrust_cmd_z;

        if ((stage_id == 5 || stage_id == 4 || stage_id == 3) && shm->chaos_fault_inj != 0 && shm->chaos_fault_inj != current_seed) {
            current_seed = shm->chaos_fault_inj;
            physics.set_chaos_seed(current_seed);
            std::cout << "[SpaceGuidance Daemon] Chaos seed dynamically updated to 0x" 
                      << std::hex << current_seed << std::dec << std::endl;
        }

        double tau_x = 0.0;
        double tau_y = 0.0;
        double tau_w_x = 0.0;
        double tau_w_y = 0.0;
        double fz = 0.0;
        if (stage_id == 5 || stage_id == 4 || stage_id == 1) {
            int32_t* ext_cmd = reinterpret_cast<int32_t*>(reinterpret_cast<char*>(shm) + 0x90);
            tau_x   = ext_cmd[0] / 65536.0 * 20.0; // torque_x_cmd
            tau_y   = ext_cmd[1] / 65536.0 * 20.0; // torque_y_cmd
            tau_w_x = ext_cmd[2] / 65536.0 * 20.0; // wheel_torque_x_cmd
            tau_w_y = ext_cmd[3] / 65536.0 * 20.0; // wheel_torque_y_cmd
            fz      = ext_cmd[4] / 65536.0 * 50.0; // thrust_vertical_cmd

            if (ext_cmd[0] != 0 || ext_cmd[1] != 0 || ext_cmd[2] != 0 || ext_cmd[3] != 0 || ext_cmd[4] != 0) {
                has_first_action = true;
            }
        }

        // Trigger official referee timing upon first action (ADR #002)
        if (!referee.is_started && has_first_action) {
            referee.start(t_now_sec);
        }

        if (stage_id == 3) {
            double scan_deg = static_cast<int32_t>(shm->thrust_cmd_y) / 65536.0;
            double beam_w = static_cast<int32_t>(shm->torque_cmd) / 65536.0;
            if (beam_w <= 0.0) beam_w = 15.0;
            physics.set_scan_turret(scan_deg, beam_w);
        }

        double mission_t = referee.is_started ? referee.elapsed_time : 0.0;
        physics.set_fdir_mode(shm->fdir_mode);
        physics.step(fx, fy, tau_rcs, tau_wheel, 0.01, direct_thruster_mask, tau_x, tau_y, tau_w_x, tau_w_y, fz, mission_t);

        uint32_t adc = physics.compute_sensor_adc();
        shm->sensor_raw = adc;

        if (stage_id == 2) {
            uint32_t mark_cnt = static_cast<uint32_t>(physics.get_state().pos.x);
            shm->sensor_edge = mark_cnt;
        } else if (stage_id == 3) {
            uint32_t joint_mask = 0;
            double px = physics.get_state().pos.x;
            if (px >= 14.5 && px <= 15.5) joint_mask |= 1;
            if (px >= 29.5 && px <= 30.5) joint_mask |= 2;
            if (px >= 44.5 && px <= 45.5) joint_mask |= 4;
            if (px >= 59.5 && px <= 60.5) joint_mask |= 8;
            uint32_t det_mask = 0;
            const auto& defs = physics.get_truss_defects();
            for (size_t d = 0; d < defs.size() && d < 3; ++d) {
                if (defs[d].detected) det_mask |= (1 << d);
            }
            uint32_t det_cnt = physics.get_defects_detected_count();
            shm->sensor_edge = (det_cnt << 24) | (det_mask << 20) | (joint_mask << 16) | static_cast<uint16_t>(px * 100.0);
        } else if (stage_id == 4) {
            int32_t offset_q16 = static_cast<int32_t>(physics.get_state().pos.y * 65536.0);
            shm->sensor_edge = static_cast<uint32_t>(offset_q16);
        } else if (stage_id == 5) {
            shm->sensor_edge = physics.get_thruster_health();
        } else {
            uint32_t sum_weights = 0;
            uint32_t weighted_pos = 0;
            for (int i = 0; i < 8; ++i) {
                uint32_t ch = (adc >> (i * 4)) & 0x0F;
                sum_weights += ch;
                weighted_pos += ch * i;
            }
            if (sum_weights > 8) {
                int32_t centroid_q16 = static_cast<int32_t>(((static_cast<uint64_t>(weighted_pos) << 16) / sum_weights) - 229376);
                shm->sensor_edge = static_cast<uint32_t>(centroid_q16);
            } else {
                shm->sensor_edge = 0;
            }
        }

        const auto& state = physics.get_state();
        shm->pos_x = state.pos.x;
        shm->pos_y = state.pos.y;
        shm->vel_x = state.vel.x;
        shm->vel_y = state.vel.y;
        shm->angle = state.angle;
        shm->omega = state.omega;
        shm->fuel  = state.fuel;
        shm->cross_track_err = physics.get_cross_track_error();
        shm->wheel_rpm = state.wheel_rpm;
        shm->stage_id = stage_id;

        // Update Official Referee
        referee.update(state, shm->cross_track_err, shm->fdir_mode, 0.01, t_now_sec, &physics);

        shm->official_score = referee.total_score;
        shm->passed_gates = referee.passed_checkpoints;
        shm->mission_status = referee.is_failed ? 2 : (referee.is_completed ? 1 : 0);
        shm->total_gates = referee.total_checkpoints;

        // Update extended 6-DoF telemetry in SHM via Seqlock (Zero Disk I/O)
        shm->seq_num++; // Odd: write in progress
        std::atomic_signal_fence(std::memory_order_release);

        shm->ext.pos_z = state.pos_z;
        shm->ext.vel_z = state.vel_z;
        shm->ext.roll = state.roll;
        shm->ext.pitch = state.pitch;
        shm->ext.yaw = state.yaw;
        shm->ext.omega_x = state.omega_x;
        shm->ext.omega_y = state.omega_y;
        shm->ext.omega_z = state.omega_z;
        shm->ext.wheel_rpm_x = state.wheel_rpm_x;
        shm->ext.wheel_rpm_y = state.wheel_rpm_y;
        shm->ext.wheel_rpm_z = state.wheel_rpm_z;
        shm->ext.cable_tension = state.cable_tension;
        shm->ext.cable_vibration = state.cable_vibration;
        shm->ext.detumble_time = physics.get_detumble_time();
        shm->ext.elapsed_time = referee.elapsed_time;

        if (stage_id == 3) {
            const auto& defs = physics.get_truss_defects();
            shm->ext.debris_spawn_x = (defs.size() > 0) ? defs[0].angle_deg : 0.0;
            shm->ext.debris_spawn_y = (defs.size() > 1) ? defs[1].angle_deg : 0.0;
            shm->ext.debris_spawn_z = (defs.size() > 2) ? defs[2].angle_deg : 0.0;
            shm->ext.debris_impact_x = (defs.size() > 0) ? static_cast<double>(defs[0].joint_id) : 0.0;
            shm->ext.debris_impact_y = (defs.size() > 1) ? static_cast<double>(defs[1].joint_id) : 0.0;
            shm->ext.debris_impact_z = (defs.size() > 2) ? static_cast<double>(defs[2].joint_id) : 0.0;
            shm->ext.debris_hits = physics.get_defects_detected_count();
            shm->ext.cable_vibration = physics.get_sensor_snr();
            shm->ext.damaged_thruster_1 = 0;
            shm->ext.damaged_thruster_2 = 0;
        } else if (stage_id == 4) {
            double rel_a = state.roll - state.target_angle;
            while (rel_a > M_PI) rel_a -= 2.0 * M_PI;
            while (rel_a < -M_PI) rel_a += 2.0 * M_PI;
            shm->ext.target_angle = state.target_angle;
            shm->ext.target_omega = state.station_spin_rate;
            shm->ext.rel_angle = rel_a;
            shm->ext.rel_omega = state.omega_x - state.station_spin_rate;
            shm->ext.yaw = state.yaw;
            shm->ext.roll = state.roll;
            shm->ext.omega_x = state.omega_x;
            shm->ext.omega_z = state.omega_z;
            shm->ext.debris_hits = 0;
            shm->ext.damaged_thruster_1 = 0;
            shm->ext.damaged_thruster_2 = 0;
        } else {
            const auto& impact = physics.get_impact_scenario();
            shm->ext.debris_azimuth = impact.approach_azimuth;
            shm->ext.debris_elevation = impact.approach_elevation;
            shm->ext.debris_spawn_x = impact.spawn_point.x;
            shm->ext.debris_spawn_y = impact.spawn_point.y;
            shm->ext.debris_spawn_z = impact.spawn_point.z;
            shm->ext.debris_impact_x = impact.impact_point.x;
            shm->ext.debris_impact_y = impact.impact_point.y;
            shm->ext.debris_impact_z = impact.impact_point.z;
            shm->ext.damaged_thruster_1 = impact.primary_damaged_id;
            shm->ext.damaged_thruster_2 = impact.secondary_damaged_id;
        }

        shm->ext.checkpoint_score = referee.checkpoint_score;
        shm->ext.bonus_score = referee.bonus_score;
        shm->ext.cable_snapped = state.is_cable_snapped ? 1 : 0;
        shm->ext.thruster_health = physics.get_thruster_health();
        shm->ext.is_detumbled = physics.is_detumbled() ? 1 : 0;
        if (stage_id != 3) {
            shm->ext.debris_hits = physics.get_debris_hits();
        }
        shm->ext.chaos_seed = physics.get_chaos_seed();
        shm->ext.mission_status_code = referee.is_failed ? 2 : (referee.is_completed ? 1 : 0);

        strncpy(shm->ext.official_grade, referee.official_grade.c_str(), sizeof(shm->ext.official_grade) - 1);
        shm->ext.official_grade[sizeof(shm->ext.official_grade) - 1] = '\0';

        strncpy(shm->ext.last_event, referee.last_event.c_str(), sizeof(shm->ext.last_event) - 1);
        shm->ext.last_event[sizeof(shm->ext.last_event) - 1] = '\0';

        std::atomic_signal_fence(std::memory_order_release);
        shm->seq_num++; // Even: write complete, safe to read

        // Standard F-BB scenario telemetry export (33Hz atomic snapshot)
        static int telem_tick = 0;
        if (++telem_tick % 3 == 0) {
            std::string tmp_f = "/tmp/fbb_scenario_telemetry.json.tmp";
            std::string dst_f = "/tmp/fbb_scenario_telemetry.json";
            std::string legacy_f = "/tmp/space_guidance_telemetry.json";
            double export_tau_x = (tau_x / 20.0);
            if (stage_id == 4 && std::abs(export_tau_x) < 1e-4 && std::abs(tau_rcs) > 1e-4 && std::abs(state.yaw) < 0.15) {
                export_tau_x = (tau_rcs / 20.0);
            }
            double export_tau_y = (tau_y / 20.0);
            std::ofstream jf(tmp_f);
            if (jf.is_open()) {
                jf << "{"
                   << "\"type\":\"space_guidance\","
                   << "\"stage_id\":" << stage_id << ","
                   << "\"pos_x\":" << state.pos.x << ","
                   << "\"pos_y\":" << state.pos.y << ","
                   << "\"pos_z\":" << state.pos_z << ","
                   << "\"vel_x\":" << state.vel.x << ","
                   << "\"vel_y\":" << state.vel.y << ","
                   << "\"vel_z\":" << state.vel_z << ","
                   << "\"angle\":" << state.angle << ","
                   << "\"omega\":" << state.omega << ","
                   << "\"roll\":" << state.roll << ","
                   << "\"pitch\":" << state.pitch << ","
                   << "\"yaw\":" << state.yaw << ","
                   << "\"omega_x\":" << state.omega_x << ","
                   << "\"omega_y\":" << state.omega_y << ","
                   << "\"omega_z\":" << state.omega_z << ","
                   << "\"wheel_rpm\":" << state.wheel_rpm << ","
                   << "\"wheel_rpm_x\":" << state.wheel_rpm_x << ","
                   << "\"wheel_rpm_y\":" << state.wheel_rpm_y << ","
                   << "\"wheel_rpm_z\":" << state.wheel_rpm_z << ","
                   << "\"fuel\":" << state.fuel << ","
                   << "\"cross_track_err\":" << shm->cross_track_err << ","
                   << "\"fdir_mode\":" << shm->fdir_mode << ","
                   << "\"sensor_raw\":" << shm->sensor_raw << ","
                   << "\"sensor_edge\":" << shm->sensor_edge << ","
                   << "\"thrust_x\":" << (static_cast<int32_t>(shm->thrust_cmd_x) / 65536.0) << ","
                   << "\"thrust_y\":" << (static_cast<int32_t>(shm->thrust_cmd_y) / 65536.0) << ","
                   << "\"thrust_z\":" << shm->thrust_cmd_z << ","
                   << "\"torque\":" << (static_cast<int32_t>(shm->torque_cmd) / 65536.0) << ","
                   << "\"torque_x\":" << export_tau_x << ","
                   << "\"torque_y\":" << export_tau_y << ","
                   << "\"thrust_vertical\":" << (fz / 50.0) << ","
                   << "\"wheel_torque\":" << (static_cast<int32_t>(shm->wheel_torque_cmd) / 65536.0) << ","
                   << "\"wheel_torque_x\":" << (tau_w_x / 20.0) << ","
                   << "\"wheel_torque_y\":" << (tau_w_y / 20.0) << ","
                   << "\"cable_tension\":" << state.cable_tension << ","
                   << "\"cable_vibration\":" << (stage_id == 3 ? 0.0 : state.cable_vibration) << ","
                   << "\"sensor_snr\":" << (stage_id == 3 ? shm->ext.cable_vibration : 0.0) << ","
                   << "\"target_angle\":" << shm->ext.target_angle << ","
                   << "\"target_omega\":" << shm->ext.target_omega << ","
                   << "\"rel_angle\":" << shm->ext.rel_angle << ","
                   << "\"rel_omega\":" << shm->ext.rel_omega << ","
                   << "\"cable_snapped\":" << shm->ext.cable_snapped << ","
                   << "\"detumble_time\":" << physics.get_detumble_time() << ","
                   << "\"elapsed_time\":" << referee.elapsed_time << ","
                   << "\"debris_azimuth\":" << shm->ext.debris_azimuth << ","
                   << "\"debris_elevation\":" << shm->ext.debris_elevation << ","
                   << "\"debris_spawn_x\":" << shm->ext.debris_spawn_x << ","
                   << "\"debris_spawn_y\":" << shm->ext.debris_spawn_y << ","
                   << "\"debris_spawn_z\":" << shm->ext.debris_spawn_z << ","
                   << "\"debris_impact_x\":" << shm->ext.debris_impact_x << ","
                   << "\"debris_impact_y\":" << shm->ext.debris_impact_y << ","
                   << "\"debris_impact_z\":" << shm->ext.debris_impact_z << ","
                   << "\"thruster_health\":" << shm->ext.thruster_health << ","
                   << "\"is_detumbled\":" << shm->ext.is_detumbled << ","
                   << "\"debris_hits\":" << shm->ext.debris_hits << ","
                   << "\"chaos_seed\":" << shm->ext.chaos_seed << ","
                   << "\"damaged_thruster_1\":" << shm->ext.damaged_thruster_1 << ","
                   << "\"damaged_thruster_2\":" << shm->ext.damaged_thruster_2 << ","
                   << "\"score\":" << referee.total_score << ","
                   << "\"checkpoint_score\":" << referee.checkpoint_score << ","
                   << "\"bonus_score\":" << referee.bonus_score << ","
                   << "\"passed_checkpoints\":" << referee.passed_checkpoints << ","
                   << "\"total_checkpoints\":" << referee.total_checkpoints << ","
                   << "\"mission_status\":\"" << (referee.is_failed ? "FAILED" : (referee.is_completed ? "COMPLETE" : "ACTIVE")) << "\","
                   << "\"official_grade\":\"" << referee.official_grade << "\","
                   << "\"last_event\":\"" << referee.last_event << "\""
                   << "}\n";
                jf.close();
                rename(tmp_f.c_str(), dst_f.c_str());
                unlink(legacy_f.c_str());
                link(dst_f.c_str(), legacy_f.c_str());
            }
        }

        std::this_thread::sleep_for(std::chrono::milliseconds(10));
    }

    std::cout << "[SpaceGuidance Daemon] Simulation ended." << std::endl;
    munmap(shm, 4096);
    close(fd);
    return 0;
}
