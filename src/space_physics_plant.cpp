// @intent:responsibility External aerospace physics plant server bridging Verilator RTL via FbbPlantBridge
/**
 * @file space_physics_plant.cpp
 * @brief External Aerospace Physics Plant & OfficialReferee (FbbPlantBridge Server)
 *
 * Strictly decoupled from /tmp/vfpga_reg and /dev/shm: communicates ONLY with
 * F-BB's Verilator simulation process (`vfpga_sim`) over the generic UNIX socket
 * `/tmp/fbb_plant_io.sock` (`FBP1` v1) and publishes external observability JSON
 * to `/tmp/fbb_scenario_telemetry.json` for the Web Dashboard.
 */

#include <algorithm>
#include <cerrno>
#include <chrono>
#include <cmath>
#include <csignal>
#include <cstdint>
#include <cstring>
#include <fstream>
#include <iostream>
#include <poll.h>
#include <random>
#include <string>
#include <sys/socket.h>
#include <sys/un.h>
#include <unistd.h>

#include "official_referee.hpp"
#include "space_physics.hpp"

static constexpr uint32_t FBB_PLANT_MAGIC   = 0x46425031u; // 'FBP1'
static constexpr uint32_t FBB_PLANT_VERSION = 1u;

#pragma pack(push, 1)
struct FbbPlantStepReq {
    uint32_t magic;
    uint32_t version;
    uint32_t clock_cycles;
    uint32_t step_seq;
    uint16_t pwm_high_counts[32];
    uint32_t out_words[16];
};

struct FbbPlantStepResp {
    uint32_t magic;
    uint32_t version;
    uint32_t status;
    uint32_t reserved;
    uint32_t in_words[32];
};
#pragma pack(pop)

static volatile sig_atomic_t g_plant_running = 1;
static void plant_signal_handler(int sig) {
    (void)sig;
    g_plant_running = 0;
}

static inline double q16_to_double(uint32_t raw) {
    return static_cast<double>(static_cast<int32_t>(raw)) / 65536.0;
}

static inline uint32_t double_to_q16(double val) {
    double scaled = std::llround(val * 65536.0);
    if (scaled > 2147483647.0) scaled = 2147483647.0;
    if (scaled < -2147483648.0) scaled = -2147483648.0;
    return static_cast<uint32_t>(static_cast<int32_t>(scaled));
}

static bool send_all(int fd, const void* buf, size_t len) {
    const uint8_t* p = static_cast<const uint8_t*>(buf);
    size_t sent = 0;
    while (sent < len) {
        ssize_t n = send(fd, p + sent, len - sent, MSG_NOSIGNAL);
        if (n < 0) {
            if (errno == EINTR) continue;
            return false;
        }
        if (n == 0) return false;
        sent += static_cast<size_t>(n);
    }
    return true;
}

static bool recv_all(int fd, void* buf, size_t len) {
    uint8_t* p = static_cast<uint8_t*>(buf);
    size_t recvd = 0;
    while (recvd < len) {
        ssize_t n = recv(fd, p + recvd, len - recvd, MSG_WAITALL);
        if (n < 0) {
            if (errno == EINTR) continue;
            return false;
        }
        if (n == 0) return false;
        recvd += static_cast<size_t>(n);
    }
    return true;
}

static uint32_t resolve_chaos_seed(int stage_id, bool explicit_seed, uint32_t seed_in) {
    if (explicit_seed) return seed_in;
    if (const char* env_s = getenv("FBB_CHAOS_SEED")) {
        return static_cast<uint32_t>(strtoul(env_s, nullptr, 0));
    }
    if (const char* env_cs = getenv("CHAOS_SEED")) {
        return static_cast<uint32_t>(strtoul(env_cs, nullptr, 0));
    }
    std::ifstream sf("/tmp/fbb_chaos_seed.txt");
    if (sf.is_open()) {
        unsigned long long fseed = 0;
        if (sf >> fseed && fseed != 0) {
            return static_cast<uint32_t>(fseed & 0xFFFFFFFFULL);
        }
    }
    if (stage_id == 4 || stage_id == 5) {
        std::random_device rd;
        auto now_ns = std::chrono::high_resolution_clock::now().time_since_epoch().count();
        uint32_t s = static_cast<uint32_t>((now_ns ^ (static_cast<uint64_t>(rd()) << 16)) & 0xFFFFFFFFULL);
        if (s == 0 || s == 0x1337) s = 0x2026;
        return s;
    }
    return 0x1337u;
}

struct ActuatorsTelemetry {
    double ux = 0.0;
    double uy = 0.0;
    double uz = 0.0;
    double utz = 0.0;
    double utx = 0.0;
    double uty = 0.0;
    double rw_wx = 0.0;
    double rw_wy = 0.0;
    double rw_wz = 0.0;
    uint32_t rcs_mask = 0;
    uint32_t fdir_mode = 0;
    bool rtl_enabled = false;
    bool rtl_estop = false;
    bool rtl_seu = false;
    bool rtl_wdg = false;
    uint32_t sensor_raw = 0;
    uint32_t sensor_edge = 0;
    uint64_t hw_timestamp_us = 0;
};

static void write_telemetry_json(const std::string& dst_path,
                                 const SpacePhysicsEngine& physics,
                                 const OfficialReferee& referee,
                                 const ActuatorsTelemetry& act) {
    const int stage_id = physics.get_stage();
    const auto& state = physics.get_state();
    std::string tmp_path = dst_path + ".tmp";

    double target_angle = 0.0;
    double target_omega = 0.0;
    double rel_angle = 0.0;
    double rel_omega = 0.0;
    if (stage_id == 4) {
        target_angle = state.target_angle;
        target_omega = state.station_spin_rate;
        rel_angle = state.roll - state.target_angle;
        while (rel_angle > M_PI) rel_angle -= 2.0 * M_PI;
        while (rel_angle < -M_PI) rel_angle += 2.0 * M_PI;
        rel_omega = state.omega_x - state.station_spin_rate;
    }

    const auto& impact = physics.get_impact_scenario();
    const auto& defs = physics.get_truss_defects();
    double dsx = (stage_id == 3) ? (defs.size() > 0 ? defs[0].angle_deg : 0.0) : impact.spawn_point.x;
    double dsy = (stage_id == 3) ? (defs.size() > 1 ? defs[1].angle_deg : 0.0) : impact.spawn_point.y;
    double dsz = (stage_id == 3) ? (defs.size() > 2 ? defs[2].angle_deg : 0.0) : impact.spawn_point.z;
    double dix = (stage_id == 3) ? (defs.size() > 0 ? static_cast<double>(defs[0].joint_id) : 0.0) : impact.impact_point.x;
    double diy = (stage_id == 3) ? (defs.size() > 1 ? static_cast<double>(defs[1].joint_id) : 0.0) : impact.impact_point.y;
    double diz = (stage_id == 3) ? (defs.size() > 2 ? static_cast<double>(defs[2].joint_id) : 0.0) : impact.impact_point.z;

    int debris_hits = (stage_id == 3) ? physics.get_defects_detected_count() : physics.get_debris_hits();
    int dmg1 = (stage_id == 3 || stage_id == 4) ? 0 : impact.primary_damaged_id;
    int dmg2 = (stage_id == 3 || stage_id == 4) ? 0 : impact.secondary_damaged_id;

    std::ofstream jf(tmp_path);
    if (!jf.is_open()) return;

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
       << "\"cross_track_err\":" << physics.get_cross_track_error() << ","
       << "\"fdir_mode\":" << act.fdir_mode << ","
       << "\"sensor_raw\":" << act.sensor_raw << ","
       << "\"sensor_edge\":" << act.sensor_edge << ","
       << "\"thrust_x\":" << act.ux << ","
       << "\"thrust_y\":" << act.uy << ","
       << "\"thrust_z\":" << act.rcs_mask << ","
       << "\"torque\":" << act.utz << ","
       << "\"torque_x\":" << act.utx << ","
       << "\"torque_y\":" << act.uty << ","
       << "\"thrust_vertical\":" << act.uz << ","
       << "\"wheel_torque\":" << (act.rw_wz / 20.0) << ","
       << "\"wheel_torque_x\":" << (act.rw_wx / 20.0) << ","
       << "\"wheel_torque_y\":" << (act.rw_wy / 20.0) << ","
       << "\"cable_tension\":" << state.cable_tension << ","
       << "\"cable_vibration\":" << (stage_id == 3 ? 0.0 : state.cable_vibration) << ","
       << "\"sensor_snr\":" << (stage_id == 3 ? physics.get_sensor_snr() : 0.0) << ","
       << "\"target_angle\":" << target_angle << ","
       << "\"target_omega\":" << target_omega << ","
       << "\"rel_angle\":" << rel_angle << ","
       << "\"rel_omega\":" << rel_omega << ","
       << "\"cable_snapped\":" << (state.is_cable_snapped ? 1 : 0) << ","
       << "\"detumble_time\":" << physics.get_detumble_time() << ","
       << "\"elapsed_time\":" << referee.elapsed_time << ","
       << "\"debris_azimuth\":" << impact.approach_azimuth << ","
       << "\"debris_elevation\":" << impact.approach_elevation << ","
       << "\"debris_spawn_x\":" << dsx << ","
       << "\"debris_spawn_y\":" << dsy << ","
       << "\"debris_spawn_z\":" << dsz << ","
       << "\"debris_impact_x\":" << dix << ","
       << "\"debris_impact_y\":" << diy << ","
       << "\"debris_impact_z\":" << diz << ","
       << "\"thruster_health\":" << physics.get_thruster_health() << ","
       << "\"is_detumbled\":" << (physics.is_detumbled() ? 1 : 0) << ","
       << "\"debris_hits\":" << debris_hits << ","
       << "\"chaos_seed\":" << physics.get_chaos_seed() << ","
       << "\"damaged_thruster_1\":" << dmg1 << ","
       << "\"damaged_thruster_2\":" << dmg2 << ","
       << "\"rtl_enabled\":" << (act.rtl_enabled ? "true" : "false") << ","
       << "\"rtl_estop\":" << (act.rtl_estop ? "true" : "false") << ","
       << "\"rtl_seu\":" << (act.rtl_seu ? "true" : "false") << ","
       << "\"rtl_wdg\":" << (act.rtl_wdg ? "true" : "false") << ","
       << "\"hw_timestamp_us\":" << act.hw_timestamp_us << ","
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
    rename(tmp_path.c_str(), dst_path.c_str());
    unlink("/tmp/space_guidance_telemetry.json");
    link(dst_path.c_str(), "/tmp/space_guidance_telemetry.json");
}

int main(int argc, char** argv) {
    int stage_id = 1;
    uint32_t seed_in = 0x1337u;
    bool explicit_seed = false;
    std::string socket_path = "/tmp/fbb_plant_io.sock";
    if (const char* env_sock = getenv("FBB_PLANT_SOCK")) {
        if (env_sock[0] != '\0') socket_path = env_sock;
    }
    std::string telem_path = "/tmp/fbb_scenario_telemetry.json";

    for (int i = 1; i < argc; ++i) {
        if (strncmp(argv[i], "--stage=", 8) == 0) {
            stage_id = atoi(argv[i] + 8);
        } else if (strcmp(argv[i], "--stage") == 0 && i + 1 < argc) {
            stage_id = atoi(argv[++i]);
        } else if (strncmp(argv[i], "--seed=", 7) == 0) {
            seed_in = static_cast<uint32_t>(strtoul(argv[i] + 7, nullptr, 0));
            explicit_seed = true;
        } else if (strcmp(argv[i], "--seed") == 0 && i + 1 < argc) {
            seed_in = static_cast<uint32_t>(strtoul(argv[++i], nullptr, 0));
            explicit_seed = true;
        } else if (strncmp(argv[i], "--socket=", 9) == 0) {
            socket_path = argv[i] + 9;
        } else if (strcmp(argv[i], "--socket") == 0 && i + 1 < argc) {
            socket_path = argv[++i];
        } else if (strncmp(argv[i], "--telemetry=", 12) == 0) {
            telem_path = argv[i] + 12;
        } else if (strcmp(argv[i], "--telemetry") == 0 && i + 1 < argc) {
            telem_path = argv[++i];
        }
    }
    if (const char* stage_env = getenv("SPACE_GUIDANCE_STAGE")) {
        stage_id = atoi(stage_env);
    } else if (const char* fbb_stage = getenv("FBB_STAGE")) {
        stage_id = atoi(fbb_stage);
    }

    uint32_t chaos_seed = resolve_chaos_seed(stage_id, explicit_seed, seed_in);

    signal(SIGINT, plant_signal_handler);
    signal(SIGTERM, plant_signal_handler);
    signal(SIGPIPE, SIG_IGN);

    int server_fd = socket(AF_UNIX, SOCK_STREAM, 0);
    if (server_fd < 0) {
        perror("[SpacePhysicsPlant] socket");
        return 1;
    }
    unlink(socket_path.c_str());

    struct sockaddr_un addr;
    memset(&addr, 0, sizeof(addr));
    addr.sun_family = AF_UNIX;
    strncpy(addr.sun_path, socket_path.c_str(), sizeof(addr.sun_path) - 1);

    if (bind(server_fd, reinterpret_cast<struct sockaddr*>(&addr), sizeof(addr)) != 0) {
        perror("[SpacePhysicsPlant] bind");
        close(server_fd);
        return 1;
    }
    if (listen(server_fd, 4) != 0) {
        perror("[SpacePhysicsPlant] listen");
        close(server_fd);
        unlink(socket_path.c_str());
        return 1;
    }

    SpacePhysicsEngine physics(100.0, 25.0, stage_id);
    if (stage_id == 3 || stage_id == 4 || stage_id == 5) {
        physics.set_chaos_seed(chaos_seed);
    }

    OfficialReferee referee;
    referee.init(stage_id, 0.0);

    ActuatorsTelemetry last_act;
    write_telemetry_json(telem_path, physics, referee, last_act);

    std::cout << "[SpacePhysicsPlant] Listening on " << socket_path
              << " for Stage " << stage_id << " (FbbPlantBridge FBP1 v1, Seed: 0x"
              << std::hex << chaos_seed << std::dec << ")" << std::endl;

    const double dt = 0.01;
    double sim_time_s = 0.0;
    uint64_t hw_timestamp_us = 0;
    uint64_t telem_step = 0;
    double prev_vx = 0.0;
    double prev_vy = 0.0;
    double prev_vz = 0.0;
    bool prev_fault = false;

    while (g_plant_running) {
        struct pollfd pfd = {server_fd, POLLIN, 0};
        int prc = poll(&pfd, 1, 200);
        if (prc < 0) {
            if (errno == EINTR) continue;
            break;
        }
        if (prc == 0) continue;

        int client_fd = accept(server_fd, nullptr, nullptr);
        if (client_fd < 0) {
            if (errno == EINTR) continue;
            break;
        }
        std::cout << "[SpacePhysicsPlant] Connected to vfpga_sim FbbPlantBridge." << std::endl;

        while (g_plant_running) {
            FbbPlantStepReq req;
            if (!recv_all(client_fd, &req, sizeof(req))) {
                break;
            }
            if (req.magic != FBB_PLANT_MAGIC || req.version != FBB_PLANT_VERSION || req.clock_cycles == 0) {
                std::cerr << "[SpacePhysicsPlant] Invalid packet header." << std::endl;
                break;
            }

            const double cycles = static_cast<double>(req.clock_cycles);
            double ux  = (static_cast<double>(req.pwm_high_counts[0])  - static_cast<double>(req.pwm_high_counts[1]))  / cycles;
            double uy  = (static_cast<double>(req.pwm_high_counts[2])  - static_cast<double>(req.pwm_high_counts[3]))  / cycles;
            double uz  = (static_cast<double>(req.pwm_high_counts[4])  - static_cast<double>(req.pwm_high_counts[5]))  / cycles;
            double utz = (static_cast<double>(req.pwm_high_counts[6])  - static_cast<double>(req.pwm_high_counts[7]))  / cycles;
            double utx = (static_cast<double>(req.pwm_high_counts[8])  - static_cast<double>(req.pwm_high_counts[9]))  / cycles;
            double uty = (static_cast<double>(req.pwm_high_counts[10]) - static_cast<double>(req.pwm_high_counts[11])) / cycles;

            uint32_t rcs_mask = 0;
            for (int ch = 0; ch < 12; ++ch) {
                if (req.pwm_high_counts[12 + ch] > 0) {
                    rcs_mask |= (1u << ch);
                }
            }

            double rw_wx = q16_to_double(req.out_words[0]) * 20.0;
            double rw_wy = q16_to_double(req.out_words[1]) * 20.0;
            double rw_wz = q16_to_double(req.out_words[2]) * 20.0;
            double ext_y_q16 = q16_to_double(req.out_words[3]);
            double ext_tz_q16 = q16_to_double(req.out_words[4]);
            uint32_t actuator_mode = req.out_words[5];
            uint32_t safety_flags = req.out_words[6];

            bool rtl_enabled    = (safety_flags & (1u << 0)) != 0;
            bool rtl_estop      = (safety_flags & (1u << 1)) != 0;
            bool rtl_seu        = (safety_flags & (1u << 2)) != 0;
            bool rtl_wdg        = (safety_flags & (1u << 3)) != 0;
            bool mission_engage = (safety_flags & (1u << 4)) != 0;

            bool any_pwm = false;
            for (int b = 0; b < 24; ++b) {
                if (req.pwm_high_counts[b] > 0) {
                    any_pwm = true;
                    break;
                }
            }
            bool has_first_action = mission_engage || any_pwm ||
                                    std::abs(rw_wx) > 1e-6 || std::abs(rw_wy) > 1e-6 || std::abs(rw_wz) > 1e-6 ||
                                    actuator_mode != 0;

            if (!referee.is_started && has_first_action) {
                referee.start(sim_time_s);
            }

            double fx = (stage_id == 2) ? (ux * 1440.0) : (ux * 50.0);
            double fy = (stage_id == 3) ? 0.0 : (uy * 50.0);
            double fz = uz * 50.0;
            double tau_z = (stage_id == 3) ? 0.0 : (utz * 20.0);
            double tau_x = utx * 20.0;
            double tau_y = uty * 20.0;

            if (stage_id == 3) {
                double scan_deg = ext_y_q16 * 360.0;
                double beam_w = (ext_tz_q16 <= 0.0) ? 15.0 : (ext_tz_q16 * 90.0);
                physics.set_scan_turret(scan_deg, beam_w);
            }

            double mission_t = referee.is_started ? referee.elapsed_time : 0.0;
            physics.set_fdir_mode(actuator_mode);
            physics.step(fx, fy, tau_z, rw_wz, dt, rcs_mask, tau_x, tau_y, rw_wx, rw_wy, fz, mission_t);

            sim_time_s += dt;
            hw_timestamp_us += 10000ULL;

            const auto& state = physics.get_state();
            double imu_ax = (state.vel.x - prev_vx) / dt;
            double imu_ay = (state.vel.y - prev_vy) / dt;
            double imu_az = (state.vel_z - prev_vz) / dt;
            prev_vx = state.vel.x;
            prev_vy = state.vel.y;
            prev_vz = state.vel_z;

            referee.update(state, physics.get_cross_track_error(), actuator_mode, dt, sim_time_s, &physics);

            // Compute raw optical ADC & stage-specific hardware edge/DSP words
            uint32_t raw_adc = physics.compute_sensor_adc();
            if (stage_id == 5) {
                // Strictly hide thruster_health_mask [7:0] and is_detumbled oracle [31:24] from /dev/uio0 (ADR #004)
                raw_adc &= 0x00FFFF00u;
            }

            uint32_t ext_edge = 0;
            if (stage_id == 2) {
                ext_edge = static_cast<uint32_t>(std::max(0.0, state.pos.x));
            } else if (stage_id == 3) {
                uint32_t joint_mask = 0;
                double px = state.pos.x;
                if (px >= 14.5 && px <= 15.5) joint_mask |= 1u;
                if (px >= 29.5 && px <= 30.5) joint_mask |= 2u;
                if (px >= 44.5 && px <= 45.5) joint_mask |= 4u;
                if (px >= 59.5 && px <= 60.5) joint_mask |= 8u;
                uint32_t det_mask = 0;
                const auto& defs = physics.get_truss_defects();
                for (size_t d = 0; d < defs.size() && d < 3; ++d) {
                    if (defs[d].detected) det_mask |= (1u << d);
                }
                uint32_t det_cnt = static_cast<uint32_t>(physics.get_defects_detected_count());
                ext_edge = (det_cnt << 24) | (det_mask << 20) | (joint_mask << 16) | static_cast<uint16_t>(px * 100.0);
            } else if (stage_id == 4) {
                ext_edge = double_to_q16(state.pos.y);
            } else {
                // Stage 1: compute Q16 centroid locally only for telemetry JSON; RTL uses line_sensor_filter.v HW DSP
                uint32_t sum_w = 0, w_pos = 0;
                for (int c = 0; c < 8; ++c) {
                    uint32_t ch = (raw_adc >> (c * 4)) & 0x0Fu;
                    sum_w += ch;
                    w_pos += ch * static_cast<uint32_t>(c);
                }
                if (sum_w > 8) {
                    int32_t c_q16 = static_cast<int32_t>(((static_cast<uint64_t>(w_pos) << 16) / sum_w) - 229376ULL);
                    ext_edge = static_cast<uint32_t>(c_q16);
                }
            }

            double load_cell = (stage_id == 2) ? state.cable_tension : (stage_id == 3 ? state.rail_load : 0.0);
            double aux_0 = 0.0;
            double aux_1 = 0.0;
            if (stage_id == 2) {
                aux_0 = state.cable_vibration;
            } else if (stage_id == 3) {
                aux_1 = physics.get_sensor_snr();
            } else if (stage_id == 4) {
                double rel_a = state.roll - state.target_angle;
                while (rel_a > M_PI) rel_a -= 2.0 * M_PI;
                while (rel_a < -M_PI) rel_a += 2.0 * M_PI;
                aux_0 = rel_a;
                aux_1 = state.omega_x - state.station_spin_rate;
            }

            FbbPlantStepResp resp;
            memset(&resp, 0, sizeof(resp));
            resp.magic = FBB_PLANT_MAGIC;
            resp.version = FBB_PLANT_VERSION;
            resp.status = (referee.is_completed || referee.is_failed) ? 1u : 0u;

            resp.in_words[0]  = raw_adc;
            resp.in_words[1]  = ext_edge;
            resp.in_words[2]  = static_cast<uint32_t>(hw_timestamp_us & 0xFFFFFFFFULL);
            resp.in_words[3]  = static_cast<uint32_t>(hw_timestamp_us >> 32);
            resp.in_words[4]  = double_to_q16(state.omega_x);
            resp.in_words[5]  = double_to_q16(state.omega_y);
            resp.in_words[6]  = double_to_q16(state.omega_z);
            resp.in_words[7]  = double_to_q16(imu_ax);
            resp.in_words[8]  = double_to_q16(imu_ay);
            resp.in_words[9]  = double_to_q16(imu_az);
            resp.in_words[10] = double_to_q16(state.roll);
            resp.in_words[11] = double_to_q16(state.pitch);
            resp.in_words[12] = double_to_q16(state.yaw);
            resp.in_words[13] = double_to_q16(state.pos.x);
            resp.in_words[14] = double_to_q16(state.pos.y);
            resp.in_words[15] = double_to_q16(state.pos_z);
            resp.in_words[16] = double_to_q16(state.wheel_rpm_x);
            resp.in_words[17] = double_to_q16(state.wheel_rpm_y);
            resp.in_words[18] = double_to_q16(state.wheel_rpm_z);
            resp.in_words[19] = double_to_q16(state.fuel);
            resp.in_words[20] = double_to_q16(load_cell);
            resp.in_words[21] = double_to_q16(aux_0);
            resp.in_words[22] = double_to_q16(aux_1);
            resp.in_words[23] = ((stage_id != 1) ? (1u << 1) : 0u);
            resp.in_words[24] = static_cast<uint32_t>(stage_id & 0xFF);

            if (!send_all(client_fd, &resp, sizeof(resp))) {
                break;
            }

            last_act.ux = ux;
            last_act.uy = uy;
            last_act.uz = uz;
            last_act.utz = utz;
            last_act.utx = utx;
            last_act.uty = uty;
            last_act.rw_wx = rw_wx;
            last_act.rw_wy = rw_wy;
            last_act.rw_wz = rw_wz;
            last_act.rcs_mask = rcs_mask;
            last_act.fdir_mode = actuator_mode;
            last_act.rtl_enabled = rtl_enabled;
            last_act.rtl_estop = rtl_estop;
            last_act.rtl_seu = rtl_seu;
            last_act.rtl_wdg = rtl_wdg;
            last_act.sensor_raw = raw_adc;
            last_act.sensor_edge = ext_edge;
            last_act.hw_timestamp_us = hw_timestamp_us;

            bool fault_edge = (rtl_wdg || rtl_seu || (rtl_enabled && rtl_estop)) != prev_fault;
            prev_fault = (rtl_wdg || rtl_seu || (rtl_enabled && rtl_estop));
            if ((++telem_step % 3 == 0) || fault_edge || referee.is_completed || referee.is_failed) {
                write_telemetry_json(telem_path, physics, referee, last_act);
            }
        }
        close(client_fd);
        write_telemetry_json(telem_path, physics, referee, last_act);
        std::cout << "[SpacePhysicsPlant] vfpga_sim disconnected." << std::endl;
    }

    close(server_fd);
    unlink(socket_path.c_str());
    std::cout << "[SpacePhysicsPlant] Shutdown cleanly." << std::endl;
    return 0;
}
