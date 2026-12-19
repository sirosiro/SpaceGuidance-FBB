// @intent:responsibility Unified 40-register AXI4-Lite top-level IP core for Stages 1-5
// space_guidance_top.v
// Unified Top-level AXI4-Lite IP Core for SpaceGuidance System (Stages 1-5)
`timescale 1ns / 1ps

module space_guidance_top #(
    parameter integer C_S_AXI_DATA_WIDTH      = 32,
    parameter integer C_S_AXI_ADDR_WIDTH      = 8,
    parameter integer WATCHDOG_TIMEOUT_CYCLES = 32'd1000000 // Real HW default: 10ms @ 100MHz
)(
    // AXI4-Lite Clock & Reset
    input  wire                                  s_axi_aclk,
    input  wire                                  s_axi_aresetn,
    // AXI4-Lite Write Address
    input  wire [C_S_AXI_ADDR_WIDTH-1 : 0]       s_axi_awaddr,
    /* verilator lint_off UNUSED */
    input  wire [2 : 0]                          s_axi_awprot,
    /* verilator lint_on UNUSED */
    input  wire                                  s_axi_awvalid,
    output wire                                  s_axi_awready,
    // AXI4-Lite Write Data
    input  wire [C_S_AXI_DATA_WIDTH-1 : 0]       s_axi_wdata,
    /* verilator lint_off UNUSED */
    input  wire [(C_S_AXI_DATA_WIDTH/8)-1 : 0]   s_axi_wstrb,
    /* verilator lint_on UNUSED */
    input  wire                                  s_axi_wvalid,
    output wire                                  s_axi_wready,
    // AXI4-Lite Write Response
    output wire [1 : 0]                          s_axi_bresp,
    output wire                                  s_axi_bvalid,
    input  wire                                  s_axi_bready,
    // AXI4-Lite Read Address
    input  wire [C_S_AXI_ADDR_WIDTH-1 : 0]       s_axi_araddr,
    /* verilator lint_off UNUSED */
    input  wire [2 : 0]                          s_axi_arprot,
    /* verilator lint_on UNUSED */
    input  wire                                  s_axi_arvalid,
    output wire                                  s_axi_arready,
    // AXI4-Lite Read Data
    output wire [C_S_AXI_DATA_WIDTH-1 : 0]       s_axi_rdata,
    output wire [1 : 0]                          s_axi_rresp,
    output wire                                  s_axi_rvalid,
    input  wire                                  s_axi_rready,

    // Synthesizable combinational register inspection / ILA read port
    input  wire [C_S_AXI_ADDR_WIDTH-1 : 0]       reg_peek_addr_i,
    output wire [C_S_AXI_DATA_WIDTH-1 : 0]       reg_peek_data_o,

    // External Raw Sensor Inputs (From Real Sensors on Zynq / FbbPlantBridge)
    input  wire [31:0]                           raw_sensor_adc_i,
    input  wire [31:0]                           ext_sensor_edge_i,
    input  wire                                  use_ext_sensor_edge_i,
    input  wire                                  ext_sensor_saturated_i,
    input  wire [31:0]                           hw_timestamp_lo_i,
    input  wire [31:0]                           hw_timestamp_hi_i,
    input  wire [31:0]                           imu_gyro_x_i,
    input  wire [31:0]                           imu_gyro_y_i,
    input  wire [31:0]                           imu_gyro_z_i,
    input  wire [31:0]                           imu_accel_x_i,
    input  wire [31:0]                           imu_accel_y_i,
    input  wire [31:0]                           imu_accel_z_i,
    input  wire [31:0]                           star_roll_i,
    input  wire [31:0]                           star_pitch_i,
    input  wire [31:0]                           star_yaw_i,
    input  wire [31:0]                           range_x_i,
    input  wire [31:0]                           range_y_i,
    input  wire [31:0]                           range_z_i,
    input  wire [31:0]                           rw_tach_x_i,
    input  wire [31:0]                           rw_tach_y_i,
    input  wire [31:0]                           rw_tach_z_i,
    input  wire [31:0]                           tank_fuel_q16_i,
    input  wire [31:0]                           load_cell_q16_i,
    input  wire [31:0]                           aux_sensor_0_i,
    input  wire [31:0]                           aux_sensor_1_i,
    input  wire [7:0]                            stage_profile_i,

    // Actuator & Protection Outputs (To Thrusters / RW / FbbPlantBridge)
    output wire [31:0]                           thruster_pwm_o,
    output wire                                  estop_interlock_o,
    output wire                                  seu_alert_o,
    output wire                                  wdg_timeout_o,
    output wire                                  irq_o,
    output wire [31:0]                           safe_thrust_cmd_x_o,
    output wire [31:0]                           safe_thrust_cmd_y_o,
    output wire [31:0]                           safe_thrust_cmd_z_o,
    output wire [31:0]                           safe_torque_cmd_o,
    output wire [31:0]                           safe_torque_cmd_x_o,
    output wire [31:0]                           safe_torque_cmd_y_o,
    output wire [31:0]                           safe_wheel_torque_cmd_o,
    output wire [31:0]                           safe_wheel_torque_x_o,
    output wire [31:0]                           safe_wheel_torque_y_o,
    output wire [11:0]                           safe_rcs_pulse_mask_o,
    output wire [31:0]                           actuator_mode_o,
    output wire [31:0]                           safety_flags_o
);

    // Unified Register Map Offsets (0x00 .. 0x9C)
    localparam [7:0] ADDR_CR_CTRL          = 8'h00;
    localparam [7:0] ADDR_SR_STATUS        = 8'h04;
    localparam [7:0] ADDR_SENSOR_RAW       = 8'h08;
    localparam [7:0] ADDR_SENSOR_EDGE      = 8'h0C;
    localparam [7:0] ADDR_THRUST_CMD_X     = 8'h10;
    localparam [7:0] ADDR_THRUST_CMD_Y     = 8'h14;
    localparam [7:0] ADDR_THRUST_CMD_Z     = 8'h18;
    localparam [7:0] ADDR_TORQUE_CMD       = 8'h1C;
    localparam [7:0] ADDR_SAFETY_LIMIT     = 8'h20;
    localparam [7:0] ADDR_WATCHDOG_KICK    = 8'h24;
    localparam [7:0] ADDR_CHAOS_FAULT_INJ  = 8'h28;
    localparam [7:0] ADDR_WHEEL_TORQUE_CMD = 8'h2C;
    localparam [7:0] ADDR_TORQUE_CMD_X     = 8'h30;
    localparam [7:0] ADDR_TORQUE_CMD_Y     = 8'h34;
    localparam [7:0] ADDR_WHEEL_TORQUE_X   = 8'h38;
    localparam [7:0] ADDR_WHEEL_TORQUE_Y   = 8'h3C;
    localparam [7:0] ADDR_RCS_PULSE_MASK   = 8'h40;
    localparam [7:0] ADDR_ACTUATOR_MODE    = 8'h44;
    localparam [7:0] ADDR_HW_TIMESTAMP_LO  = 8'h48;
    localparam [7:0] ADDR_HW_TIMESTAMP_HI  = 8'h4C;
    localparam [7:0] ADDR_IMU_GYRO_X       = 8'h50;
    localparam [7:0] ADDR_IMU_GYRO_Y       = 8'h54;
    localparam [7:0] ADDR_IMU_GYRO_Z       = 8'h58;
    localparam [7:0] ADDR_IMU_ACCEL_X      = 8'h5C;
    localparam [7:0] ADDR_IMU_ACCEL_Y      = 8'h60;
    localparam [7:0] ADDR_IMU_ACCEL_Z      = 8'h64;
    localparam [7:0] ADDR_STAR_ROLL        = 8'h68;
    localparam [7:0] ADDR_STAR_PITCH       = 8'h6C;
    localparam [7:0] ADDR_STAR_YAW         = 8'h70;
    localparam [7:0] ADDR_RANGE_X          = 8'h74;
    localparam [7:0] ADDR_RANGE_Y          = 8'h78;
    localparam [7:0] ADDR_RANGE_Z          = 8'h7C;
    localparam [7:0] ADDR_RW_TACH_X        = 8'h80;
    localparam [7:0] ADDR_RW_TACH_Y        = 8'h84;
    localparam [7:0] ADDR_RW_TACH_Z        = 8'h88;
    localparam [7:0] ADDR_TANK_FUEL_Q16    = 8'h8C;
    localparam [7:0] ADDR_LOAD_CELL_Q16    = 8'h90;
    localparam [7:0] ADDR_AUX_SENSOR_0     = 8'h94;
    localparam [7:0] ADDR_AUX_SENSOR_1     = 8'h98;
    localparam [7:0] ADDR_HW_CAP_INFO      = 8'h9C;

    // Control & Actuator Command Registers
    reg [31:0] reg_cr_ctrl;
    reg [31:0] reg_thrust_cmd_x;
    reg [31:0] reg_thrust_cmd_y;
    reg [31:0] reg_thrust_cmd_z;
    reg [31:0] reg_torque_cmd_z;
    reg [31:0] reg_torque_cmd_x;
    reg [31:0] reg_torque_cmd_y;
    reg [31:0] reg_safety_limit;
    reg [31:0] reg_chaos_fault_inj;
    reg [31:0] reg_wheel_torque_z;
    reg [31:0] reg_wheel_torque_x;
    reg [31:0] reg_wheel_torque_y;
    reg [11:0] reg_rcs_pulse_mask;
    reg [31:0] reg_actuator_mode;
    reg        wdg_kick_pulse;
    reg        fault_clear_pulse;
    reg        command_write_pulse;

    // AXI handshakes (independent AW/W channel latching per AMBA AXI4-Lite)
    reg                               aw_latched;
    reg [C_S_AXI_ADDR_WIDTH-1 : 0]    awaddr_latched;
    reg                               w_latched;
    reg [31:0]                        wdata_latched;
    reg                               bvalid_reg;
    reg                               arready_reg;
    reg                               rvalid_reg;
    reg [31:0]                        rdata_reg;

    wire write_chan_open = s_axi_aresetn && (!bvalid_reg || s_axi_bready);
    wire aw_ready_sig    = write_chan_open && !aw_latched;
    wire w_ready_sig     = write_chan_open && !w_latched;
    wire aw_handshake    = s_axi_awvalid && aw_ready_sig;
    wire w_handshake     = s_axi_wvalid  && w_ready_sig;
    wire write_commit    = (aw_latched || aw_handshake) && (w_latched || w_handshake);
    wire [C_S_AXI_ADDR_WIDTH-1 : 0] write_addr_eff = aw_latched ? awaddr_latched : s_axi_awaddr;
    wire [31:0]                     write_data_eff = w_latched  ? wdata_latched  : s_axi_wdata;

    assign s_axi_awready = aw_ready_sig;
    assign s_axi_wready  = w_ready_sig;
    assign s_axi_bvalid  = bvalid_reg;
    assign s_axi_bresp   = 2'b00; // OKAY
    assign s_axi_arready = arready_reg;
    assign s_axi_rvalid  = rvalid_reg;
    assign s_axi_rresp   = 2'b00; // OKAY
    assign s_axi_rdata   = rdata_reg;

    // Internal signals
    wire [31:0] line_centroid_q16;
    wire        line_sensor_saturated;
    wire        sensor_saturated = (!use_ext_sensor_edge_i && line_sensor_saturated) | ext_sensor_saturated_i;
    wire [31:0] sensor_edge_mux  = use_ext_sensor_edge_i ? ext_sensor_edge_i : line_centroid_q16;
    wire        estop_tripped;
    wire        wdg_timeout;
    wire        internal_seu_alert;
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

    assign estop_interlock_o       = estop_tripped;
    assign seu_alert_o             = internal_seu_alert;
    assign wdg_timeout_o           = wdg_timeout;
    assign irq_o                   = estop_tripped || internal_seu_alert || sensor_saturated;
    assign safe_thrust_cmd_x_o     = safe_thrust_x;
    assign safe_thrust_cmd_y_o     = safe_thrust_y;
    assign safe_thrust_cmd_z_o     = safe_thrust_z;
    assign safe_torque_cmd_o       = safe_torque_z;
    assign safe_torque_cmd_x_o     = safe_torque_x;
    assign safe_torque_cmd_y_o     = safe_torque_y;
    assign safe_wheel_torque_cmd_o = safe_wheel_torque_z;
    assign safe_wheel_torque_x_o   = safe_wheel_torque_x;
    assign safe_wheel_torque_y_o   = safe_wheel_torque_y;
    assign safe_rcs_pulse_mask_o   = safe_rcs_pulse_mask;
    assign actuator_mode_o         = reg_actuator_mode;
    assign safety_flags_o          = {
        25'd0,
        reg_chaos_fault_inj[0],
        reg_cr_ctrl[1],
        reg_cr_ctrl[3],
        wdg_timeout,
        internal_seu_alert,
        estop_tripped,
        reg_cr_ctrl[0]
    };

    line_sensor_filter u_filter (
        .clk(s_axi_aclk),
        .rst_n(s_axi_aresetn),
        .raw_adc_i(raw_sensor_adc_i),
        .line_centroid_q16_o(line_centroid_q16),
        .sensor_saturated_o(line_sensor_saturated)
    );

    safety_interlock #(
        .WATCHDOG_TIMEOUT_CYCLES(WATCHDOG_TIMEOUT_CYCLES)
    ) u_interlock (
        .clk(s_axi_aclk),
        .rst_n(s_axi_aresetn),
        .system_enable_i(reg_cr_ctrl[0]),
        .wdg_kick_i(wdg_kick_pulse),
        .manual_estop_i(reg_cr_ctrl[1]),
        .fault_clear_i(fault_clear_pulse),
        .chaos_seu_inject_i(reg_chaos_fault_inj[0]),
        .command_write_strobe_i(command_write_pulse),
        .thrust_x_cmd_i(reg_thrust_cmd_x),
        .thrust_y_cmd_i(reg_thrust_cmd_y),
        .thrust_z_cmd_i(reg_thrust_cmd_z),
        .torque_z_cmd_i(reg_torque_cmd_z),
        .torque_x_cmd_i(reg_torque_cmd_x),
        .torque_y_cmd_i(reg_torque_cmd_y),
        .wheel_torque_z_cmd_i(reg_wheel_torque_z),
        .wheel_torque_x_cmd_i(reg_wheel_torque_x),
        .wheel_torque_y_cmd_i(reg_wheel_torque_y),
        .rcs_pulse_mask_i(reg_rcs_pulse_mask),
        .safety_limit_i(reg_safety_limit),
        .estop_tripped_o(estop_tripped),
        .wdg_timeout_o(wdg_timeout),
        .seu_alert_o(internal_seu_alert),
        .safe_thrust_x_o(safe_thrust_x),
        .safe_thrust_y_o(safe_thrust_y),
        .safe_thrust_z_o(safe_thrust_z),
        .safe_torque_z_o(safe_torque_z),
        .safe_torque_x_o(safe_torque_x),
        .safe_torque_y_o(safe_torque_y),
        .safe_wheel_torque_z_o(safe_wheel_torque_z),
        .safe_wheel_torque_x_o(safe_wheel_torque_x),
        .safe_wheel_torque_y_o(safe_wheel_torque_y),
        .safe_rcs_pulse_mask_o(safe_rcs_pulse_mask)
    );

    rcs_thruster_pwm u_pwm (
        .clk(s_axi_aclk),
        .rst_n(s_axi_aresetn),
        .estop_tripped_i(estop_tripped),
        .cmd_thrust_x_i(safe_thrust_x),
        .cmd_thrust_y_i(safe_thrust_y),
        .cmd_thrust_z_i(safe_thrust_z),
        .cmd_torque_z_i(safe_torque_z),
        .cmd_torque_x_i(safe_torque_x),
        .cmd_torque_y_i(safe_torque_y),
        .safe_rcs_pulse_mask_i(safe_rcs_pulse_mask),
        .thruster_pwm_o(thruster_pwm_o)
    );

    // Unified Register Read Decode
    function [31:0] read_reg_fn;
        input [7:0] raddr;
        begin
            case (raddr)
                ADDR_CR_CTRL:          read_reg_fn = reg_cr_ctrl;
                ADDR_SR_STATUS:        read_reg_fn = {27'd0, sensor_saturated, wdg_timeout, internal_seu_alert, estop_tripped, reg_cr_ctrl[0]};
                ADDR_SENSOR_RAW:       read_reg_fn = raw_sensor_adc_i;
                ADDR_SENSOR_EDGE:      read_reg_fn = sensor_edge_mux;
                ADDR_THRUST_CMD_X:     read_reg_fn = safe_thrust_x;
                ADDR_THRUST_CMD_Y:     read_reg_fn = safe_thrust_y;
                ADDR_THRUST_CMD_Z:     read_reg_fn = safe_thrust_z;
                ADDR_TORQUE_CMD:       read_reg_fn = safe_torque_z;
                ADDR_SAFETY_LIMIT:     read_reg_fn = reg_safety_limit;
                ADDR_WATCHDOG_KICK:    read_reg_fn = 32'd0;
                ADDR_CHAOS_FAULT_INJ:  read_reg_fn = reg_chaos_fault_inj;
                ADDR_WHEEL_TORQUE_CMD: read_reg_fn = safe_wheel_torque_z;
                ADDR_TORQUE_CMD_X:     read_reg_fn = safe_torque_x;
                ADDR_TORQUE_CMD_Y:     read_reg_fn = safe_torque_y;
                ADDR_WHEEL_TORQUE_X:   read_reg_fn = safe_wheel_torque_x;
                ADDR_WHEEL_TORQUE_Y:   read_reg_fn = safe_wheel_torque_y;
                ADDR_RCS_PULSE_MASK:   read_reg_fn = {20'd0, safe_rcs_pulse_mask};
                ADDR_ACTUATOR_MODE:    read_reg_fn = reg_actuator_mode;
                ADDR_HW_TIMESTAMP_LO:  read_reg_fn = hw_timestamp_lo_i;
                ADDR_HW_TIMESTAMP_HI:  read_reg_fn = hw_timestamp_hi_i;
                ADDR_IMU_GYRO_X:       read_reg_fn = imu_gyro_x_i;
                ADDR_IMU_GYRO_Y:       read_reg_fn = imu_gyro_y_i;
                ADDR_IMU_GYRO_Z:       read_reg_fn = imu_gyro_z_i;
                ADDR_IMU_ACCEL_X:      read_reg_fn = imu_accel_x_i;
                ADDR_IMU_ACCEL_Y:      read_reg_fn = imu_accel_y_i;
                ADDR_IMU_ACCEL_Z:      read_reg_fn = imu_accel_z_i;
                ADDR_STAR_ROLL:        read_reg_fn = star_roll_i;
                ADDR_STAR_PITCH:       read_reg_fn = star_pitch_i;
                ADDR_STAR_YAW:         read_reg_fn = star_yaw_i;
                ADDR_RANGE_X:          read_reg_fn = range_x_i;
                ADDR_RANGE_Y:          read_reg_fn = range_y_i;
                ADDR_RANGE_Z:          read_reg_fn = range_z_i;
                ADDR_RW_TACH_X:        read_reg_fn = rw_tach_x_i;
                ADDR_RW_TACH_Y:        read_reg_fn = rw_tach_y_i;
                ADDR_RW_TACH_Z:        read_reg_fn = rw_tach_z_i;
                ADDR_TANK_FUEL_Q16:    read_reg_fn = tank_fuel_q16_i;
                ADDR_LOAD_CELL_Q16:    read_reg_fn = load_cell_q16_i;
                ADDR_AUX_SENSOR_0:     read_reg_fn = aux_sensor_0_i;
                ADDR_AUX_SENSOR_1:     read_reg_fn = aux_sensor_1_i;
                ADDR_HW_CAP_INFO:      read_reg_fn = {16'h5347, 8'h02, stage_profile_i};
                default:               read_reg_fn = 32'd0;
            endcase
        end
    endfunction

    assign reg_peek_data_o = read_reg_fn(reg_peek_addr_i);

    // AXI4-Lite Write logic (supports simultaneous and staggered AW/W arrival)
    always @(posedge s_axi_aclk or negedge s_axi_aresetn) begin
        if (!s_axi_aresetn) begin
            aw_latched          <= 1'b0;
            awaddr_latched      <= {C_S_AXI_ADDR_WIDTH{1'b0}};
            w_latched           <= 1'b0;
            wdata_latched       <= 32'd0;
            bvalid_reg          <= 1'b0;
            reg_cr_ctrl         <= 32'd0;
            reg_thrust_cmd_x    <= 32'd0;
            reg_thrust_cmd_y    <= 32'd0;
            reg_thrust_cmd_z    <= 32'd0;
            reg_torque_cmd_z    <= 32'd0;
            reg_torque_cmd_x    <= 32'd0;
            reg_torque_cmd_y    <= 32'd0;
            reg_safety_limit    <= 32'h0001_0000; // Default clamp limit: 1.0 (Q16.16)
            reg_chaos_fault_inj <= 32'd0;
            reg_wheel_torque_z  <= 32'd0;
            reg_wheel_torque_x  <= 32'd0;
            reg_wheel_torque_y  <= 32'd0;
            reg_rcs_pulse_mask  <= 12'd0;
            reg_actuator_mode   <= 32'd0;
            wdg_kick_pulse      <= 1'b0;
            fault_clear_pulse   <= 1'b0;
            command_write_pulse <= 1'b0;
        end else begin
            wdg_kick_pulse      <= 1'b0;
            fault_clear_pulse   <= 1'b0;
            command_write_pulse <= 1'b0;

            if (write_commit) begin
                aw_latched <= 1'b0;
                w_latched  <= 1'b0;
                bvalid_reg <= 1'b1;
                case (write_addr_eff)
                    ADDR_CR_CTRL: begin
                        reg_cr_ctrl       <= {write_data_eff[31:3], 1'b0, write_data_eff[1:0]};
                        fault_clear_pulse <= write_data_eff[2];
                    end
                    ADDR_THRUST_CMD_X:     begin reg_thrust_cmd_x    <= write_data_eff; command_write_pulse <= 1'b1; end
                    ADDR_THRUST_CMD_Y:     begin reg_thrust_cmd_y    <= write_data_eff; command_write_pulse <= 1'b1; end
                    ADDR_THRUST_CMD_Z:     begin reg_thrust_cmd_z    <= write_data_eff; command_write_pulse <= 1'b1; end
                    ADDR_TORQUE_CMD:       begin reg_torque_cmd_z    <= write_data_eff; command_write_pulse <= 1'b1; end
                    ADDR_SAFETY_LIMIT:     reg_safety_limit    <= write_data_eff;
                    ADDR_WATCHDOG_KICK:    wdg_kick_pulse      <= (write_data_eff != 32'd0);
                    ADDR_CHAOS_FAULT_INJ:  reg_chaos_fault_inj <= write_data_eff;
                    ADDR_WHEEL_TORQUE_CMD: begin reg_wheel_torque_z  <= write_data_eff; command_write_pulse <= 1'b1; end
                    ADDR_TORQUE_CMD_X:     begin reg_torque_cmd_x    <= write_data_eff; command_write_pulse <= 1'b1; end
                    ADDR_TORQUE_CMD_Y:     begin reg_torque_cmd_y    <= write_data_eff; command_write_pulse <= 1'b1; end
                    ADDR_WHEEL_TORQUE_X:   begin reg_wheel_torque_x  <= write_data_eff; command_write_pulse <= 1'b1; end
                    ADDR_WHEEL_TORQUE_Y:   begin reg_wheel_torque_y  <= write_data_eff; command_write_pulse <= 1'b1; end
                    ADDR_RCS_PULSE_MASK:   begin reg_rcs_pulse_mask  <= write_data_eff[11:0]; command_write_pulse <= 1'b1; end
                    ADDR_ACTUATOR_MODE:    reg_actuator_mode   <= write_data_eff;
                    default: ;
                endcase
            end else begin
                if (aw_handshake) begin
                    aw_latched     <= 1'b1;
                    awaddr_latched <= s_axi_awaddr;
                end
                if (w_handshake) begin
                    w_latched     <= 1'b1;
                    wdata_latched <= s_axi_wdata;
                end
                if (s_axi_bready && bvalid_reg) begin
                    bvalid_reg <= 1'b0;
                end
            end
        end
    end

    // AXI4-Lite Read logic
    always @(posedge s_axi_aclk or negedge s_axi_aresetn) begin
        if (!s_axi_aresetn) begin
            arready_reg <= 1'b0;
            rvalid_reg  <= 1'b0;
            rdata_reg   <= 32'd0;
        end else begin
            if (~arready_reg && s_axi_arvalid && (~rvalid_reg || s_axi_rready)) begin
                arready_reg <= 1'b1;
            end else begin
                arready_reg <= 1'b0;
            end

            if (arready_reg && s_axi_arvalid) begin
                rvalid_reg <= 1'b1;
                rdata_reg  <= read_reg_fn(s_axi_araddr);
            end else if (s_axi_rready && rvalid_reg) begin
                rvalid_reg <= 1'b0;
            end
        end
    end

endmodule
