# SpaceGuidance-FBB RTL IP Core: 航空宇宙仕様 AXI4-Lite ガイダンス＆安全監視サブシステム

本ディレクトリ（`rtl/`）には、SpaceGuidance-FBB の宇宙機ガイダンス・航法・制御（GNC）およびフェイルセーフを担う **AXI4-Lite 準拠のハードウェア IP コア** の Verilog-HDL ソースコードが格納されています。

実機（AMD Xilinx Zynq-7000 / Zynq UltraScale+）への論理合成（Vivado）および、Verilator によるサイクル精度シミュレーション（F-BB Co-simulation）の双方に完全対応しています。

---

## 1. サブシステム全体アーキテクチャ

本 IP コアは、ソフトウェア（CPU / Linux / RTOS / `pilot.py`）が暴走・遅延した場合でも機体の致命的破損を防ぐため、**「ハードウェア主導の自律安全インターロック」** を中核に据えた 4 つの協調モジュールで構成されています。

```mermaid
graph TD
    subgraph AXI_CORE["space_guidance_top.v (AXI4-Lite IP Core)"]
        AXI_SLV["AXI4-Lite スレーブ・インターフェース<br/>(32bit データ / 8bit アドレス 0x00〜0x9C / ILA peek ポート)"]
        REGS["制御・コマンド・生センサレジスタ群 (計40本)<br/>(CR_CTRL, THRUST/TORQUE/RW各3軸, RCS_PULSE_MASK, IMU/STAR/RANGE等)"]
    end

    subgraph DSP_CORE["line_sensor_filter.v"]
        ADC_UNPACK["8ch x 4bit ADC アンプ分解"]
        GLARE_DET["太陽光飽和 (Solar Glare) ハードウェア検知"]
        CENTROID["Q16.16 固定小数点 重心演算器<br/>(加重平均 ＆ リアルタイム除算)"]
    end

    subgraph SAFETY_CORE["safety_interlock.v"]
        WDG["ハードウェア・ウォッチドッグタイマ<br/>(10ms @ 100MHz カウンタ)"]
        SEU["10-bit 独立 パリティ監視器<br/>(9軸コマンド + 12ch RCSマスク SEU検知)"]
        CLAMP["9軸両極性 Q16.16 安全リミッター<br/>(上限クランプ ＆ E-STOP 時 1クロック全遮断)"]
    end

    subgraph ACTUATOR_CORE["rcs_thruster_pwm.v"]
        Q16_DUTY["Q16.16 ➔ 8bit PWM デューティ変換器"]
        FULL_BURN["デューティ比 100% 連続出力ロジック<br/>(ドロップアウト防止)"]
        NOZZLE_MIX["32ch 推進・姿勢・直接パルス PWM ミキサー<br/>(thruster_pwm_o[31:0])"]
    end

    AXI_SLV <--> REGS
    ADC_UNPACK --> GLARE_DET
    ADC_UNPACK --> CENTROID
    CENTROID -->|Q16.16 重心| REGS
    REGS --> SAFETY_CORE
    SAFETY_CORE -->|クランプ済み安全指令| ACTUATOR_CORE
    SAFETY_CORE -->|E-STOP / SEU / WDG| AXI_SLV
```

---

## 2. モジュール一覧と責務

| モジュール名 | ファイル名 | 規模 | 主な機能と責務 |
| :--- | :--- | :---: | :--- |
| **Top-Level IP Core** | [`space_guidance_top.v`](./space_guidance_top.v) | ~434行 | 8-bit AXI4-Lite スレーブバスIF (40レジスタ `0x00`〜`0x9C`)、外部センサ入力多重化、組み合わせ参照ポート (`reg_peek_addr_i`/`reg_peek_data_o`)、IRQ生成 |
| **Sensor DSP Filter** | [`line_sensor_filter.v`](./line_sensor_filter.v) | ~56行 | 8ch ADC 信号処理、太陽光グレア飽和検知、Q16.16 センサ重心リアルタイム計算 |
| **Safety Interlock** | [`safety_interlock.v`](./safety_interlock.v) | ~149行 | ウォッチドッグタイマ、10-bit 独立 SEU パリティ監視、9軸安全クランプ + 12ch パルス遮断、`fault_clear_i` 復帰 |
| **Thruster PWM Mixer** | [`rcs_thruster_pwm.v`](./rcs_thruster_pwm.v) | ~90行 | 符号付き Q16.16 から 8-bit PWM への変換、デューティ比 100% 連続出力、32ch 推進・直接パルス出力 (`thruster_pwm_o[31:0]`) |

---

## 3. レジスタマップ (Unified AXI4-Lite MMIO: `0x00` 〜 `0x9C` / 40レジスタ)

AXI4-Lite バス（8-bit アドレス空間）からアクセス可能な全 5 ステージ共通レジスタ一覧です（ベースアドレスは DTS の `reg` 属性に準拠。※シミュレーションの Strict Lockstep 同期時は、`scenario/*/config.gtr` に仮想ストローブ `STEP_COMMIT @ 0xA0 : WO` が定義され、F-BB C++ `sim_main.cpp` でインターセプト・自動クリアされます）。

| オフセット | レジスタ名 | アクセス | 型 / 形式 | 説明 |
| :---: | :--- | :---: | :---: | :--- |
| `0x00` | **`CR_CTRL`** | R/W | `uint32` | 制御レジスタ<br>・Bit 0: `SYSTEM_ENABLE` (1 で回路動作有効化)<br>・Bit 1: `MANUAL_ESTOP` (1 で手動緊急停止)<br>・Bit 2: `FAULT_CLEAR` (1書込みで E-STOP/SEU ラッチクリア・自己クリア)<br>・Bit 3: `MISSION_ENGAGE` (`CR_MISSION_ENGAGE`: ミッション開始フラグ) |
| `0x04` | **`SR_STATUS`** | R | `uint32` | ステータスレジスタ<br>・Bit 0: `SYSTEM_ENABLE_STATUS`<br>・Bit 1: `ESTOP_TRIPPED` (非常停止発動中)<br>・Bit 2: `SEU_ALERT` (宇宙線ビット反転検知)<br>・Bit 3: `WDG_TIMEOUT` (ウォッチドッグ満了)<br>・Bit 4: `SENSOR_SATURATED` (太陽光等センサ飽和検知、`!use_ext_sensor_edge_i` により Stage 1 限定または外部飽和入力時のみ) |
| `0x08` | **`SENSOR_RAW`** | R | `uint32` | 8ch 光学ラインセンサ ADC 生値（各 4-bit $\times$ 8チャンネル）。Stage 5 ではプラント側で `0x00FFFF00u` マスクを適用し、`[15:8]` (`gyro_mag`) のみ公開（`[7:0]` 健全性マスク・`[31:24]` `is_detumbled` オラクル遮断） |
| `0x0C` | **`SENSOR_EDGE`** | R | `int32` / `uint32` | Stage 1/4: 符号付き Q16.16 重心/Yオフセット、Stage 2: 光学マーク整数値、Stage 3: パック整数 `(det_cnt << 24) \| (det_mask << 20) \| (joint_mask << 16) \| uint16(px * 100.0)` |
| `0x10` | **`THRUST_CMD_X`**| R/W | `int32` (Q16.16) | X軸主推力指令値（読出し時はインターロック・クランプ後を返却） |
| `0x14` | **`THRUST_CMD_Y`**| R/W | `int32` (Q16.16) | Y軸横移動推力指令値（同上） |
| `0x18` | **`THRUST_CMD_Z`**| R/W | `int32` (Q16.16) | Z軸垂直推力指令値（同上） |
| `0x1C` | **`TORQUE_CMD`**  | R/W | `int32` (Q16.16) | RCS 旋回トルク指令値（Yaw軸、同上） |
| `0x20` | **`SAFETY_LIMIT`**| R/W | `uint32` (Q16.16)| ハードウェア安全限界値（リセット初期値 `0x0001_0000` = `1.0` Q16.16） |
| `0x24` | **`WATCHDOG_KICK`**| WO | ストローブ | ウォッチドッグタイマリセット（書込み時にパルス生成、読出しは `0`） |
| `0x28` | **`CHAOS_FAULT_INJ`**| R/W | `uint32` | カオス障害注入制御（Bit 0: `CHAOS_SEU_INJECT` 等） |
| `0x2C` | **`WHEEL_TORQUE_CMD`**| R/W | `int32` (Q16.16)| リアクションホイール Z軸（Yaw）目標トルク指令値 |
| `0x30` | **`TORQUE_CMD_X`** | R/W | `int32` (Q16.16) | 拡張 6-DoF: RCS ロールトルク指令値 |
| `0x34` | **`TORQUE_CMD_Y`** | R/W | `int32` (Q16.16) | 拡張 6-DoF: RCS ピッチトルク指令値 |
| `0x38` | **`WHEEL_TORQUE_X`** | R/W | `int32` (Q16.16) | 拡張 6-DoF: リアクションホイール X軸トルク指令値 |
| `0x3C` | **`WHEEL_TORQUE_Y`** | R/W | `int32` (Q16.16) | 拡張 6-DoF: リアクションホイール Y軸トルク指令値 |
| `0x40` | **`RCS_PULSE_MASK`** | R/W | `uint32` (`[11:0]`) | 12ch RCS スラスタ直接パルス噴射マスク（安全インターロック連動） |
| `0x44` | **`ACTUATOR_MODE`** | R/W | `uint32` | アクチュエータ動作モード / スキャン制御指令 |
| `0x48`〜`0x4C` | **`HW_TIMESTAMP_LO/HI`** | R | `uint64` (2x32b) | 外部プラント／ハードウェア同期マイクロ秒カウンタ |
| `0x50`〜`0x58` | **`IMU_GYRO_X/Y/Z`** | R | `int32` (Q16.16) | 3軸ジャイロ角速度生データ ($\text{rad/s}$) |
| `0x5C`〜`0x64` | **`IMU_ACCEL_X/Y/Z`** | R | `int32` (Q16.16) | 3軸加速度計生データ ($\text{m/s}^2$) |
| `0x68`〜`0x70` | **`STAR_ROLL/PITCH/YAW`** | R | `int32` (Q16.16) | スタートラッカー姿勢角（Roll / Pitch / Yaw $\text{rad}$) |
| `0x74`〜`0x7C` | **`RANGE_X/Y/Z`** | R | `int32` (Q16.16) | レンジファインダ・相対座標生測定値 |
| `0x80`〜`0x88` | **`RW_TACH_X/Y/Z`** | R | `int32` (Q16.16) | 3軸リアクションホイール回転数タコメータ（RPM） |
| `0x8C` | **`TANK_FUEL_Q16`** | R | `uint32` (Q16.16) | 推進剤残量生センサ値 |
| `0x90` | **`LOAD_CELL_Q16`** | R | `int32` (Q16.16) | ロードセル / ケーブル張力生センサ値 |
| `0x94`〜`0x98` | **`AUX_SENSOR_0/1`** | R | `int32` (Q16.16) | ステージ別補助生センサ入力（曲率ヒント、ターゲット角速度等） |
| `0x9C` | **`HW_CAP_INFO`** | R | `uint32` | IP識別情報（`{16'h5347 ('SG'), 8'h02, stage_profile_i}`） |

---

## 4. 航空宇宙仕様・本格安全設計の詳細解説

### ① 宇宙放射線（SEU: Single Event Upset）のハードウェアパリティ監視
宇宙環境では高エネルギー宇宙線により、レジスタのフリップフロップが突然反転する「SEU（ソフトエラー）」が発生します。
* **独立 10-bit パリティ（`stored_parity`）**:
  一般的な全体排他的論理和（XOR）では、偶数個のビットが同時に化けた際にキャンセルされて見落とすリスクがあります。
  本回路では、9 軸の推力・トルク指令と 12ch `RCS_PULSE_MASK` の計 10 チャンネルそれぞれに対して独立した 1-bit パリティを割り当てています：
  ```verilog
  wire [9:0] current_parity = {
      ^rcs_pulse_mask_i, ^wheel_torque_y_cmd_i, ^wheel_torque_x_cmd_i, ^wheel_torque_z_cmd_i,
      ^torque_y_cmd_i, ^torque_x_cmd_i, ^thrust_z_cmd_i, ^torque_z_cmd_i, ^thrust_y_cmd_i, ^thrust_x_cmd_i
  };
  ```
* **自発的ビット反転のトラップ**:
  CPU による書き込みストローブ（`command_write_strobe_i`）がないタイミングで `current_parity != stored_parity` を検知した場合、ハードウェアが自律的に `seu_alert_o` をアサートし、即座にフェイルセーフへ遷移します。

### ② ハードウェア安全リミッター ＆ E-STOP（フェイルセーフ）
* **絶対値超過のリアルタイムクランプ**:
  ソフトウェアのゲイン発散やバグにより指令値が `safety_limit_i` を超えた場合、ハードウェア側で符号判定を行い、全 9 軸の指令値を許容最大値（$\pm \text{safety\_limit}$）へ自動クリッピングします。
* **1クロック即時全遮断**:
  `manual_estop_i`、`wdg_timeout_o`、`seu_alert_o` のいずれかがトリップした場合、全 9 軸アクチュエータ出力および 12ch `safe_rcs_pulse_mask_o` を 1 サイクルで強制ゼロへ遮断し、推力暴走を物理的に阻止します（復帰時は `CR_CTRL[2]` `FAULT_CLEAR` ストローブで解除可能）。

### ③ デューティ比 100% 連続出力 PWM（ドロップアウト防止）
一般的な 8-bit カウンタ比較型 PWM（`duty > counter`）では、最大値 `255 (0xFF)` を設定してもカウンタが `255` に達した瞬間に 1 サイクルだけ `0` に落ちる「ドロップアウト（$255/256 \approx 99.6\%$）」が発生します。
本回路では飽和判定回路を組み込み、最大指令時の**ドロップアウトなしの 100% 連続出力**を保証しています：
```verilog
wire act_tx = (duty_tx == 8'hFF) ? 1'b1 : (duty_tx > pwm_counter);
```

### ④ 固定小数点 Q16.16 センサ重心 DSP
浮動小数点演算器（FPU）を搭載すると FPGA の LUT/DSP スライスを大量に消費するため、センサの加重平均演算は固定小数点 Q16.16 整数演算で完結させています。除算結果から基準オフセット（$3.5 \times 65536 = 229376$）を減算することで、ゼロセンタリングされた精密な重心偏差が得られます。

---

## 5. 実機（実宇宙機）展開における責務境界とオミット（簡略化）事項

本 IP コアは、実機 FPGA（Zynq 等）に書き込めばそのまま電磁弁を駆動できる完全な論理合成回路ですが、アビオニクス（航空宇宙電子機器）全体における役割は **「推進系・安全監視サブシステム（Propulsion & Safety Interlock Subsystem）」** に特化しています。

そのため、**「もし本当に物理的な機体（フライトモデル）を製作して自律飛行させる場合」** は、以下の機能がアビオニクス全体として必要となり、本 IP コア内部では意図的にオミット（抽象化、または外付け前提）されています。

```mermaid
graph TD
    subgraph SENSORS["外部センサ群（実機要件）"]
        IMU["9軸 IMU (ジャイロ / 加速度計)"]
        STAR["スタートラッカー / 太陽センサ"]
        ADC_CHIP["外付け ADC チップ (SPI/I2C)"]
    end

    subgraph FPGA_ZYNQ["AMD Xilinx Zynq (SoC)"]
        subgraph CPU_PS["ARM CPU (PS側)"]
            PILOT["ガイダンス計算・軌道計画<br/>(pilot.py / C++ Flight SW)"]
        end

        subgraph PL_RTL["FPGA ファブリック (PL側)"]
            THIS_RTL["★ 本 IP コア (SG-FBB RTL)<br/>・推進 PWM・安全インターロック<br/>・SEU パリティ・重心 DSP"]
            SPI_CORE["【外部必要】SPI / I2C マスタ通信 IP"]
            MOTOR_FOC["【外部必要】リアクションホイール用<br/>三相 BLDC モータドライバ (FOC)"]
        end
    end

    subgraph ACTUATORS["外部アクチュエータ（実機要件）"]
        FET["MOSFET / バルブ駆動パワエレ基板"]
        VALVE["実物 RCS スラスター電磁弁"]
        WHEEL_MOTOR["実物 ブラシレスモータ (RW)"]
    end

    SENSORS -->|SPI / I2C / アナログ| FPGA_ZYNQ
    IMU --> SPI_CORE
    ADC_CHIP --> SPI_CORE
    SPI_CORE --> CPU_PS
    CPU_PS -->|AXI4-Lite| THIS_RTL
    THIS_RTL -->|thruster_pwm_o| FET
    FET --> VALVE
    THIS_RTL -->|目標トルク指令| MOTOR_FOC
    MOTOR_FOC --> WHEEL_MOTOR
```

### 実機展開時の機能スコープ対比表

| 機能カテゴリ | 本 IP コアの実装状況 | 実宇宙機（フライトモデル）展開時の要件 / オミット理由 |
| :--- | :---: | :--- |
| **スラスター電磁弁 PWM 駆動** | **◎ 完全実装** | `thruster_pwm_o[31:0]`（32ch 連続・最小インパルス PWM）から実機の FET パワエレ基板へ直結してガスバルブを開閉可能。 |
| **安全インターロック & E-STOP** | **◎ 完全実装** | ウォッチドッグ満了時や SEU 発生時に 1 クロックで推力を強制全閉にする実機安全回路。 |
| **宇宙線 SEU パリティ監視** | **◎ 完全実装** | レジスタの自発的ビット反転（ソフトエラー）を自律検知してアラートをトリップ。 |
| **光学センサ重心 DSP** | **◎ 完全実装** | 8ch ADC から Q16.16 固定小数点除算によりリアルタイムに重心を算出。 |
| **外部センサ通信 (SPI/I2C/XADC)** | **△ オミット**<br>(パラレル入力) | 本回路は `raw_sensor_adc_i`（32-bit パラレル）として受ける設計。実機では外部 ADC チップや IMU と通信するための **SPI / I2C マスタ IP、または Xilinx XADC/SYSMON** を外側に配置する必要があります。 |
| **リアクションホイール駆動 (FOC)** | **△ オミット**<br>(目標トルク出力) | 本回路は目標トルク値（`WHEEL_TORQUE_CMD`）を出力・保持するのみです。実物の三相ブラシレス DC モータを駆動するには、**ベクトル制御（FOC）PWM 生成回路やエンコーダ読取回路（QEI）** を外付けする必要があります。 |
| **パワエレ・アナログ駆動層** | **× オミット**<br>(デジタル信号のみ) | FPGA の 3.3V LVCMOS 出力では実物の 12V/24V 高圧ガス弁を駆動できないため、**フライバックダイオード付き MOSFET スイッチング基板** が物理的に必須となります。 |
| **高度航法センサ (IMU / Star Tracker)** | **× オミット**<br>(上位FW責務) | ジャイロやスタートラッカー等の航法データ取得とカルマンフィルタ計算は、Zynq PS 側（CPU 上のフライトソフトウェア）の責務として分離されています。 |

---

## 6. 合成・検証環境

* **実機 FPGA 合成**:
  AMD Xilinx Vivado にて「Create and Package New IP」ウィザードから本ディレクトリの Verilog ファイルを読み込ませることで、そのまま Block Design（IP Integrator）上に AXI4-Lite ペリフェラルとして配置可能です。
* **F-BB 仮想検証**:
  Verilator により C++ クラスへトランスパイルされ、`SpaceGuidance-FBB` のシミュレータ環境でミリ秒単位のクロックサイクル精度で協調動作します。

