// @intent:responsibility 32-ch RCS PWM modulator + 12-ch direct pulse pass-through with 100% saturation
// rcs_thruster_pwm.v
// 32-channel RCS pulse-width modulator + 12ch direct pulse pass-through with true 100% saturation
`timescale 1ns / 1ps

module rcs_thruster_pwm (
    input  wire        clk,
    input  wire        rst_n,
    input  wire        estop_tripped_i,
    /* verilator lint_off UNUSED */
    input  wire [31:0] cmd_thrust_x_i,       // Signed Q16.16: -1.0 to +1.0 (Full scale = 0x00010000)
    input  wire [31:0] cmd_thrust_y_i,
    input  wire [31:0] cmd_thrust_z_i,
    input  wire [31:0] cmd_torque_z_i,       // Yaw torque
    input  wire [31:0] cmd_torque_x_i,       // Roll torque
    input  wire [31:0] cmd_torque_y_i,       // Pitch torque
    /* verilator lint_on UNUSED */
    input  wire [11:0] safe_rcs_pulse_mask_i,// Stage EX 12ch direct pulse mask (pre-gated)
    output reg  [31:0] thruster_pwm_o
);

    reg [7:0] pwm_counter;

    // Helper function for signed Q16.16 to 8-bit PWM duty conversion (0..255)
    function [7:0] q16_to_duty;
        /* verilator lint_off UNUSED */
        input [31:0] q16_val;
        reg [31:0] abs_val;
        /* verilator lint_on UNUSED */
        begin
            abs_val = q16_val[31] ? (-q16_val) : q16_val;
            if (|abs_val[30:16]) begin
                q16_to_duty = 8'hFF;
            end else begin
                q16_to_duty = abs_val[15:8];
            end
        end
    endfunction

    wire [7:0] duty_tx = q16_to_duty(cmd_thrust_x_i);
    wire [7:0] duty_ty = q16_to_duty(cmd_thrust_y_i);
    wire [7:0] duty_tz = q16_to_duty(cmd_thrust_z_i);
    wire [7:0] duty_rz = q16_to_duty(cmd_torque_z_i);
    wire [7:0] duty_rx = q16_to_duty(cmd_torque_x_i);
    wire [7:0] duty_ry = q16_to_duty(cmd_torque_y_i);

    // True 100.00% continuous full-burn on 8'hFF saturation (no 255/256 single-cycle dropout)
    wire act_tx = (duty_tx == 8'hFF) ? 1'b1 : (duty_tx > pwm_counter);
    wire act_ty = (duty_ty == 8'hFF) ? 1'b1 : (duty_ty > pwm_counter);
    wire act_tz = (duty_tz == 8'hFF) ? 1'b1 : (duty_tz > pwm_counter);
    wire act_rz = (duty_rz == 8'hFF) ? 1'b1 : (duty_rz > pwm_counter);
    wire act_rx = (duty_rx == 8'hFF) ? 1'b1 : (duty_rx > pwm_counter);
    wire act_ry = (duty_ry == 8'hFF) ? 1'b1 : (duty_ry > pwm_counter);

    always @(posedge clk or negedge rst_n) begin
        if (!rst_n) begin
            pwm_counter    <= 8'd0;
            thruster_pwm_o <= 32'd0;
        end else begin
            pwm_counter <= pwm_counter + 8'd1;

            if (estop_tripped_i) begin
                thruster_pwm_o <= 32'd0;
            end else begin
                // Bits [1:0]: +X / -X thrust
                thruster_pwm_o[0] <= (~cmd_thrust_x_i[31]) && (cmd_thrust_x_i != 32'd0) && act_tx;
                thruster_pwm_o[1] <= cmd_thrust_x_i[31] && act_tx;
                // Bits [3:2]: +Y / -Y lateral thrust
                thruster_pwm_o[2] <= (~cmd_thrust_y_i[31]) && (cmd_thrust_y_i != 32'd0) && act_ty;
                thruster_pwm_o[3] <= cmd_thrust_y_i[31] && act_ty;
                // Bits [5:4]: +Z / -Z vertical thrust
                thruster_pwm_o[4] <= (~cmd_thrust_z_i[31]) && (cmd_thrust_z_i != 32'd0) && act_tz;
                thruster_pwm_o[5] <= cmd_thrust_z_i[31] && act_tz;
                // Bits [7:6]: +Yaw / -Yaw RCS torque
                thruster_pwm_o[6] <= (~cmd_torque_z_i[31]) && (cmd_torque_z_i != 32'd0) && act_rz;
                thruster_pwm_o[7] <= cmd_torque_z_i[31] && act_rz;
                // Bits [9:8]: +Roll / -Roll RCS torque
                thruster_pwm_o[8] <= (~cmd_torque_x_i[31]) && (cmd_torque_x_i != 32'd0) && act_rx;
                thruster_pwm_o[9] <= cmd_torque_x_i[31] && act_rx;
                // Bits [11:10]: +Pitch / -Pitch RCS torque
                thruster_pwm_o[10] <= (~cmd_torque_y_i[31]) && (cmd_torque_y_i != 32'd0) && act_ry;
                thruster_pwm_o[11] <= cmd_torque_y_i[31] && act_ry;
                // Bits [23:12]: Stage EX 12ch direct RCS pulse mask
                thruster_pwm_o[23:12] <= safe_rcs_pulse_mask_i;
                // Bits [31:24]: Reserved
                thruster_pwm_o[31:24] <= 8'd0;
            end
        end
    end

endmodule
