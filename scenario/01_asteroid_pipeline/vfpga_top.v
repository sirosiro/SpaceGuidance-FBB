// @intent:responsibility Thin F-BB top-level adapter (stage_profile=1) wrapping space_guidance_top
// vfpga_top.v
// Thin F-BB Top-Level Adapter wrapping pure AXI4-Lite IP `space_guidance_top`
// Connects F-BB bus (addr/w_data/w_en/r_data) and FbbPlantBridge wide ports.
`timescale 1ns / 1ps

module vfpga_top (
    input  wire          clk,
    input  wire          rst_n,
    /* verilator lint_off UNUSED */
    input  wire [31:0]   addr,
    /* verilator lint_on UNUSED */
    input  wire [31:0]   w_data,
    input  wire          w_en,
    output wire [31:0]   r_data,

    // Generic FbbPlantBridge ports (detected via SFINAE in sim_main.cpp)
    output wire [31:0]   plant_pwm_o,
    output wire [511:0]  plant_out_bus,
    /* verilator lint_off UNUSED */
    input  wire [1023:0] plant_in_bus
    /* verilator lint_on UNUSED */
);

    wire [7:0] reg_addr = (addr[11:8] == 4'h0) ? addr[7:0] : 8'hFF;

    /* verilator lint_off UNUSED */
    wire        s_axi_awready;
    wire        s_axi_wready;
    wire [1:0]  s_axi_bresp;
    wire        s_axi_bvalid;
    wire        s_axi_arready;
    wire [31:0] s_axi_rdata;
    wire [1:0]  s_axi_rresp;
    wire        s_axi_rvalid;
    wire        estop_interlock;
    wire        seu_alert;
    wire        wdg_timeout;
    wire        irq_sig;
    wire [31:0] safe_thrust_x;
    wire [31:0] safe_thrust_y;
    wire [31:0] safe_thrust_z;
    wire [31:0] safe_torque_z;
    wire [31:0] safe_torque_x;
    wire [31:0] safe_torque_y;
    wire [31:0] safe_wheel_torque_z;
    wire [31:0] safe_wheel_torque_x;
    wire [31:0] safe_wheel_torque_y;
    wire [11:0] safe_rcs_pulse_mask;
    wire [31:0] actuator_mode;
    wire [31:0] safety_flags;
    /* verilator lint_on UNUSED */

    // Unpack plant_in_bus[1023:0] (32 x 32-bit words from external physical plant)
    wire [31:0] in_sensor_raw        = plant_in_bus[ 31:  0];
    wire [31:0] in_ext_sensor_edge   = plant_in_bus[ 63: 32];
    wire [31:0] in_hw_ts_lo          = plant_in_bus[ 95: 64];
    wire [31:0] in_hw_ts_hi          = plant_in_bus[127: 96];
    wire [31:0] in_gyro_x            = plant_in_bus[159:128];
    wire [31:0] in_gyro_y            = plant_in_bus[191:160];
    wire [31:0] in_gyro_z            = plant_in_bus[223:192];
    wire [31:0] in_accel_x           = plant_in_bus[255:224];
    wire [31:0] in_accel_y           = plant_in_bus[287:256];
    wire [31:0] in_accel_z           = plant_in_bus[319:288];
    wire [31:0] in_star_roll         = plant_in_bus[351:320];
    wire [31:0] in_star_pitch        = plant_in_bus[383:352];
    wire [31:0] in_star_yaw          = plant_in_bus[415:384];
    wire [31:0] in_range_x           = plant_in_bus[447:416];
    wire [31:0] in_range_y           = plant_in_bus[479:448];
    wire [31:0] in_range_z           = plant_in_bus[511:480];
    wire [31:0] in_rw_tach_x         = plant_in_bus[543:512];
    wire [31:0] in_rw_tach_y         = plant_in_bus[575:544];
    wire [31:0] in_rw_tach_z         = plant_in_bus[607:576];
    wire [31:0] in_tank_fuel_q16     = plant_in_bus[639:608];
    wire [31:0] in_load_cell_q16     = plant_in_bus[671:640];
    wire [31:0] in_aux_sensor_0      = plant_in_bus[703:672];
    wire [31:0] in_aux_sensor_1      = plant_in_bus[735:704];
    wire [1:0]  in_sensor_flags      = plant_in_bus[737:736];
    wire [7:0]  in_stage_profile     = (plant_in_bus[775:768] != 8'd0) ? plant_in_bus[775:768] : 8'h01;

    space_guidance_top #(
        .C_S_AXI_DATA_WIDTH(32),
        .C_S_AXI_ADDR_WIDTH(8),
        .WATCHDOG_TIMEOUT_CYCLES(32'd50000)
    ) u_dut (
        .s_axi_aclk(clk),
        .s_axi_aresetn(rst_n),
        .s_axi_awaddr(reg_addr),
        .s_axi_awprot(3'b000),
        .s_axi_awvalid(w_en),
        .s_axi_awready(s_axi_awready),
        .s_axi_wdata(w_data),
        .s_axi_wstrb(4'b1111),
        .s_axi_wvalid(w_en),
        .s_axi_wready(s_axi_wready),
        .s_axi_bresp(s_axi_bresp),
        .s_axi_bvalid(s_axi_bvalid),
        .s_axi_bready(1'b1),
        .s_axi_araddr(8'h00),
        .s_axi_arprot(3'b000),
        .s_axi_arvalid(1'b0),
        .s_axi_arready(s_axi_arready),
        .s_axi_rdata(s_axi_rdata),
        .s_axi_rresp(s_axi_rresp),
        .s_axi_rvalid(s_axi_rvalid),
        .s_axi_rready(1'b1),

        .reg_peek_addr_i(reg_addr),
        .reg_peek_data_o(r_data),

        .raw_sensor_adc_i(in_sensor_raw),
        .ext_sensor_edge_i(in_ext_sensor_edge),
        .use_ext_sensor_edge_i(in_sensor_flags[1]),
        .ext_sensor_saturated_i(in_sensor_flags[0]),
        .hw_timestamp_lo_i(in_hw_ts_lo),
        .hw_timestamp_hi_i(in_hw_ts_hi),
        .imu_gyro_x_i(in_gyro_x),
        .imu_gyro_y_i(in_gyro_y),
        .imu_gyro_z_i(in_gyro_z),
        .imu_accel_x_i(in_accel_x),
        .imu_accel_y_i(in_accel_y),
        .imu_accel_z_i(in_accel_z),
        .star_roll_i(in_star_roll),
        .star_pitch_i(in_star_pitch),
        .star_yaw_i(in_star_yaw),
        .range_x_i(in_range_x),
        .range_y_i(in_range_y),
        .range_z_i(in_range_z),
        .rw_tach_x_i(in_rw_tach_x),
        .rw_tach_y_i(in_rw_tach_y),
        .rw_tach_z_i(in_rw_tach_z),
        .tank_fuel_q16_i(in_tank_fuel_q16),
        .load_cell_q16_i(in_load_cell_q16),
        .aux_sensor_0_i(in_aux_sensor_0),
        .aux_sensor_1_i(in_aux_sensor_1),
        .stage_profile_i(in_stage_profile),

        .thruster_pwm_o(plant_pwm_o),
        .estop_interlock_o(estop_interlock),
        .seu_alert_o(seu_alert),
        .wdg_timeout_o(wdg_timeout),
        .irq_o(irq_sig),
        .safe_thrust_cmd_x_o(safe_thrust_x),
        .safe_thrust_cmd_y_o(safe_thrust_y),
        .safe_thrust_cmd_z_o(safe_thrust_z),
        .safe_torque_cmd_o(safe_torque_z),
        .safe_torque_cmd_x_o(safe_torque_x),
        .safe_torque_cmd_y_o(safe_torque_y),
        .safe_wheel_torque_cmd_o(safe_wheel_torque_z),
        .safe_wheel_torque_x_o(safe_wheel_torque_x),
        .safe_wheel_torque_y_o(safe_wheel_torque_y),
        .safe_rcs_pulse_mask_o(safe_rcs_pulse_mask),
        .actuator_mode_o(actuator_mode),
        .safety_flags_o(safety_flags)
    );

    // Pack plant_out_bus[511:0] (16 x 32-bit words to external physical plant)
    assign plant_out_bus = {
        192'd0,
        safe_thrust_z,
        safe_thrust_x,
        {20'd0, safe_rcs_pulse_mask},
        safety_flags,
        actuator_mode,
        safe_torque_z,
        safe_thrust_y,
        safe_wheel_torque_z,
        safe_wheel_torque_y,
        safe_wheel_torque_x
    };

endmodule
