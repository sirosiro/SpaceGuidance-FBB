# ARCHITECTURE_MANIFEST: SpaceGuidance-FBB

## 1. 存在意義と設計原則 (Core Value & Principles)

**SpaceGuidance-FBB** は、組み込み教育・制御競技の原点である「ライントレースロボット」の制御概念を、極限環境である「宇宙探査・軌道誘導（Space Guidance）」へと発展・応用した、FPGA-BoardlessBench (F-BB) 向けの完全独立型プラグインである。

F-BB は AMD Xilinx Zynq 等の SoC-FPGA ボードをホスト PC 上で再現する基盤であるため、`-FBB` サフィックスを持つ本プロジェクトも **PS（Linux CPU）／PL（FPGA RTL）／外部物理世界（宇宙物理エミュレータ & 観測系）の厳格な 3 層分離** を最上位の不変条件として遵守する。

### 設計原則
1. **実機透過性と RTL 迂回禁止 (Hardware Transparency & No-Bypass Invariant)**:
   - `pilot.py`（および将来の `pilot.rs` / `pilot.cpp`）と PS 側サポートライブラリは、**`/dev/uio0`（PL 側 AXI4-Lite MMIO レジスタ）のみ** を通じてハードウェアへアクセスする。物理エミュレータや外部観測ファイルへ直接アクセスして RTL を迂回することを例外なく禁止する。
   - 外部物理エミュレータ（`space_physics_plant`）は `/tmp/vfpga_reg` を開かず、F-BB 汎用 `FbbPlantBridge`（`/tmp/fbb_plant_io.sock`、F-BB ADR #018）経由で Verilator RTL（`vfpga_sim`）の外部ピン出力のみを受領して力学積分を行い、物理結果から生成したセンサ生値を RTL の外部ピン入力へ返す。
   - 本プロジェクトで構築した RTL（`rtl/space_guidance_top.v`）および PS 側ソフトウェアは、実機 Zynq / Vivado 開発環境へ透過的に持ち込み、外部ピンを実センサ／実アクチュエータ IP へ接続し直すことでそのまま継続開発できる構造を維持する。
2. **PS / PL 責務分離と Rust 基盤サポートライブラリ (`sg_avionics`)**:
   - **PL (FPGA RTL: `rtl/space_guidance_top.v`)**: ハードウェア安全保護（ウォッチドッグ、E-STOP、独立パリティによる SEU 監視、全軸両極性クランプ）、アクチュエータ変調（PWM / 12ch パルス / RW 目標トルク出力）、決定論的センサ前処理（8ch 光学重心 DSP 等）、ハードウェアタイムスタンプ（`HW_TIMESTAMP`）、および生センサ I/F に責務を限定する。位置・速度・姿勢推定等の高次航法演算は RTL に置かない。
   - **PS サポートライブラリ (`sg_avionics`)**: 外部クレート依存ゼロの Rust コア（`rlib` + `cdylib` `libsg_avionics.so`）として実装し、`/dev/uio0` への直接 libc `open`/`mmap` による HAL 層と、RTL の生センサレジスタ＋`HW_TIMESTAMP` のみから位置・速度・姿勢・偏差を推定する航法推定層（Navigator / Estimator）を単一情報源（Single Source of Truth）として提供する。`pilot.py` からは Python 標準 `ctypes` ラッパー経由で利用し、将来の `pilot.rs` / `pilot.cpp` からは同一コアを直接リンク・参照可能とする。上級者向けに生レジスタ直読 API も公開する。
3. **公式審判とオラクルデータ（審判内部情報）の完全隔離 (Official Referee SSOT & Oracle Isolation)**:
   - スコアリング、チェックポイント通過判定、ミッション合否、公式グレード判定は、ボード外部の物理プラント内 `OfficialReferee` が唯一の真実（SSOT）として決定する。
   - 公式審判データ（`official_score`, `passed_gates`, `official_grade`, `last_event` 等）および Stage EX のデブリ衝突内部情報（`thruster_health`, `damaged_thruster_1/2`, `debris_spawn_*` 等）は **RTL レジスタ（`/dev/uio0`）から完全に除外** する。Stage EX の破損ノズル特定は、`pilot.py` が `RCS_PULSE_MASK` でテスト噴射し、`HW_TIMESTAMP` 同期のもと `IMU_GYRO_X/Y/Z` の物理応答差から自律同定（Online SysID）する。
   - これら外部観測情報は観測プレーン契約（`/tmp/fbb_scenario_telemetry.json` → Web ダッシュボード、およびランナー標準出力）のみへ配信する。
4. **初動トリガーによる準備時間と競技時間の完全分離 (Fair Engagement Timing)**:
   - AI モデルのロードや事前軌道計算等の「準備時間」は飛行時間およびタイムボーナス減点から除外する。
   - `OfficialReferee` の公式タイマーは、PS 側が `CR_CTRL[3]`（`MISSION_ENGAGE`）または最初の有効なアクチュエータ指令を RTL へ発行した瞬間（First Control Engagement）に自動開始する。
5. **Learner-Centric Purity in Autopilot (自律操縦スクリプトの制御ロジック純化)**:
   - `pilot.py` は純粋な誘導・航法・制御（GNC）ロジックおよび完了時の安全停止に専念する。公式スコアの最終サマリー出力は外部審判（物理プラント／ランナー）および Web ダッシュボードが担う。

---

## 2. システム 3 層構成とハードウェア MMIO 仕様 (`/dev/uio0`)

### 2.1 PS / PL / 外部物理プラントの接続トポロジー

```mermaid
flowchart LR
    subgraph ZYNQ["実機移行スコープ: Zynq SoC-FPGA ボード境界"]
        subgraph PS["1. PS (Linux CPU)"]
            PILOT["pilot.py / 将来 pilot.rs, pilot.cpp"]
            LIB["sg_avionics (依存ゼロ Rust rlib/cdylib + ctypes)<br/>・Navigator (生センサ + HW_TIMESTAMP から状態推定)<br/>・HAL (/dev/uio0 への直接 libc open/mmap)"]
            PILOT <--> LIB
        end

        subgraph PL["2. PL (FPGA RTL: Verilator vfpga_sim / 実機 Vivado)"]
            WRAP["vfpga_top.v (F-BB バス/ピン薄いアダプタ)"]
            IP["space_guidance_top.v (純粋 AXI4-Lite IP)<br/>・safety_interlock.v (WDT/E-STOP/SEU/クランプ)<br/>・rcs_thruster_pwm.v (256クロック PWM + 12ch)<br/>・line_sensor_filter.v (8ch 重心 DSP)"]
            WRAP <--> IP
        end

        LIB <==>|"/dev/uio0 (AXI4-Lite MMIO: 0x00〜0x9C + STEP_COMMIT 0xA0)<br/>※F-BBでは libfpgashim.so が透過横取り"| WRAP
    end

    subgraph WORLD["ボード外部 (実機では物理宇宙へ置換)"]
        PLANT["3. 物理エミュレータ & OfficialReferee<br/>(space_physics_plant)<br/>※/tmp/vfpga_reg には一切接続しない"]
        DASH["4. Web ダッシュボード<br/>(3D Orbit / Scorecard / C&W / Tracer)"]
        PLANT -->|"33Hz 観測 JSON<br/>/tmp/fbb_scenario_telemetry.json"| DASH
    end

    WRAP ==>|"FbbPlantBridge (/tmp/fbb_plant_io.sock)<br/>plant_pwm_o (256clk積算) + plant_out_bus"| PLANT
    PLANT ==>|"FbbPlantBridge (/tmp/fbb_plant_io.sock)<br/>plant_in_bus (センサ生値のみ)"| WRAP
```

### 2.2 ハードウェア MMIO レジスタマップ (`space_guidance_top.v` 40本: Base `0x43C0_0000`, 160B ＋ 仮想ロックステップ `STEP_COMMIT @ 0xA0`)

全 5 ステージ共通の統一航空宇宙アビオニクス AXI4-Lite IP として、32-bit 整列の固定小数点（Q16.16）および整数レジスタのみで構成する（`0x00`〜`0x2C` は既存基本 12 レジスタと後方互換）。

| オフセット | レジスタ名 | 属性 | 形式 | 仕様（実機 Zynq PL IP 契約） |
| :---: | :--- | :---: | :---: | :--- |
| `0x00` | `CR_CTRL` | RW | `uint32` | Bit 0: `ENABLE`, Bit 1: `MANUAL_ESTOP`, Bit 2: `FAULT_CLEAR`, Bit 3: `MISSION_ENGAGE` |
| `0x04` | `SR_STATUS` | RO | `uint32` | Bit 0: `ENABLED`, Bit 1: `ESTOP_TRIPPED`, Bit 2: `SEU_ALERT`, Bit 3: `WDG_TIMEOUT`, Bit 4: `SENSOR_SATURATED`（RTL で `!use_ext_sensor_edge_i && line_sensor_saturated \| ext_sensor_saturated_i` とし Stage 1 限定） |
| `0x08` | `SENSOR_RAW` | RO | `uint32` | 8ch×4-bit 光学 ADC / QPD / スキャナ SNR / Stage 5 は `0x00FFFF00u` マスクにより `[15:8]` (`gyro_mag`) のみ公開（`[7:0]` `thruster_health_mask` と `[31:24]` `is_detumbled` オラクルを遮断） |
| `0x0C` | `SENSOR_EDGE` | RO | `int32` / `uint32` | ハードウェア DSP 出力（Stage 1: `line_sensor_filter.v` Q16.16 重心、Stage 2: 光学マーク整数値、Stage 3: `(det_cnt << 24) \| (det_mask << 20) \| (joint_mask << 16) \| uint16(px * 100.0)`、Stage 4: QPD オフセット Q16.16。`Navigator` は Stage 2/3/5 で Q16.16 範囲ゲートをスキップ、Stage 4 は `[-50, 50]`） |
| `0x10` | `THRUST_CMD_X` | RW | `int32` (Q16.16) | 主推進 X 指令（`-1.0..+1.0`）→ `safety_interlock` → PWM |
| `0x14` | `THRUST_CMD_Y` | RW | `int32` (Q16.16) | 横移動 Y 指令（`-1.0..+1.0`） / Stage 3 正規化スキャナ角（`(angle_deg % 360) / 360.0`, `0.0..1.0`）→ `safety_interlock` |
| `0x18` | `THRUST_CMD_Z` | RW | `int32` (Q16.16) | 垂直 Z 推力指令（`-1.0..+1.0`）→ `safety_interlock` → PWM |
| `0x1C` | `TORQUE_CMD` | RW | `int32` (Q16.16) | Yaw RCS トルク指令（`-1.0..+1.0`） / Stage 3 正規化ビーム幅（`clamp(beam_width_deg / 90.0, 0, 1)`）→ `safety_interlock` |
| `0x20` | `SAFETY_LIMIT` | RW | `uint32` (Q16.16) | ハードウェア全軸クランプ上限（既定 `0x00010000` = `1.0`） |
| `0x24` | `WATCHDOG_KICK` | WO | `uint32` | ウォッチドッグリセット（書込ストローブ、F-BB 側 `: WO` 自動クリア対象） |
| `0x28` | `CHAOS_FAULT_INJ` | RW | `uint32` | Bit 0: `CHAOS_SEU_INJECT`（ハードウェア SEU 擬似トリップ） |
| `0x2C` | `WHEEL_TORQUE_CMD` | RW | `int32` (Q16.16) | リアクションホイール Z 軸 (Yaw) 目標トルク指令 |
| `0x30` | `TORQUE_CMD_X` | RW | `int32` (Q16.16) | Roll RCS トルク指令（`-1.0..+1.0`） |
| `0x34` | `TORQUE_CMD_Y` | RW | `int32` (Q16.16) | Pitch RCS トルク指令（`-1.0..+1.0`） |
| `0x38` | `WHEEL_TORQUE_X` | RW | `int32` (Q16.16) | リアクションホイール X 軸 (Roll) 目標トルク指令 |
| `0x3C` | `WHEEL_TORQUE_Y` | RW | `int32` (Q16.16) | リアクションホイール Y 軸 (Pitch) 目標トルク指令 |
| `0x40` | `RCS_PULSE_MASK` | RW | `uint32` | 12ch RCS 直接パルス噴射マスク（Bit `0..11`: T0〜T11、E-STOP 時は RTL で強制 `0` 遮断） |
| `0x44` | `ACTUATOR_MODE` | RW | `uint32` | アクチュエータ／FDIR 表示モード、Stage 3 電磁クランプラッチ制御 |
| `0x48` | `HW_TIMESTAMP_LO` | RO | `uint32` | ハードウェア単調増加マイクロ秒カウンタ（下位 32-bit、1 プラントステップ = `10,000 us`） |
| `0x4C` | `HW_TIMESTAMP_HI` | RO | `uint32` | ハードウェア単調増加マイクロ秒カウンタ（上位 32-bit） |
| `0x50`–`0x58` | `IMU_GYRO_X/Y/Z` | RO | `int32` (Q16.16) | 3 軸ジャイロ角速度 $\omega_x, \omega_y, \omega_z$ [rad/s] |
| `0x5C`–`0x64` | `IMU_ACCEL_X/Y/Z` | RO | `int32` (Q16.16) | 3 軸加速度計 $a_x, a_y, a_z$ [m/s²] |
| `0x68`–`0x70` | `STAR_ROLL/PITCH/YAW` | RO | `int32` (Q16.16) | スタートラッカー姿勢基準角 [rad] |
| `0x74`–`0x7C` | `RANGE_X/Y/Z` | RO | `int32` (Q16.16) | レーザー測距／エンコーダ／ビーコン位置計測値 [m] |
| `0x80`–`0x88` | `RW_TACH_X/Y/Z` | RO | `int32` (Q16.16) | 3 軸リアクションホイール・タコメータ [RPM] |
| `0x8C` | `TANK_FUEL_Q16` | RO | `uint32` (Q16.16) | 推進剤タンク残量ゲージ [0.0〜100.0 %] |
| `0x90` | `LOAD_CELL_Q16` | RO | `int32` (Q16.16) | 歪みゲージ／ロードセル（Stage 2 テザー張力 [N], Stage 3 レール遠心荷重 [N]） |
| `0x94` | `AUX_SENSOR_0` | RO | `int32` (Q16.16) | 補助光学センサ 0（Stage 2 横振動変位 [m], Stage 4 VBN 相対ロール角誤差 `roll - target_angle` [rad]） |
| `0x98` | `AUX_SENSOR_1` | RO | `int32` (Q16.16) | 補助光学センサ 1（Stage 4 VBN 相対角速度誤差 `omega_x - station_spin_rate` [rad/s], Stage 3 スキャナ SNR） |
| `0x9C` | `HW_CAP_INFO` | RO | `uint32` | ハードウェア識別・リビジョン（`[31:16]=0x5347 ('SG')`, `[15:8]=version`, `[7:0]=stage_profile`） |
| `0xA0` | `STEP_COMMIT` | WO | `uint32` | シミュレーション・ロックステップ同期ストローブ（ADR #005、`config.gtr` 定義＋ F-BB C++ `sim_main.cpp` 仮想インターセプト、`: WO` 自動クリア） |

### 2.3 アクチュエータ駆動とピンブリッジ割当 (`FbbPlantBridge`)
- **スラスタ系 (`plant_pwm_o[31:0]`)**:
  - `rcs_thruster_pwm.v` が出力する全スラスタ PWM（Bit `0..7`: 6-DoF X/Y/Z/Yaw、Bit `8..11`: Roll/Pitch、Bit `12..23`: Stage EX 12ch RCS）を、`vfpga_sim` が 1 ステップ 256 クロック連続駆動して High サイクル数（`0..256`）を積算し、物理プラントへ実推力として引き渡す。
- **電動アクチュエータ・保護状態 (`plant_out_bus[511:0]`)**:
  - `safety_interlock.v` のクランプおよび 1 クロック遮断を通過した 3 軸リアクションホイール目標トルク（`safe_wheel_torque_x/y/z`）、Stage 3 スキャナ指令、`ACTUATOR_MODE`、および実 RTL 保護フラグ（`estop_tripped`, `seu_alert`, `wdg_timeout`, `mission_engage`）を物理プラントへ渡す。
- **センサ入力 (`plant_in_bus[1023:0]`)**:
  - 物理プラントが算出したセンサ生値（`SENSOR_RAW`, ステージ別補助エッジ, 6 軸 IMU, スタートラッカー, 測距, 3 軸 RW タコメータ, 燃料, ロードセル, 補助センサ, タイムスタンプ）を RTL 入力ピンへ供給する。

---

## 3. 通信・可視化アーキテクチャ (Unified Telemetry Bus)

1. **観測プレーン WebSocket バス (`scenario:telemetry`)**:
   - 外部物理プラント（`space_physics_plant`）は、毎秒約 33 回（33Hz）観測プレーン契約ファイル `/tmp/fbb_scenario_telemetry.json` をアトミック出力し、F-BB コア（`dashboard/server.js`）がこれを中立トランスポートとして WebSocket `scenario:telemetry` イベント経由でブラウザへプッシュ配信する（プラグイン完全隔離原則の遵守）。
   - 個別ペインが通常時に HTTP GET（`/api/file?path=...`）を連打するポーリングは禁止とする（WebSocket 切断時のフォールバックのみ許容）。
2. **DPPA プラグインペイン群**:
   - `sg-orbit-viewer`: Three.js / Canvas による 3D ワイヤーフレーム宇宙空間・軌道・デブリ描画。ResizeObserver によるイベント駆動型リサイズ同期を採用し、3 ペイン連動タイムトラベル（Time-Travel Scrubbing）シークバーと同期して過去フレームの飛行軌跡・姿勢を巻き戻し検証可能。
   - `sg-chaos-fdir`: FDIR 縮退運用ステータス、公式スコアカード、カオス障害発生ログ、および実 RTL 由来の WDG / SEU / E-STOP 防護状態を表示。タイムトラベルシークと同期して過去ステップのスコア推移と障害状態を再現。
   - `sg-telemetry-gauge`: 計器盤、推進薬残量、3 軸リアクションホイール RPM、C&W アナンシエータ（警報灯）。タイムトラベルシークと同期して過去時点へ巻き戻し表示。
   - `sg-pilot-editor`: ブラウザ内自律航法スクリプトエディタ（`pilot.py` のリアルタイム編集・保存、AI Copilot、初期コード `pilot.default.py` へのワンクリック復元）。

---

## 4. アーキテクチャ決定の記録 (ADR)

- **2026-10-17: ADR #001 制御プレーン共有メモリ直結と観測プレーン抽象契約の二層分離** *(制御プレーンは ADR #004 により置換済、観測プレーン契約は継続)*
  - **Decision**:
    1. ~~制御プレーン: 496 バイト POSIX 共有メモリ構造体による Python/C++ 直結~~ → **ADR #004 により廃止し、`/dev/uio0` → Verilator RTL → `FbbPlantBridge` 構成へ移行**。
    2. **観測プレーン (Observability / UI Plane)**: F-BB コアのプラグイン完全隔離原則に準拠し、物理プラントから 33Hz で `/tmp/fbb_scenario_telemetry.json` をアトミック出力して WebSocket 経由でブラウザペインへ配信する契約は継続する。

- **2026-10-18: ADR #002 初動トリガー方式（First Action Timing Protocol）とパイロットコードの簡潔化**
  - **Decision**:
    1. 外部物理プラント内の `OfficialReferee` において、起動時からの無条件タイマースタートを廃止し、RTL 経由で最初の `MISSION_ENGAGE`（`CR_CTRL[3]`）または有効なアクチュエータ出力を受信した瞬間に公式タイマーを始動する「初動トリガー方式」を維持する。
    2. `pilot.py` 側から自前のタイム計測および冗長なスコア表示コードを一掃し、制御工学の本質に集中できる Learner-Centric Purity を維持する。

- **2026-11-06: ADR #003 Linux 標準 Device Tree (DTS) の完全維持と General Tree Registers (GTR) 仮想ハードウェア契約分離**
  - **Decision**:
    1. 全 5 ステージ（`01_asteroid_pipeline` 〜 `05_panic_control`）の `config.dts` から独自レジスタ定義（`registers = ...;`）を完全撤廃し、純粋な Linux 標準デバイスツリー仕様（`compatible`, `reg`）のみを維持する。
    2. シミュレーション用の仮想レジスタマップ契約を各ステージの `config.gtr` へ分離し、`/include/ "config.dts"` および `&vfpga_reg { registers = ...; };` によるノード参照結合形式とする。
  - **Rationale**:
    - 実機（AMD Zynq / Kria）への 100% 実機透過性を高め、初学者が本番の組み込み Linux カーネル開発で通用する正しい DTS 作法を体得できるようにするため。

- **2026-12-05: ADR #004 RTL 迂回禁止（No-Bypass）、PS/PL/外部物理の 3 層分離、および依存ゼロ Rust 航法サポートライブラリ (`sg_avionics`) の導入**
  - **Context**:
    従来の構成では `pilot.py` が共有メモリ経由で C++ 物理デーモン（`space_guidance_daemon`）へ直接接続しており、`rtl/space_guidance_top.v` が通常実行経路に関与せず、さらに `OfficialReferee` のスコアや Stage EX の `thruster_health` 等のオラクルデータが UIO 空間へ混入していた。これは Zynq SoC-FPGA ボードを模擬する F-BB の本質と実機移行性に反する。
  - **Decision**:
    1. **RTL 迂回の完全禁止と F-BB 標準 `vfpga_sim` 実行（F-BB ADR #018 連携）**:
       `pilot.py` は必ず `/dev/uio0` を通じて F-BB の `vfpga_sim` 上で動作する実 Verilator RTL（`rtl/space_guidance_top.v`）のレジスタを操作する。外部物理プラント（`space_physics_plant`）は `/tmp/vfpga_reg` を開かず、汎用 `FbbPlantBridge`（`/tmp/fbb_plant_io.sock`）経由で RTL の 256 クロック PWM 積算値および安全クランプ済み出力のみを受け取り、物理計算後のセンサ生値を RTL 入力ピンへ返す。
    2. **RTL 責務の厳格化とオラクルデータ・`thruster_health` の完全排除**:
       `space_guidance_top.v` は全 5 ステージ共通の統一 AXI4-Lite IP（`0x00`〜`0x9C`、固定小数点・整数のみ）とし、安全保護・PWM/12ch 変調・センサ前処理・`HW_TIMESTAMP`・生センサ I/F のみを担う。`OfficialReferee` および Stage EX の `thruster_health` は `/dev/uio0` から完全に排除し、Stage EX の破損ノズル特定は `HW_TIMESTAMP` 同期＋`IMU_GYRO` 応答による純正 Online SysID とする。
    3. **PS 側専用サポートライブラリ (`sg_avionics`) の依存ゼロ Rust (`rlib` + `cdylib`) 採用**:
       学習曲線の維持と将来の `pilot.rs` / `pilot.cpp`（さらには実機 Zynq / Cortex-R5）への展開を両立するため、外部クレート依存ゼロの Rust クレートとして HAL（直接 libc `open`/`mmap`）と航法推定器（Navigator: 生センサ＋`HW_TIMESTAMP` からの状態推定）を一元実装し、`pilot.py` からは Python 標準 `ctypes` ラッパーで利用する。
  - **Rationale**:
    - 学習者が「PS → `/dev/uio0` → PL (RTL) → 物理プラント」という本物の Zynq FPGA システムの因果律を体験でき、WDT・E-STOP・SEU・クランプ・PWM の実ハードウェア挙動をライブ検証可能にするため。
    - 外部依存ゼロの Rust `rlib` / `cdylib` と `ctypes` の組み合わせにより、ビルド複雑性と `LD_PRELOAD`（C-Shim）互換リスクを最小化しつつ、Python・Rust・C++ 間で航法アルゴリズムの Single Source of Truth を確立するため。

- **2026-12-13: ADR #005 F-BB ADR #019 汎用 `: WO` コミットストローブ (`STEP_COMMIT @ 0xA0`) による 100% 決定論的ステップ同期の採用**
  - **Context**:
    F-BB の `plant_bitflip` カオス障害注入（Fixed Seed）で耐障害性を検証する際、`vfpga_sim` の実時間タイマーと `pilot.py` のポーリング（`wait_sim_us`）が非同期動作することで、OS スケジューリングや Python GC の揺らぎにより同一シードでも結果が分岐する課題があった。
  - **Decision**:
    1. 全 5 ステージの `config.gtr` において、`config.dts`（純粋な Linux 標準 DTS）には一切手を入れず、未使用 8-bit AXI4-Lite 空間へ `"STEP_COMMIT @ 0xA0 : WO"` および `fbb,plant-sync-reg = "STEP_COMMIT";` を宣言する。
    2. `avionics_rs`（`REG_STEP_COMMIT = 0xA0` + Release メモリバリア付き `sg_commit_step()`）および `sg_avionics.py` において、`engage()` 完了時と `wait_sim_us()` の各ステップ待機境界（`HW_TIMESTAMP` 更新を確認してから次ステップ分を発行）で `STEP_COMMIT` を 1 回書き込む。
    3. 既存の `pilot.py` / `pilot.default.py` ユーザーコードは一切変更せず（Zero-Touch）、実機 Zynq ハードウェア上でも未使用 WO オフセットへの書込みは無害な no-op（および将来のアトミック反映ストローブ）として 100% 実機透過性を維持する。
  - **Rationale**:
    - 学習者の `pilot.py` を無修正のまま、ダッシュボード（1 倍速）およびヘッドレス CI（`FBB_PLANT_REALTIME=0`）の双方で同一シードによる 100% ビット一致の再現検証を実現するため。

- **2026-12-15: ADR #006 PS 航法層イノベーションゲーティングおよび全 5 ステージ FDIR 二重防護**
  - **Context**:
    F-BB の `plant_bitflip` カオス障害注入下において、`RANGE_X` 上位ビット反転（例：`+1024 m` 瞬間ワープ）、`TANK_FUEL_Q16` 符号ビット誤解釈（負数化）、`HW_TIMESTAMP` 未来跳躍、あるいは `LOAD_CELL` 単発スパイクにより、宇宙機がまだ初期位置付近にあっても「目標到達」や「破断・燃料枯渇」と誤判定して即停止する課題、および位置スパイクが `Navigator` の有限差分速度 `vel_est` を汚染する課題が確認された。
  - **Decision**:
    1. F-BB コア（`FbbPlantBridge`）および RTL（`space_guidance_top.v`）には一切手を加えず、実機 Zynq 移行時もそのまま機能する **PS 側二層防護（Defense-in-Depth）** を採用する。
    2. **Layer 1 (`avionics_rs` `Navigator` / `regs.rs`)**: 生レジスタ直読 API（`sg_read_raw`）は無加工で維持しつつ、`Navigator::update()` にて ①`stage_profile` 初回ラッチ、②`HW_TIMESTAMP` 単調性保護＋Lockstep 対応仮前進、③`TANK_FUEL_Q16` の符号なし `uq16_to_f64` デコードと範囲ゲート、④`RANGE_X/Y/Z` の物理範囲＋イノベーションゲート（単発スパイク時は外挿保持し `vel_est` 有限差分を汚染しない／2-step persistence 追従）、⑤姿勢（$\pm\pi$ ラップ考慮）・角速度・加速度・RW・ロードセルの物理包絡線＆2 サイクル持続判定を行う。また `SgNavState` の既存末尾パディング（`_pad`）のうち 1 バイトを `nav_glitch_detected` として公開し、ABI サイズ・既存オフセットを維持したまま棄却発生を可観測化する。
    3. **Layer 2 (Stage 1〜5 `pilot.default.py` / `pilot.py`)**: 到達判定・異常停止判定・フェーズ遷移の連続確認デバウンス（2〜3 サイクル）、Stage 1 の `hw.wait_sim_us()` 統一（ADR #005 準拠）、Stage 3 のスキャナ SNR 上限チェック、および Stage 5 の 12ch Online SysID 過大応答再計測を組み合わせる。
  - **Rationale**:
    - 物理包絡線内のセンサ外乱は制御ループへの負荷として残しつつ、非物理的な単発ビット反転スパイクによる偽完了・即死だけを除去し、実機透過な宇宙機 FDIR（Fault Detection, Isolation, and Recovery）の設計水準を満たすため。
