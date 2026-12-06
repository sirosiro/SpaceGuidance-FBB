# 下流リポジトリ向け 実機 FPGA 展開リファレンスガイド
*(Downstream Hardware Integration & Deployment Reference for SpaceGuidance-FBB)*

本ドキュメントは、**SpaceGuidance-FBB (SG-FBB)** および **FPGA-BoardlessBench (F-BB)** を基盤として、将来的に特定の評価ボード（AMD Xilinx Zynq-7000 / Kria KV260 等）や実機ミッション向けの下流リポジトリを派生・構築する際の設計指針および技術チェックリストをまとめた参考資料です。

---

## 1. 上流・下流リポジトリの責務分離原則

F-BB および SG-FBB の上流（オリジナル）リポジトリは、**特定ベンダー・特定ボードに依存しない汎用基盤および参照実装**を維持します。特定の物理評価ボード向けの制約ファイル（`.xdc`）、Vivado プロジェクト（Block Design / Tcl）、OS イメージ設定（PetaLinux / Ubuntu Device Tree）、実センサ／実アクチュエータドライバ等は上流へ直接組み込まず、対象ボードと要求仕様が確定した段階で**別の下流 GitHub リポジトリへ分離して拡張する**方針を採ります。

```text
[上流リポジトリ (ボード非依存・拡張基盤)]
  ├── FPGA-BoardlessBench (F-BB): C-Shim / Verilator 協調基盤 / FbbPlantBridge / DPPA
  └── SpaceGuidance-FBB (SG-FBB):
        ├── rtl/         : ベンダー非依存 AXI4-Lite IP (space_guidance_top.v ほか)
        └── avionics_rs/ : 外部依存ゼロ Rust HAL・航法推定クレート (rlib / cdylib)
               │
               ▼ (サブモジュール・参照・フォーク等により下流派生)
[下流リポジトリ (特定ボード・実機ターゲット固有)]
  ├── vivado/      : ターゲット別 Block Design Tcl / .xdc ピン・クロック制約 / System ILA
  ├── hdl_adaptor/ : 実 SPI・I2C・XADC センサ IF / BLDC FOC / 実機テストパターン供給回路
  ├── os_dts/      : PetaLinux・Ubuntu Device Tree (uio_pdrv_genirq / 割込配線)
  └── flight_app/  : 実機向け pilot.py または avionics_rs (rlib) 直結 Rust アプリ
```

---

## 2. シミュレーション用ラッパーと実機 IP コアの境界

下流で FPGA 論理合成を行う際は、使用するトップ階層モジュールに注意してください。

* **使用禁止（F-BB シミュレーション専用）**: `scenario/*/vfpga_top.v`
  * F-BB の `vfpga_sim` と接続するためのバス変換（`addr`, `w_data`, `w_en`, `r_data`）および `FbbPlantBridge` 広幅ポート（`plant_pwm_o`, `plant_out_bus`, `plant_in_bus`）を露出するシミュレーション専用アダプタです。
* **下流での論理合成対象（ピュア AXI4-Lite IP）**: [`rtl/space_guidance_top.v`](../rtl/space_guidance_top.v)
  * 以下の 4 ファイルを Vivado IP としてパッケージ化、または RTL モジュールとして Block Design 上に配置します：
    * [`rtl/space_guidance_top.v`](../rtl/space_guidance_top.v)
    * [`rtl/line_sensor_filter.v`](../rtl/line_sensor_filter.v)
    * [`rtl/rcs_thruster_pwm.v`](../rtl/rcs_thruster_pwm.v)
    * [`rtl/safety_interlock.v`](../rtl/safety_interlock.v)

---

## 3. 実機展開前に RTL 側で対処・確認すべき事項

現行の [`rtl/space_guidance_top.v`](../rtl/space_guidance_top.v) は AMBA AXI4-Lite の非同時到着ハンドシェイクを上流で標準サポートし、Verilator Co-Simulation において全回帰テストを通過しています。実機 Zynq / Kria の AXI Interconnect および実クロック環境へ投入する際は、下流リポジトリにて以下の 2 点を確認・調整してください。

### 3.1 AXI4-Lite Write チャネルの非同時到着対応（上流 IP にて実装・検証済み）

* **上流実装済み仕様**:
  [`rtl/space_guidance_top.v`](../rtl/space_guidance_top.v) では、`AW` チャネル（`aw_latched` / `awaddr_latched`）と `W` チャネル（`w_latched` / `wdata_latched`）を独立してラッチし、両者が揃った時点でレジスタ書き込みおよび `BVALID` 応答を発行するステートマシンを実装済みです。`AW` と `W` の同時到着・`AW` 先行・`W` 先行のいずれにも対応し、`tests/test_rtl_top.cpp` で検証されています。
* **下流での推奨確認**:
  ターゲット環境の AXI SmartConnect / AXI Interconnect（`s_axi_bready` / `s_axi_rready` のバックプレッシャや連続バーストを含む）へ接続する際は、Vivado AXI VIP（Verification IP）によるプロトコルチェッカで整合性を最終確認してください。

### 3.2 実クロック基準でのウォッチドッグ周期設定 (`WATCHDOG_TIMEOUT_CYCLES`)

* **現状の挙動**:
  `WATCHDOG_TIMEOUT_CYCLES` のデフォルト値は `32'd1000000`（`s_axi_aclk = 100 MHz` 前提で **実時間 10 ms**）に設定されています。実機 100 MHz クロック上で Linux ユーザー空間の Python ループ（例: 50 Hz = 20 ms 周期）をそのまま動かすと、制御周期や OS スケジューリングのジッターにより `WDG_TIMEOUT` が発動します。
* **インスタンス化時の推奨値テーブル**:

| 実行環境 / ターゲット構成 | 想定 `s_axi_aclk` | 推奨 `WATCHDOG_TIMEOUT_CYCLES` | 実時間タイムアウト目安 | 選定理由と運用方針 |
| :--- | :---: | :---: | :---: | :--- |
| **F-BB シミュレーション** (`scenario/*/vfpga_top.v`) | 256 clk / 10ms ステップ | `32'd50000` | 約 1.95 秒<br>(`50000 / 256 × 10ms`) | 非リアルタイムや Python 制御テストでも余裕を持って安全動作し、意図的な Kick 停止で即 WDT 検証が可能 |
| **実機 100 MHz + Linux Python 制御** (`pilot.py` + `ctypes`) | 100 MHz | `32'd10000000` 〜 `32'd20000000` | 100 ms 〜 200 ms | 50 Hz (20 ms) 制御ループ＋非リアルタイム OS のスケジューリングジッターを吸収する安全マージン |
| **実機 100 MHz + Cortex-R5 / Rust RT スレッド** (`avionics_rs` `rlib`) | 100 MHz | `32'd1000000` (既定) 〜 `32'd2000000` | 10 ms 〜 20 ms | 決定論的リアルタイム実行系から 1〜5 ms 周期で `WATCHDOG_KICK` (`0x24`) を更新できるため高感度監視が可能 |

---

## 4. Vivado 統合・制約（`.xdc`）・外部 I/O 配線チェックリスト

実機ボード向けの Vivado プロジェクトでは以下を構築します（実機アクチュエータ／外部センサ境界の詳細は [`rtl/README.md`](../rtl/README.md#5-実機実宇宙機展開における責務境界とオミット簡略化事項) も参照）：

1. **PS ⇄ AXI4-Lite 配線**:
   * Zynq PS（`M_AXI_GP0` 等）→ AXI SmartConnect / Interconnect → `space_guidance_top`
   * アドレス割当例: ベースアドレス `0x43C0_0000`、アドレス範囲 `4 KB`（`avionics_rs/src/regs.rs` の `UIO_MAP_SIZE = 4096` と整合）。
2. **Vivado System ILA 接続（実機波形観測）**:
   * 組み合わせ参照ポート `reg_peek_addr_i[7:0]` / `reg_peek_data_o[31:0]`、および安全出力 `thruster_pwm_o[31:0]`, `estop_interlock_o`, `seu_alert_o`, `wdg_timeout_o`, `irq_o` を System ILA IP に接続し、WDT 遮断・SEU 検知・クランプ動作のハードウェア波形を採取可能にする。
3. **外部センサ入力ポート群への信号供給**:
   * `raw_sensor_adc_i`, `ext_sensor_edge_i`, `hw_timestamp_lo/hi_i`, `imu_gyro_*_i`, `imu_accel_*_i`, `star_*_i`, `range_*_i`, `rw_tach_*_i`, `tank_fuel_q16_i`, `load_cell_q16_i`, `aux_sensor_0/1_i`, `stage_profile_i` はパラレル入力として露出しています。
   * 実センサを接続する場合は SPI / I2C / XADC ブリッジ IP を外付けし、単体安全検証ベンチとする場合は PL 側パターンジェネレータまたは PS/AXI 経由のテストフィーダ IP を接続します。
4. **ボード固有制約（`.xdc`）および電気的保護**:
   * 使用ボードに応じたクロックピン・リセット極性・Pmod / GPIO ピン配置・I/O 電圧規格（例: `LVCMOS33`）を `.xdc` に定義する。
   * 実推進弁やモータを駆動する場合は、MOSFET ゲートドライバ＋フライバックダイオード等のパワエレ基板、およびリアクションホイール用 BLDC 三相 FOC IP・エンコーダ入力（QEI）を外部に配置する。

---

## 5. PS（Linux / `/dev/uio0`）統合と実行モード選定

1. **Device Tree（UIO）の設定**:
   * [`avionics_rs/src/hal.rs`](../avionics_rs/src/hal.rs#L78-L99) は `/dev/uio0` を `O_RDWR` で開き、`4096` バイトを `mmap` します。
   * PetaLinux / Ubuntu 側 Device Tree では `compatible = "generic-uio"`、`reg = <0x43C00000 0x1000>`、必要に応じて `interrupts` を設定し、カーネル引数（`bootargs`）へ `uio_pdrv_genirq.of_id=generic-uio` を付与してください。
   * 他デバイスにより UIO 番号が `/dev/uio0` 以外へずれる可能性がある実機では、`/sys/class/uio/uio*/name` からの自動探索、または起動引数によるデバイスパス指定を追加すると堅牢です。
2. **実機検証モードの選択**:
   * **パターン A（PL 安全回路単体＋ILA 検証）**: 実機ボード単体で `HW_CAP_INFO` (`0x9C`) 読出し、`SAFETY_LIMIT` クランプ、`WATCHDOG_KICK` 停止後の `WDG_TIMEOUT` 遮断、`CHAOS_FAULT_INJ` による SEU 停止を実測・波形採取する。
   * **パターン B（HIL: Hardware-in-the-Loop）**: 実機 Zynq ボードをアクチュエータ安全・PWM 実行ノードとし、PC 側の宇宙物理エンジンと Ethernet / UDP / UART 経由で閉ループ接続する。
   * **パターン C（フライト実装向け Rust 直結）**: Python (`ctypes`) を外し、[`avionics_rs`](../avionics_rs) クレート（`rlib`）をリンクしたネイティブ `pilot.rs` バイナリを Zynq PS（または Cortex-R5）上で直接実行する。

---

## 6. 実機実績として提示する推奨エビデンス一式

下流リポジトリにて実機デプロイを実施した際は、以下の 3 点を揃えることで、設計上の Sim-to-Real 適合性を客観的に実証できます：

1. **Vivado 論理合成・インプリメンテーションレポート**: `LUT` / `FF` / `DSP` 使用率、および目標クロック（例: 100 MHz）における Worst Negative Slack (`WNS >= 0 ns`)。
2. **実機 Linux コンソール実行ログ**: 実機上の `/dev/uio*` から `HW_CAP_INFO` (`0x534702xx`) を読み出し、`pilot.py` またはネイティブ Rust バイナリが動作したログ。
3. **Vivado System ILA 波形キャプチャ**: `WATCHDOG_KICK` 停止や `E-STOP` 時に `thruster_pwm_o` および `reg_peek_data_o` が 1 クロックでゼロ遮断・フェイルセーフ遷移する実機波形スクリーンショット。
