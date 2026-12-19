// @intent:responsibility Verilator RTL unit test for space_guidance_top AXI4-Lite, PWM, and safety interlock
#include <iostream>
#include <cassert>
#include <verilated.h>
#include "Vspace_guidance_top.h"

void tick(Vspace_guidance_top* top) {
    top->s_axi_aclk = 0;
    top->eval();
    top->s_axi_aclk = 1;
    top->eval();
}

void axi_write(Vspace_guidance_top* top, uint32_t addr, uint32_t data) {
    top->s_axi_awaddr = addr;
    top->s_axi_awvalid = 1;
    top->s_axi_wdata = data;
    top->s_axi_wvalid = 1;
    top->s_axi_bready = 1;
    while (!top->s_axi_awready || !top->s_axi_wready) tick(top);
    tick(top);
    top->s_axi_awvalid = 0;
    top->s_axi_wvalid = 0;
    while (!top->s_axi_bvalid) tick(top);
    tick(top);
    top->s_axi_bready = 0;
}

void axi_write_aw_first(Vspace_guidance_top* top, uint32_t addr, uint32_t data, int gap_cycles) {
    top->s_axi_awaddr = addr;
    top->s_axi_awvalid = 1;
    top->s_axi_wvalid = 0;
    top->s_axi_wdata = 0;
    top->s_axi_bready = 0;
    while (!top->s_axi_awready) tick(top);
    tick(top);
    top->s_axi_awvalid = 0;
    top->s_axi_awaddr = 0xFF; // Scramble address bus to prove latch retention
    for (int i = 0; i < gap_cycles; ++i) {
        assert(!top->s_axi_bvalid && "BVALID asserted before W channel arrived!");
        tick(top);
    }
    top->s_axi_wdata = data;
    top->s_axi_wvalid = 1;
    while (!top->s_axi_wready) tick(top);
    tick(top);
    top->s_axi_wvalid = 0;
    top->s_axi_wdata = 0;
    while (!top->s_axi_bvalid) tick(top);
    top->s_axi_bready = 1;
    tick(top);
    top->s_axi_bready = 0;
}

void axi_write_w_first(Vspace_guidance_top* top, uint32_t addr, uint32_t data, int gap_cycles) {
    top->s_axi_awvalid = 0;
    top->s_axi_awaddr = 0xFF;
    top->s_axi_wdata = data;
    top->s_axi_wvalid = 1;
    top->s_axi_bready = 0;
    while (!top->s_axi_wready) tick(top);
    tick(top);
    top->s_axi_wvalid = 0;
    top->s_axi_wdata = 0xDEADBEEF; // Scramble data bus to prove latch retention
    for (int i = 0; i < gap_cycles; ++i) {
        assert(!top->s_axi_bvalid && "BVALID asserted before AW channel arrived!");
        tick(top);
    }
    top->s_axi_awaddr = addr;
    top->s_axi_awvalid = 1;
    while (!top->s_axi_awready) tick(top);
    tick(top);
    top->s_axi_awvalid = 0;
    while (!top->s_axi_bvalid) tick(top);
    top->s_axi_bready = 1;
    tick(top);
    top->s_axi_bready = 0;
}

uint32_t axi_read(Vspace_guidance_top* top, uint32_t addr) {
    top->s_axi_araddr = addr;
    top->s_axi_arvalid = 1;
    top->s_axi_rready = 1;
    while (!top->s_axi_arready) tick(top);
    tick(top);
    top->s_axi_arvalid = 0;
    while (!top->s_axi_rvalid) tick(top);
    uint32_t val = top->s_axi_rdata;
    tick(top);
    top->s_axi_rready = 0;
    return val;
}

int main(int argc, char** argv) {
    Verilated::commandArgs(argc, argv);
    auto* top = new Vspace_guidance_top;

    // Reset sequence
    top->s_axi_aresetn = 0;
    for (int i = 0; i < 5; ++i) tick(top);
    top->s_axi_aresetn = 1;
    tick(top);

    std::cout << "[TEST] 1. Initial Register Read & Write" << std::endl;
    axi_write(top, 0x00, 0x01); // Enable system
    uint32_t cr = axi_read(top, 0x00);
    assert(cr == 0x01 && "Control register write failed!");
    std::cout << "  ✓ CR_CTRL = 0x" << std::hex << cr << " (System Enabled)" << std::dec << std::endl;

    std::cout << "[TEST] 2. Line Sensor Centroid Calculation" << std::endl;
    // Inject line pattern on channel 3 and 4 (center)
    top->raw_sensor_adc_i = (10 << 12) | (10 << 16);
    tick(top);
    tick(top);
    uint32_t edge = axi_read(top, 0x0C);
    int32_t signed_edge = static_cast<int32_t>(edge);
    std::cout << "  ✓ Centroid Q16.16: " << signed_edge << " (near center 0)" << std::endl;
    assert(std::abs(signed_edge) < 2000 && "Line centroid offset too large for centered input!");

    std::cout << "[TEST] 3. Independent 5-Bit SEU Parity Robustness across all 5 Actuators" << std::endl;
    // Write alternating commands to X, Y, Z, Torque, and Wheel
    axi_write(top, 0x24, 0x01); // Kick watchdog
    axi_write(top, 0x10, 0x00000001); // X write
    tick(top);
    assert((axi_read(top, 0x04) & 0x04) == 0 && "SEU false alarm triggered on X write!");
    axi_write(top, 0x14, 0x00000002); // Y write
    tick(top);
    assert((axi_read(top, 0x04) & 0x04) == 0 && "SEU false alarm triggered on Y write!");
    axi_write(top, 0x18, 0x00000004); // Z write
    tick(top);
    assert((axi_read(top, 0x04) & 0x04) == 0 && "SEU false alarm triggered on Z write!");
    axi_write(top, 0x1C, 0x00000008); // Torque write
    tick(top);
    assert((axi_read(top, 0x04) & 0x04) == 0 && "SEU false alarm triggered on Torque write!");
    axi_write(top, 0x2C, 0x00000010); // Wheel Torque write
    tick(top);
    assert((axi_read(top, 0x04) & 0x04) == 0 && "SEU false alarm triggered on Wheel Torque write!");
    std::cout << "  ✓ Independent 5-bit parity tracking across all 5 actuators verified without false SEU trip!" << std::endl;

    std::cout << "[TEST] 4. PWM Full-Scale Saturation & Continuous 100% Verification" << std::endl;
    // Set safety limit to 2.0 (0x00020000)
    axi_write(top, 0x20, 0x00020000);
    
    // Command +1.0 forward thrust (0x00010000)
    axi_write(top, 0x10, 0x00010000);
    // Check all 256 counter cycles: bit 0 MUST stay 1'b1 continuously with 0% dropout
    for (int i = 0; i < 256; ++i) {
        tick(top);
        assert((top->thruster_pwm_o & 0x01) == 0x01 && "PWM dropped out during full 100% command!");
        assert((top->thruster_pwm_o & 0x02) == 0x00 && "Reverse thruster firing erroneously!");
    }
    std::cout << "  ✓ +1.0 Full-Scale Thrust: PWM Bit 0 = strictly 100.00% active across all 256 cycles" << std::endl;

    // Command -1.0 reverse thrust (0xFFFF0000)
    axi_write(top, 0x10, 0xFFFF0000);
    for (int i = 0; i < 256; ++i) {
        tick(top);
        assert((top->thruster_pwm_o & 0x02) == 0x02 && "Reverse thruster PWM not asserted on -1.0 command!");
        assert((top->thruster_pwm_o & 0x01) == 0x00 && "Forward thruster firing erroneously!");
    }
    std::cout << "  ✓ -1.0 Reverse Thrust: PWM Bit 1 = strictly 100.00% active across all 256 cycles" << std::endl;

    std::cout << "[TEST] 5. Signed Safety Limit Clamping Across All 5 Actuator Channels (X, Y, Z, Torque, Wheel)" << std::endl;
    // Set safety limit to 0.5 (0x00008000)
    axi_write(top, 0x20, 0x00008000);

    // 1. X Thrust Clamp
    axi_write(top, 0x10, 0xFFFF0000); // -1.0 -> clamp to -0.5 (0xFFFF8000)
    tick(top);
    assert(top->safe_thrust_cmd_x_o == 0xFFFF8000 && "Negative X thrust not clamped to -0.5!");
    axi_write(top, 0x10, 0x00010000); // +1.0 -> clamp to +0.5 (0x00008000)
    tick(top);
    assert(top->safe_thrust_cmd_x_o == 0x00008000 && "Positive X thrust not clamped to +0.5!");

    // 2. Y Thrust Clamp
    axi_write(top, 0x14, 0xFFFF0000); // -1.0 -> clamp to -0.5
    tick(top);
    assert(top->safe_thrust_cmd_y_o == 0xFFFF8000 && "Negative Y thrust not clamped to -0.5!");
    axi_write(top, 0x14, 0x00010000); // +1.0 -> clamp to +0.5
    tick(top);
    assert(top->safe_thrust_cmd_y_o == 0x00008000 && "Positive Y thrust not clamped to +0.5!");

    // 3. Z Thrust Clamp (Vertical)
    axi_write(top, 0x18, 0xFFFF0000); // -1.0 -> clamp to -0.5
    tick(top);
    assert(top->safe_thrust_cmd_z_o == 0xFFFF8000 && "Negative Z thrust not clamped to -0.5!");
    axi_write(top, 0x18, 0x00010000); // +1.0 -> clamp to +0.5
    tick(top);
    assert(top->safe_thrust_cmd_z_o == 0x00008000 && "Positive Z thrust not clamped to +0.5!");

    // 4. RCS Yaw Torque Clamp
    axi_write(top, 0x1C, 0xFFFF0000); // -1.0 -> clamp to -0.5
    tick(top);
    assert(top->safe_torque_cmd_o == 0xFFFF8000 && "Torque negative command not clamped to -0.5!");
    axi_write(top, 0x1C, 0x00010000); // +1.0 -> clamp to +0.5
    tick(top);
    assert(top->safe_torque_cmd_o == 0x00008000 && "Torque positive command not clamped to +0.5!");

    // 5. Reaction Wheel Torque Clamp
    axi_write(top, 0x2C, 0xFFFF0000); // -1.0 -> clamp to -0.5
    tick(top);
    assert(top->safe_wheel_torque_cmd_o == 0xFFFF8000 && "Wheel torque negative command not clamped to -0.5!");
    axi_write(top, 0x2C, 0x00010000); // +1.0 -> clamp to +0.5
    tick(top);
    assert(top->safe_wheel_torque_cmd_o == 0x00008000 && "Wheel torque positive command not clamped to +0.5!");

    // 6. Roll/Pitch RCS & RW + 12ch Pulse Mask + HW_CAP_INFO check
    axi_write(top, 0x30, 0x00010000); // Torque X +1.0 -> +0.5
    axi_write(top, 0x34, 0xFFFF0000); // Torque Y -1.0 -> -0.5
    axi_write(top, 0x38, 0x00010000); // Wheel X +1.0 -> +0.5
    axi_write(top, 0x3C, 0xFFFF0000); // Wheel Y -1.0 -> -0.5
    axi_write(top, 0x40, 0x00000A55); // 12ch pulse mask
    tick(top);
    assert(top->safe_torque_cmd_x_o == 0x00008000 && "Roll torque not clamped!");
    assert(top->safe_torque_cmd_y_o == 0xFFFF8000 && "Pitch torque not clamped!");
    assert(top->safe_wheel_torque_x_o == 0x00008000 && "Roll wheel torque not clamped!");
    assert(top->safe_wheel_torque_y_o == 0xFFFF8000 && "Pitch wheel torque not clamped!");
    assert(top->safe_rcs_pulse_mask_o == 0x0A55 && "12ch pulse mask mismatch!");
    assert(((top->thruster_pwm_o >> 12) & 0xFFF) == 0x0A55 && "12ch PWM mirror mismatch!");

    top->stage_profile_i = 0x05;
    top->hw_timestamp_lo_i = 0x12345678;
    top->hw_timestamp_hi_i = 0x00000001;
    tick(top);
    assert(axi_read(top, 0x9C) == 0x53470205 && "HW_CAP_INFO mismatch!");
    assert(axi_read(top, 0x48) == 0x12345678 && "HW_TIMESTAMP_LO mismatch!");
    assert(axi_read(top, 0x4C) == 0x00000001 && "HW_TIMESTAMP_HI mismatch!");

    std::cout << "  ✓ Bidirectional clamping for ALL 5 CHANNELS (X, Y, Z, Torque, Wheel) verified!" << std::endl;

    std::cout << "[TEST] 6. Safety Watchdog Timeout & COMPLETE 5-AXIS ACTUATOR SHUTDOWN" << std::endl;
    // Don't kick watchdog for 60,000 cycles -> should trip E-STOP (timeout param is 50,000)
    for (int i = 0; i < 60000; ++i) {
        tick(top);
    }
    uint32_t status = axi_read(top, 0x04);
    std::cout << "  ✓ Status after timeout: 0x" << std::hex << status << std::dec << std::endl;
    assert((status & 0x08) != 0 && "Watchdog timeout bit not set!");
    assert((status & 0x02) != 0 && "E-STOP interlock bit not tripped!");
    assert(top->estop_interlock_o == 1 && "estop_interlock_o not asserted!");

    // CRITICAL: Assert that ALL 5 ACTUATOR CHANNELS are STRICTLY ZERO in hardware
    assert(top->safe_thrust_cmd_x_o == 0 && "X thrust not cut off after E-STOP!");
    assert(top->safe_thrust_cmd_y_o == 0 && "Y thrust not cut off after E-STOP!");
    assert(top->safe_thrust_cmd_z_o == 0 && "Z thrust not cut off after E-STOP!");
    assert(top->safe_torque_cmd_o   == 0 && "Torque not cut off after E-STOP!");
    assert(top->safe_wheel_torque_cmd_o == 0 && "Reaction wheel torque not cut off after E-STOP!");
    assert(top->safe_rcs_pulse_mask_o == 0 && "12ch RCS pulse mask not cut off after E-STOP!");
    assert(top->thruster_pwm_o == 0 && "RCS PWM not cut off after E-STOP!");
    std::cout << "  ✓ Complete 9+12ch Safe Cutoff verified: All channels = 0, PWM = 0" << std::endl;

    std::cout << "[TEST] 7. Chaos SEU Fault Injection Check" << std::endl;
    axi_write(top, 0x24, 0x01); // Kick watchdog
    axi_write(top, 0x28, 0x01); // Inject SEU
    tick(top);
    status = axi_read(top, 0x04);
    assert((status & 0x04) != 0 && "SEU bit not set in status!");
    std::cout << "  ✓ SEU Fault Injection Alert Triggered!" << std::endl;

    // Verify FAULT_CLEAR clears SEU when chaos injection removed
    axi_write(top, 0x28, 0x00);
    axi_write(top, 0x00, 0x05); // ENABLE | FAULT_CLEAR
    tick(top);
    status = axi_read(top, 0x04);
    assert((status & 0x04) == 0 && "FAULT_CLEAR failed to clear SEU alert!");
    std::cout << "  ✓ FAULT_CLEAR Recovery Verified!" << std::endl;

    std::cout << "[TEST] 8. AXI4-Lite Staggered AW/W Handshake (AW-first & W-first)" << std::endl;
    axi_write_aw_first(top, 0x20, 0x00018000, 3); // SAFETY_LIMIT = 1.5
    assert(axi_read(top, 0x20) == 0x00018000 && "AW-first staggered write mismatch!");
    axi_write_w_first(top, 0x44, 0x00000003, 4); // ACTUATOR_MODE = 3
    assert(axi_read(top, 0x44) == 0x00000003 && "W-first staggered write mismatch!");
    axi_write_aw_first(top, 0x10, 0x00004000, 2); // THRUST_CMD_X = 0.25
    tick(top);
    assert(axi_read(top, 0x10) == 0x00004000 && "AW-first command write mismatch!");
    assert((axi_read(top, 0x04) & 0x04) == 0 && "SEU false alarm on staggered write!");
    std::cout << "  ✓ Staggered AXI4-Lite AW/W Independent Latching Verified!" << std::endl;

    std::cout << "[TEST] 9. SENSOR_SATURATED Scoping (Stage 1 only vs use_ext_sensor_edge_i)" << std::endl;
    top->ext_sensor_saturated_i = 0;
    top->raw_sensor_adc_i = 0xFFFFFFFF;
    top->use_ext_sensor_edge_i = 0;
    for (int i = 0; i < 4; ++i) tick(top);
    assert((axi_read(top, 0x04) & 0x10) != 0 && "SENSOR_SATURATED bit not set for Stage 1 saturated ADC!");
    top->use_ext_sensor_edge_i = 1;
    for (int i = 0; i < 4; ++i) tick(top);
    assert((axi_read(top, 0x04) & 0x10) == 0 && "SENSOR_SATURATED bit leaked when use_ext_sensor_edge_i=1!");
    top->use_ext_sensor_edge_i = 0;
    top->raw_sensor_adc_i = 0;
    for (int i = 0; i < 4; ++i) tick(top);
    std::cout << "  ✓ SENSOR_SATURATED Scoped to Stage 1 Verified!" << std::endl;

    delete top;
    std::cout << "==========================================================" << std::endl;
    std::cout << "✨ ALL RTL TESTS (COMPLETE 5-AXIS SAFETY INTERLOCK & CUTOFF) PASSED" << std::endl;
    std::cout << "==========================================================" << std::endl;
    return 0;
}
