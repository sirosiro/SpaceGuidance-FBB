// @intent:responsibility Watchdog timer, 10-bit SEU parity monitor, 9-axis clamping, and E-STOP interlock
// safety_interlock.v
// Watchdog timer, 10-bit independent SEU parity monitor, 9-axis clamping, and E-STOP interlock
`timescale 1ns / 1ps

module safety_interlock #(
    parameter WATCHDOG_TIMEOUT_CYCLES = 32'd1000000 // e.g. 10ms at 100MHz
)(
    input  wire        clk,
    input  wire        rst_n,
    input  wire        system_enable_i,
    input  wire        wdg_kick_i,
    input  wire        manual_estop_i,
    input  wire        fault_clear_i,
    input  wire        chaos_seu_inject_i,
    input  wire        command_write_strobe_i, // Asserted on CPU AXI register write to any actuator command
    input  wire [31:0] thrust_x_cmd_i,         // Signed Q16.16 X thrust command
    input  wire [31:0] thrust_y_cmd_i,         // Signed Q16.16 Y thrust command
    input  wire [31:0] thrust_z_cmd_i,         // Signed Q16.16 Z thrust command
    input  wire [31:0] torque_z_cmd_i,         // Signed Q16.16 Yaw RCS torque command
    input  wire [31:0] torque_x_cmd_i,         // Signed Q16.16 Roll RCS torque command
    input  wire [31:0] torque_y_cmd_i,         // Signed Q16.16 Pitch RCS torque command
    input  wire [31:0] wheel_torque_z_cmd_i,   // Signed Q16.16 Yaw Reaction Wheel torque
    input  wire [31:0] wheel_torque_x_cmd_i,   // Signed Q16.16 Roll Reaction Wheel torque
    input  wire [31:0] wheel_torque_y_cmd_i,   // Signed Q16.16 Pitch Reaction Wheel torque
    input  wire [11:0] rcs_pulse_mask_i,       // 12ch direct RCS nozzle pulse mask
    input  wire [31:0] safety_limit_i,         // Unsigned Q16.16 maximum allowable magnitude
    output reg         estop_tripped_o,
    output reg         wdg_timeout_o,
    output reg         seu_alert_o,
    output reg  [31:0] safe_thrust_x_o,
    output reg  [31:0] safe_thrust_y_o,
    output reg  [31:0] safe_thrust_z_o,
    output reg  [31:0] safe_torque_z_o,
    output reg  [31:0] safe_torque_x_o,
    output reg  [31:0] safe_torque_y_o,
    output reg  [31:0] safe_wheel_torque_z_o,
    output reg  [31:0] safe_wheel_torque_x_o,
    output reg  [31:0] safe_wheel_torque_y_o,
    output reg  [11:0] safe_rcs_pulse_mask_o
);

    reg [31:0] wdg_counter;

    // Independent 10-bit parity monitoring across all 9 analog/Q16.16 channels + 12ch pulse mask
    reg  [9:0] stored_parity;
    wire [9:0] current_parity = {
        ^rcs_pulse_mask_i,
        ^wheel_torque_y_cmd_i,
        ^wheel_torque_x_cmd_i,
        ^wheel_torque_z_cmd_i,
        ^torque_y_cmd_i,
        ^torque_x_cmd_i,
        ^thrust_z_cmd_i,
        ^torque_z_cmd_i,
        ^thrust_y_cmd_i,
        ^thrust_x_cmd_i
    };

    function [31:0] clamp_q16;
        input [31:0] raw_val;
        input [31:0] limit_val;
        reg signed [31:0] sval;
        reg [31:0] abs_val;
        begin
            sval    = raw_val;
            abs_val = sval[31] ? (-sval) : raw_val;
            if (abs_val > limit_val) begin
                clamp_q16 = sval[31] ? (-limit_val) : limit_val;
            end else begin
                clamp_q16 = raw_val;
            end
        end
    endfunction

    always @(posedge clk or negedge rst_n) begin
        if (!rst_n) begin
            wdg_counter           <= WATCHDOG_TIMEOUT_CYCLES;
            wdg_timeout_o         <= 1'b0;
            estop_tripped_o       <= 1'b0;
            seu_alert_o           <= 1'b0;
            stored_parity         <= 10'd0;
            safe_thrust_x_o       <= 32'd0;
            safe_thrust_y_o       <= 32'd0;
            safe_thrust_z_o       <= 32'd0;
            safe_torque_z_o       <= 32'd0;
            safe_torque_x_o       <= 32'd0;
            safe_torque_y_o       <= 32'd0;
            safe_wheel_torque_z_o <= 32'd0;
            safe_wheel_torque_x_o <= 32'd0;
            safe_wheel_torque_y_o <= 32'd0;
            safe_rcs_pulse_mask_o <= 12'd0;
        end else begin
            // 1. Hardware Register Parity / SEU Monitoring across all actuator channels
            if (fault_clear_i && !chaos_seu_inject_i) begin
                stored_parity <= current_parity;
                seu_alert_o   <= 1'b0;
            end else if (chaos_seu_inject_i) begin
                seu_alert_o   <= 1'b1;
                if (command_write_strobe_i) begin
                    stored_parity <= current_parity;
                end
            end else if (command_write_strobe_i) begin
                stored_parity <= current_parity;
            end else if (system_enable_i && (current_parity != stored_parity)) begin
                seu_alert_o   <= 1'b1; // Spontaneous bitflip detected without CPU write
            end

            // 2. Watchdog countdown (only active while system_enable_i == 1)
            if (wdg_kick_i || fault_clear_i || !system_enable_i) begin
                wdg_counter   <= WATCHDOG_TIMEOUT_CYCLES;
                wdg_timeout_o <= 1'b0;
            end else begin
                if (wdg_counter > 32'd0) begin
                    wdg_counter <= wdg_counter - 32'd1;
                end else begin
                    wdg_timeout_o <= 1'b1;
                end
            end

            // 3. Emergency stop evaluation & Safe command clamping for all channels
            if (manual_estop_i || wdg_timeout_o || seu_alert_o || !system_enable_i) begin
                estop_tripped_o       <= 1'b1;
                safe_thrust_x_o       <= 32'd0;
                safe_thrust_y_o       <= 32'd0;
                safe_thrust_z_o       <= 32'd0;
                safe_torque_z_o       <= 32'd0;
                safe_torque_x_o       <= 32'd0;
                safe_torque_y_o       <= 32'd0;
                safe_wheel_torque_z_o <= 32'd0;
                safe_wheel_torque_x_o <= 32'd0;
                safe_wheel_torque_y_o <= 32'd0;
                safe_rcs_pulse_mask_o <= 12'd0;
            end else begin
                estop_tripped_o       <= 1'b0;
                safe_thrust_x_o       <= clamp_q16(thrust_x_cmd_i, safety_limit_i);
                safe_thrust_y_o       <= clamp_q16(thrust_y_cmd_i, safety_limit_i);
                safe_thrust_z_o       <= clamp_q16(thrust_z_cmd_i, safety_limit_i);
                safe_torque_z_o       <= clamp_q16(torque_z_cmd_i, safety_limit_i);
                safe_torque_x_o       <= clamp_q16(torque_x_cmd_i, safety_limit_i);
                safe_torque_y_o       <= clamp_q16(torque_y_cmd_i, safety_limit_i);
                safe_wheel_torque_z_o <= clamp_q16(wheel_torque_z_cmd_i, safety_limit_i);
                safe_wheel_torque_x_o <= clamp_q16(wheel_torque_x_cmd_i, safety_limit_i);
                safe_wheel_torque_y_o <= clamp_q16(wheel_torque_y_cmd_i, safety_limit_i);
                safe_rcs_pulse_mask_o <= rcs_pulse_mask_i;
            end
        end
    end

endmodule
