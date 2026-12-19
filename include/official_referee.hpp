// @intent:responsibility OfficialReferee SSOT scoring, checkpoint, crash, and grade evaluation engine
#pragma once

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdint>
#include <iostream>
#include <string>

#include "space_physics.hpp"

class OfficialReferee {
public:
    int stage_id = 1;
    int32_t total_score = 0;
    int32_t checkpoint_score = 0;
    int32_t bonus_score = 0;
    int passed_checkpoints = 0;
    int total_checkpoints = 9;
    bool checked[16] = {false};
    bool is_completed = false;
    bool is_failed = false;
    bool is_started = false;
    std::string failure_reason = "";
    std::string official_grade = "STANDBY";
    std::string last_event = "";
    double start_time = 0.0;
    double elapsed_time = 0.0;
    double peak_metric = 0.0;
    int last_detected_count = 0;

    void init(int stage, double t_now) {
        (void)t_now;
        stage_id = stage;
        total_score = 0;
        checkpoint_score = 0;
        bonus_score = 0;
        passed_checkpoints = 0;
        last_detected_count = 0;
        for (int i = 0; i < 16; ++i) checked[i] = false;
        is_completed = false;
        is_failed = false;
        is_started = false;
        failure_reason = "";
        official_grade = "STANDBY";
        last_event = "[REFEREE] Standby (Stage " + std::to_string(stage) + ") - Waiting for pilot engage / first command";
        start_time = 0.0;
        elapsed_time = 0.0;
        peak_metric = 0.0;
        if (stage == 1) total_checkpoints = 9;
        else if (stage == 2) total_checkpoints = 9;
        else if (stage == 3) total_checkpoints = 4;
        else if (stage == 4) total_checkpoints = 7;
        else if (stage == 5) total_checkpoints = 3;
    }

    void start(double t_now) {
        if (!is_started) {
            is_started = true;
            start_time = t_now;
            official_grade = "IN_FLIGHT";
            last_event = "[REFEREE] Official Timing Started at t=" + std::to_string(t_now) + "s";
            std::cout << "[Referee] " << last_event << std::endl;
        }
    }

    void update(const SpacecraftState& state, double cross_track_err, uint32_t fdir_mode,
                double dt, double t_now, const SpacePhysicsEngine* physics = nullptr) {
        (void)dt;
        if (is_completed || is_failed) return;
        if (!is_started) {
            elapsed_time = 0.0;
            return;
        }
        elapsed_time = t_now - start_time;

        if (stage_id == 1) {
            // Stage 1: 9 Gates at 5m, 10m, ..., 45m
            for (int i = 1; i <= 9; ++i) {
                double gx = i * 5.0;
                if (!checked[i] && state.pos.x >= gx) {
                    checked[i] = true;
                    passed_checkpoints++;
                    double dev = std::abs(cross_track_err);
                    int pts = 0;
                    std::string rating;
                    if (dev <= 0.05) { pts = 1000; rating = "PASS [PERFECT]"; }
                    else if (dev <= 0.12) { pts = 800; rating = "PASS [GREAT]  "; }
                    else if (dev <= 0.20) { pts = 500; rating = "PASS [GOOD]   "; }
                    else if (dev <= 0.40) { pts = -300; rating = "CLIP [PENALTY]"; }
                    else { pts = -1000; rating = "MISS [PENALTY]"; }
                    checkpoint_score += pts;
                    total_score = checkpoint_score;
                    char buf[128];
                    snprintf(buf, sizeof(buf), "[GATE %02d] X=%4.1fm | Dev=%5.1fcm | %s %+4d pts | Score: %5d pts",
                             i, gx, dev * 100.0, rating.c_str(), pts, total_score);
                    last_event = buf;
                    std::cout << "[Referee] " << last_event << std::endl;
                }
            }
            if (state.pos.x >= 49.0) {
                is_completed = true;
                int time_bonus = std::max(0, static_cast<int>((50.0 - elapsed_time) * 40.0));
                int fuel_bonus = static_cast<int>(state.fuel * 10.0);
                bonus_score = time_bonus + fuel_bonus;
                total_score = checkpoint_score + bonus_score;
                if (total_score >= 8000) official_grade = "GRADE S (Elite Pilot)";
                else if (total_score >= 6500) official_grade = "GRADE A (Certified)";
                else if (total_score >= 4500) official_grade = "GRADE B (Standard)";
                else official_grade = "GRADE C (Pass)";
                last_event = "[REFEREE COMPLETE] Clear: " + std::to_string(static_cast<int>(elapsed_time)) + "s | Total: " + std::to_string(total_score) + " pts (" + official_grade + ")";
                std::cout << "\n============================================================" << std::endl;
                std::cout << "[Referee] " << last_event << std::endl;
                std::cout << "============================================================\n" << std::endl;
            }
        } else if (stage_id == 2) {
            if (state.is_cable_snapped || state.cable_tension > 15000.0) {
                is_failed = true;
                total_score = 0;
                official_grade = "DISQUALIFIED (CABLE RUPTURE)";
                last_event = "[REFEREE FAILURE] Cable Tension Exceeded 15,000N Rupture Limit!";
                std::cout << "[Referee] " << last_event << std::endl;
                return;
            }
            if (state.cable_tension > peak_metric) peak_metric = state.cable_tension;

            for (int i = 1; i <= 9; ++i) {
                double bx = i * 10.0;
                if (!checked[i] && state.pos.x >= bx) {
                    checked[i] = true;
                    passed_checkpoints++;
                    double vib = std::abs(cross_track_err);
                    int pts = 0;
                    std::string rating;
                    if (vib <= 0.02) { pts = 1000; rating = "PERFECT"; }
                    else if (vib <= 0.06) { pts = 800; rating = "GREAT  "; }
                    else if (vib <= 0.12) { pts = 500; rating = "GOOD   "; }
                    else { pts = -200; rating = "SHAKE  "; }
                    checkpoint_score += pts;
                    total_score = checkpoint_score;
                    char buf[128];
                    snprintf(buf, sizeof(buf), "[BEACON %02d] Alt=%4.1fm | Vib=%4.1fcm | Tension=%5.0fN | %s %+4d pts | Score: %5d pts",
                             i, bx, vib * 100.0, state.cable_tension, rating.c_str(), pts, total_score);
                    last_event = buf;
                    std::cout << "[Referee] " << last_event << std::endl;
                }
            }
            if (state.pos.x >= 99.8) {
                double dock_vel = state.vel.x;
                if (dock_vel > 1.20) {
                    is_failed = true;
                    total_score = 0;
                    official_grade = "DISQUALIFIED (DOCKING CRASH)";
                    char buf[160];
                    snprintf(buf, sizeof(buf), "[REFEREE FAILURE] GEO Dock Crash! Impact speed %.2f m/s exceeded 1.20 m/s structural limit!", dock_vel);
                    last_event = buf;
                    std::cout << "[Referee] " << last_event << std::endl;
                    return;
                }

                is_completed = true;
                int time_bonus = std::max(0, static_cast<int>((55.0 - elapsed_time) * 50.0));
                int stab_bonus = std::max(0, static_cast<int>((14500.0 - peak_metric) * 0.35));
                int batt_bonus = static_cast<int>(state.fuel * 10.0);

                int dock_bonus = 0;
                if (dock_vel <= 0.40) dock_bonus = 1500;
                else if (dock_vel <= 0.80) dock_bonus = 800;
                else dock_bonus = -1000;

                bonus_score = time_bonus + stab_bonus + batt_bonus + dock_bonus;
                total_score = checkpoint_score + bonus_score;
                if (total_score >= 12000) official_grade = "GRADE S (Master Climber)";
                else if (total_score >= 9500) official_grade = "GRADE A (Certified)";
                else if (total_score >= 7000) official_grade = "GRADE B (Standard)";
                else official_grade = "GRADE C (Pass)";

                char buf[180];
                snprintf(buf, sizeof(buf), "[REFEREE COMPLETE] GEO Dock Captured (v=%.2fm/s)! Clear: %ds | Total: %d pts (%s)",
                         dock_vel, static_cast<int>(elapsed_time), total_score, official_grade.c_str());
                last_event = buf;
                std::cout << "\n============================================================" << std::endl;
                std::cout << "[Referee] " << last_event << std::endl;
                std::cout << "============================================================\n" << std::endl;
            }
        } else if (stage_id == 3) {
            if (state.rail_load >= 999.0) {
                is_failed = true;
                total_score = 0;
                official_grade = "DISQUALIFIED (CLAMP PIN SHEAR)";
                last_event = "[REFEREE FAILURE] High-Speed Clamping Latch Pin Sheared (v > 0.40m/s)!";
                std::cout << "[Referee] " << last_event << std::endl;
                return;
            }
            if (state.rail_load >= 888.0) {
                is_failed = true;
                total_score = 0;
                official_grade = "DISQUALIFIED (OVER-SPEED CHATTER)";
                last_event = "[REFEREE FAILURE] Over-Speed Clamp Chatter Derailment (v > 3.50m/s)!";
                std::cout << "[Referee] " << last_event << std::endl;
                return;
            }
            if (std::abs(cross_track_err) > 300.0) {
                is_failed = true;
                total_score = 0;
                official_grade = "DISQUALIFIED (CENTRIFUGAL OVERLOAD)";
                last_event = "[REFEREE FAILURE] Rail Centrifugal Load Exceeded 300N Limit in Curve!";
                std::cout << "[Referee] " << last_event << std::endl;
                return;
            }
            const double joints[] = {15.0, 30.0, 45.0, 60.0};
            for (int i = 0; i < 4; ++i) {
                double jx = joints[i];
                double dj = std::abs(state.pos.x - jx);
                if (!checked[i] && dj <= 0.35 && std::abs(state.vel.x) < 0.35 && fdir_mode == 1) {
                    checked[i] = true;
                    passed_checkpoints++;
                    int pts = 1000;
                    std::string rating = "GOOD   ";
                    if (dj <= 0.15 && std::abs(state.vel.x) < 0.15) {
                        pts = 1000;
                        rating = "PERFECT";
                    }
                    checkpoint_score += pts;
                    total_score = checkpoint_score;
                    char buf[128];
                    snprintf(buf, sizeof(buf), "[JOINT %02d] Pos=%4.1fm | Latch Verified (%s) | +%d pts | Score: %5d pts",
                             i + 1, jx, rating.c_str(), pts, total_score);
                    last_event = buf;
                    std::cout << "[Referee] " << last_event << std::endl;
                }
            }

            if (physics) {
                int det_cnt = physics->get_defects_detected_count();
                if (det_cnt > last_detected_count) {
                    int newly_found = det_cnt - last_detected_count;
                    last_detected_count = det_cnt;
                    int defect_pts = newly_found * 1500;
                    checkpoint_score += defect_pts;
                    total_score = checkpoint_score;
                    char buf[128];
                    snprintf(buf, sizeof(buf), "[DEFECT DETECTED] Hidden Structural Flaw Confirmed! (%d/3) | +%d pts | Score: %5d pts",
                             det_cnt, defect_pts, total_score);
                    last_event = buf;
                    std::cout << "[Referee] " << last_event << std::endl;
                }
            }

            if (checked[3] && fdir_mode == 0) {
                is_completed = true;
                int time_bonus = std::max(0, static_cast<int>((75.0 - elapsed_time) * 50.0));
                int batt_bonus = static_cast<int>(state.fuel * 10.0);
                bonus_score = time_bonus + batt_bonus;
                total_score = checkpoint_score + bonus_score;
                int det_cnt = physics ? physics->get_defects_detected_count() : 0;
                if (total_score >= 8000 && det_cnt >= 3) official_grade = "GRADE S (Master Inspector)";
                else if (total_score >= 6500 && det_cnt >= 2) official_grade = "GRADE A (Certified)";
                else if (total_score >= 4500) official_grade = "GRADE B (Standard)";
                else official_grade = "GRADE C (Pass)";
                last_event = "[REFEREE COMPLETE] Truss Survey Complete! Clear: " + std::to_string(static_cast<int>(elapsed_time)) + "s | Flaws: " + std::to_string(det_cnt) + "/3 | Total: " + std::to_string(total_score) + " pts (" + official_grade + ")";
                std::cout << "\n============================================================" << std::endl;
                std::cout << "[Referee] " << last_event << std::endl;
                std::cout << "============================================================\n" << std::endl;
            }
        } else if (stage_id == 4) {
            const double ranges[] = {40.0, 30.0, 20.0, 10.0, 5.0, 2.0, 1.0};
            for (int i = 0; i < 7; ++i) {
                double target_x = 50.0 - ranges[i];
                if (!checked[i] && state.pos.x >= target_x) {
                    checked[i] = true;
                    passed_checkpoints++;
                    double e_cm = std::abs(cross_track_err) * 100.0;
                    int pts = (e_cm < 1.0) ? 1000 : ((e_cm < 3.0) ? 800 : 500);
                    checkpoint_score += pts;
                    total_score = checkpoint_score;
                    char buf[128];
                    snprintf(buf, sizeof(buf), "[RANGE %4.1fm] Align Err=%4.1fcm | Vel=%5.3fm/s | +%4d pts | Score: %5d pts",
                             ranges[i], e_cm, state.vel.x, pts, total_score);
                    last_event = buf;
                    std::cout << "[Referee] " << last_event << std::endl;
                }
            }
            bool is_crash = state.is_docking_crashed ||
                            (state.is_docked && (state.contact_vel > 0.08 ||
                                                 std::abs(state.contact_align_err) > 0.06 ||
                                                 std::abs(state.contact_rel_angle) > 0.08 ||
                                                 std::abs(state.contact_rel_omega) > 0.05));
            if (is_crash) {
                is_failed = true;
                is_completed = false;
                bonus_score = 0;
                total_score = 0;
                official_grade = "DISQUALIFIED (DOCKING CRASH)";
                char buf[192];
                snprintf(buf, sizeof(buf), "[REFEREE FAILURE] Docking Collar Collision! v=%5.3fm/s | e_y=%4.1fcm | d_ang=%4.1fdeg | d_w=%5.3frad/s",
                         state.contact_vel, std::abs(state.contact_align_err) * 100.0,
                         std::abs(state.contact_rel_angle) * (180.0 / M_PI),
                         std::abs(state.contact_rel_omega));
                last_event = buf;
                std::cout << "\n============================================================" << std::endl;
                std::cout << "[Referee] " << last_event << std::endl;
                std::cout << "============================================================\n" << std::endl;
                return;
            } else if (state.is_docked || (50.0 - state.pos.x <= 0.05)) {
                is_completed = true;
                is_failed = false;
                double v_contact = state.contact_vel;
                double align_cm = std::abs(state.contact_align_err) * 100.0;
                double d_ang_deg = std::abs(state.contact_rel_angle) * (180.0 / M_PI);
                bool speed_ok = (v_contact >= 0.005 && v_contact <= 0.035);
                bool align_ok = (std::abs(state.contact_align_err) <= 0.02);
                bool att_ok = (std::abs(state.contact_rel_angle) <= 0.03 && std::abs(state.contact_rel_omega) <= 0.02);
                int contact_bonus = (speed_ok && align_ok && att_ok) ? 3000 : ((speed_ok && align_ok) ? 2000 : (speed_ok ? 1500 : 500));
                int fuel_bonus = static_cast<int>(state.fuel * 10.0);
                bonus_score = contact_bonus + fuel_bonus;
                total_score = checkpoint_score + bonus_score;
                if (total_score >= 8000) official_grade = "GRADE S (Elite Astronaut)";
                else if (total_score >= 6500) official_grade = "GRADE A (Certified)";
                else if (total_score >= 5000) official_grade = "GRADE B (Standard)";
                else official_grade = "GRADE C (Pass)";
                char buf[192];
                snprintf(buf, sizeof(buf), "[REFEREE COMPLETE] Port Latch Engaged! Speed=%5.3fm/s | Align=%4.1fcm | AttErr=%3.1fdeg | Total: %d pts (%s)",
                         v_contact, align_cm, d_ang_deg, total_score, official_grade.c_str());
                last_event = buf;
                std::cout << "\n============================================================" << std::endl;
                std::cout << "[Referee] " << last_event << std::endl;
                std::cout << "============================================================\n" << std::endl;
                return;
            }
        } else if (stage_id == 5) {
            if (!checked[0] && state.is_detumbled) {
                checked[0] = true;
                passed_checkpoints++;
                int detumble_pts = std::max(0, static_cast<int>((15.0 - state.detumble_time) * 200.0));
                checkpoint_score += detumble_pts;
                total_score = checkpoint_score;
                char buf[128];
                snprintf(buf, sizeof(buf), "[FDIR] Detumble Achieved in %4.2fs! | +%4d pts | Score: %5d pts",
                         state.detumble_time, detumble_pts, total_score);
                last_event = buf;
                std::cout << "[Referee] " << last_event << std::endl;
            }

            if (!checked[1] && state.pos.x >= 15.0) {
                checked[1] = true;
                passed_checkpoints++;
                int hold_pts = 1000;
                checkpoint_score += hold_pts;
                total_score = checkpoint_score;
                char buf[128];
                snprintf(buf, sizeof(buf), "[WAYPOINT 15m] Corridor Steady Burn | +%4d pts | Score: %5d pts",
                         hold_pts, total_score);
                last_event = buf;
                std::cout << "[Referee] " << last_event << std::endl;
            }

            if (state.pos.x >= 35.0 && !is_completed) {
                is_completed = true;
                passed_checkpoints = 3;
                double r_center = std::sqrt(state.pos.y * state.pos.y + state.pos_z * state.pos_z);
                int base_escape = 1000;
                int gate_bonus = 0;
                std::string gate_rating = "OFF-GATE";
                if (r_center <= 1.0) { gate_bonus = 2500; gate_rating = "BULLSEYE"; }
                else if (r_center <= 2.5) { gate_bonus = 1800; gate_rating = "EXCELLENT"; }
                else if (r_center <= 4.5) { gate_bonus = 1200; gate_rating = "GOOD"; }
                else if (r_center <= 7.0) { gate_bonus = 500; gate_rating = "MARGINAL"; }
                int fuel_bonus = static_cast<int>(state.fuel * 25.0);
                int debris_bonus = (state.debris_hits == 0) ? 1500 : (state.debris_hits <= 2 ? 500 : 0);
                bonus_score = base_escape + gate_bonus + fuel_bonus + debris_bonus;
                total_score = checkpoint_score + bonus_score;

                if (total_score >= 8000) official_grade = "GRADE S (Elite Astronaut)";
                else if (total_score >= 6500) official_grade = "GRADE A (Certified)";
                else if (total_score >= 5000) official_grade = "GRADE B (Standard)";
                else official_grade = "GRADE C (Pass)";

                char buf[256];
                snprintf(buf, sizeof(buf), "[REFEREE COMPLETE] Safe Orbit Escaped! Gate=[%s, r=%4.2fm] | Hits=%d | Fuel=%4.1f%% | Total: %5d pts (%s)",
                         gate_rating.c_str(), r_center, state.debris_hits, state.fuel, total_score, official_grade.c_str());
                last_event = buf;
                std::cout << "\n============================================================" << std::endl;
                std::cout << "[Referee] " << last_event << std::endl;
                std::cout << "============================================================\n" << std::endl;
            }

            if (state.fuel <= 0.0 && !is_completed) {
                is_failed = true;
                official_grade = "FAILED (PROPELLANT DEPLETED)";
                last_event = "[REFEREE FAILED] Propellant Depleted in Debris Field!";
                std::cout << "\n============================================================" << std::endl;
                std::cout << "[Referee] " << last_event << std::endl;
                std::cout << "============================================================\n" << std::endl;
            }
        }
    }
};
