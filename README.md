# SpaceGuidance-FBB: 自律宇宙探査・軌道ガイダンス プラグイン
(Autonomous Space Guidance & Docking Challenge Plugin for FPGA-BoardlessBench)

🌐 [English (Google Translate)](https://translate.google.com/translate?sl=ja&tl=en&u=https://github.com/sirosiro/SpaceGuidance-FBB)

![Stage 1: 小惑星パイプライン巡回](assets/dashboard.gif)
*▲ Stage 1: 小惑星パイプライン巡回 (3D微小重力ライン追従 & 光センサ重心検出回路)*

![Stage EX: パニックコントロール (自律復旧)](assets/stage05_panic_control.gif)
*▲ Stage EX (最新リリース): パニックコントロール (デブリ直撃による3軸高速タンブリング・スラスタ破損からの完全自律復旧)*

---

## 1. プロジェクト概要 (Project Overview)

**SpaceGuidance-FBB** は、組み込み教育・制御競技の原点である「ライントレースロボット」の制御概念を、極限環境である **「宇宙探査・軌道誘導（Space Guidance）」** へと発展・応用した、FPGA-BoardlessBench (F-BB) 向けの完全独立型ゲームプラグインです。

> ### ☕ 作者からのメッセージ (Developer's Note)
> 
> 難しいことは抜きにして、まずはコーヒーを片手に動かしてみてほしいと思っています。「このパラメータを変えたら挙動が変わったな」とか、既存のサンプルをテキトーに変更して変化する挙動を楽しんでくれたら幸いです。
> 
> リアクションホイールやスラスターを一つだけ動かして機体がどんな挙動をするのかじっくり観察したり、メインスラスターを極限までふかして機体がどこまでスピードアップするのかみたり、極限までプログラム要素を削ぎ落として最小コードでどこまでステージをこなせるか挑戦してみたり（Stage 1 なんて得点を気にしないのであれば直進するだけでミッション達成できるんだから！）、残留するデブリに自らぶつかりに行って最低得点を狙うのだって楽しそうでしょ？
> 
> 楽しみ方は自由です。もちろん、本格的にゲームとしてやり込みたい人は、ここに書いてある技術情報を元にご自身の持てる工学知識をフル活用して高得点を狙うのも大いにありです！

従来の地上型ロボットが「車輪の機械的摩擦」と「目視リアルタイム操舵」に依存していたのに対し、本プラグインでは **「微小重力・完全無摩擦（Zero Friction）」の宇宙物理空間** を舞台とします。プレイヤーはゲームパッドでのアクション操作ではなく、**「FPGA RTL による高速ハードウェア安全回路・32ch PWM 制御」** と **「Python (`pilot.py`) ＋ゼロ依存 Rust 製アビオニクスライブラリ (`sg_avionics` / `/dev/uio0` 直接操作) による自律誘導アルゴリズム・FDIR（障害検知・隔離・回復）」** を設計・チューニングし、3Dサイバーワイヤーフレーム画面で宇宙探査機の自律航行を観戦・評価します。

---

## 2. 全5ステージ プログレッシブ・ロードマップ (Progressive Missions)

本プラグインは、基本となる「ハードウェア防護＋自律スラスタ制御」の共通アーキテクチャを土台としながら、物理次元と制御要素を段階的にステップアップできる **全5つのミッションステージ（基本4ステージ ＋ 最難関 Stage EX）** で構成されています。全5ステージとも物理エンジン・自律操縦スクリプト・公式審判システムが実装済みであり、即座にプレイ可能です。

```mermaid
graph LR
    Stage1["Stage 1: 小惑星パイプライン巡回<br/>(3D Bank-to-Translate + 微小重力)"] --> Stage2["Stage 2: 宇宙テザークライマー<br/>(1D 高速昇降 + ケーブル振動抑制)"]
    Stage2 --> Stage3["Stage 3: ISSトラスレール点検機<br/>(3D 軌道レール + 電磁ラッチ把持)"]
    Stage3 --> Stage4["Stage 4: 深宇宙光レーザードッキング<br/>(6-DoF 完全摩擦ゼロ + 十字光軸整定)"]
    Stage4 --> Stage5["Stage EX: パニックコントロール<br/>(3軸激突タンブル + 12基スラスタ欠損・自律復旧)"]
```

| ステージ | ミッション名 | 難易度 | 物理環境と主要課題 | ハードウェア (RTL) | ソフトウェア (PS: Python / Rust) | 専用ドキュメント |
| :--- | :--- | :---: | :--- | :--- | :--- | :---: |
| **Stage 1** | **小惑星パイプライン巡回**<br>(Asteroid Pipeline Inspector) | Level 1<br>(入門) | **3D微小重力・無摩擦 (3D Bank-to-Translate)**<br>小惑星表面50m 3D S字誘導レール | 光センサ重心演算回路<br>(`line_sensor_filter.v`)、<br>9+12ch 安全遮断・WDT | 3Dバンク・PDライン追従誘導、<br>リアクションホイール脱飽和、<br>9ゲート通過航法 | [詳細ガイド](scenario/01_asteroid_pipeline/README.md) |
| **Stage 2** | **宇宙テザークライマー**<br>(Orbital Tether Climber) | Level 2<br>(初中級) | **1D直線運動＋弾性弦振動**<br>軌道エレベータ超長大テザー | 共通安全インターロック & 32ch PWM<br>(`space_guidance_top.v`)、<br>`HW_TIMESTAMP` 時刻同期 | ケーブル断裂防止 S字加減速、<br>弾性振動抑制制御 | [詳細ガイド](scenario/02_tether_climber/README.md) |
| **Stage 3** | **ISSトラスレール点検機**<br>(ISS Truss Inspector) | Level 3<br>(中上級) | **3D立体曲面レール軌道**<br>急カーブ遠心力と反作用連成 | 共通40レジスタ RTL IP (`0x00`–`0x9C`)<br>＋仮想同期 `STEP_COMMIT @ 0xA0`、<br>3軸 IMU・張力センサ入力 | 3次元レール曲率適応速度計画、<br>4箇所点検スキャン・把持制御 | [詳細ガイド](scenario/03_iss_truss/README.md) |
| **Stage 4** | **深宇宙光レーザードッキング**<br>(Optical Laser Docking) | Level 4<br>(エキスパート) | **6-DoF 完全摩擦ゼロ**<br>初期360度ランダム方位、<br>遠心力自転ステーション同期 | QPD偏差出力・32ch 最小インパルス<br>PWM RCS (`rcs_thruster_pwm.v`)、<br>WDT・E-STOP 自動保護 | 360度正対＆自転同期 FSM、<br>6自由度 LOS 光軸進入整定 | [詳細ガイド](scenario/04_laser_docking/README.md) |
| **Stage EX**<br>*(最新)* | **パニックコントロール**<br>(Panic Control: Debris Recovery) | Level 5<br>(最難関 / Extra) | **3軸高速タンブリング＋12基スラスタ欠損**<br>スペースデブリ直撃、角速度140°/s、燃料自然漏洩 | 12ch RCS パルス遮断マスク、<br>3軸リアクションホイール安全クランプ、<br>10-bit 動的 SEU パリティ監視 | 3軸デタンブル制動、<br>IMU 角加速度応答による12基SysID、<br>非対称推力配分 & 3D脱出 | [詳細ガイド](scenario/05_panic_control/README.md) |

### 2.1 最新リリース：Stage EX「パニックコントロール」自律復旧シーケンス

最新追加された **Stage EX (Panic Control)** では、漂流スペースデブリの激しい直撃を受け、探査機が毎秒140度超（$|\vec{\omega}_0| \approx 2.5\text{ rad/s}$）の激しい3軸高速タンブリングに陥り、さらに搭載された12基のRCSスラスタのうち1〜2基が物理破損、燃料配管が損傷して微小リークが発生する極限状況からスタートします。

プレイヤーは手動介入なしに、自律スクリプト（`pilot.py`）のみで以下の **4大フェーズ** を完全自律で成し遂げなければなりません：

```mermaid
graph LR
    P0["<b>Phase 0: 衝突・検知</b><br/>(T = 0.6s デブリ直撃)<br/>高速スピン発生<br/>IMU 初期回転レート同定"]
    --> P1["<b>Phase 1: 3軸デタンブル</b><br/>(Rate Damping / T ≥ 1.5s判定)<br/>ホイール最大逆トルク<br/>角速度ノルム整定 (最大+3,000pt)"]
    --> P2["<b>Phase 2: SysID同定</b><br/>(Online SysID)<br/>12基パルス噴射<br/>IMU応答から破損ノズル特定"]
    --> P3["<b>Phase 3: 6-DoF脱出</b><br/>(Control Allocation)<br/>非対称推力最適配分<br/>安全ゲート突入 (+2,500pt)"]

    style P0 fill:#450a0a,stroke:#f87171,stroke-width:2px,color:#fff
    style P1 fill:#7c2d12,stroke:#fb923c,stroke-width:2px,color:#fff
    style P2 fill:#713f12,stroke:#facc15,stroke-width:2px,color:#fff
    style P3 fill:#14532d,stroke:#4ade80,stroke-width:2px,color:#fff
```

| フェーズ | 主要ミッション内容 | 制御アクチュエータ | 達成判定 / スコアボーナス |
| :--- | :--- | :--- | :--- |
| **Phase 0**<br>(T = 0.6s 衝突) | **衝突事態検知 & プロローグ**<br>・デブリ直撃による 3軸激突タンブル ($|\vec{\omega}| > 1.0\text{ rad/s}$、最大 $\approx 2.5\text{ rad/s}$)<br>・ノズル物理破損（1〜2基）＆燃料微小リーク発生 | なし（センサ同定期間） | IMU による衝撃検知 & 初期回転レート同定 |
| **Phase 1**<br>($T \ge 1.5\text{s}$ 以降) | **3軸緊急デタンブル (Rate Damping)**<br>・3軸リアクションホイール最大逆トルク制動（燃料消費ゼロ）<br>・健全 RCS スラスタによるレートダンピング逆噴射 | 3軸リアクションホイール<br>＋ 生存 RCS スラスタ | 全軸角速度ノルム $|\vec{\omega}| < 0.05\text{ rad/s}$ を 0.5s 保持<br>時間連動ボーナス $\max(0, (15.0 - t) \times 200)$ (最大 **+3,000 pts**) |
| **Phase 2** | **12ch オンライン同定 (Online SysID)**<br>・全12基のスラスタを順次微小パルス噴射（`RCS_PULSE_MASK`＋`HW_TIMESTAMP` 同期）<br>・MMIO に健全性正解値を持たない完全ブラインド環境で IMU 角加速度応答 $\Delta\omega$ から破損ノズルを特定 | 12基 RCS パルス噴射 | 破損ノズル自動隔離<br>健全スラスタ配列の確定 |
| **Phase 3** | **制御配分 & 6-DoF 安全圏脱出 (Control Allocation)**<br>・生存ノズルのみで不要トルク相殺しつつ $+X$ 前進推力を合成<br>・10個の浮遊デブリ群を回避しながら目標グリーンゲート突入 | 生存 RCS スラスタ統合配分<br>＋ リアクションホイール | 目標安全ゲート ($X \ge 35\text{m}$) 到達<br>脱出時中心軸精度ボーナス (最大 **+2,500 pts**) |

---

## 3. アーキテクチャと Sim-to-Real (Plant-in-the-Loop / Zynq・Kria 適合性)

### 技術スタック・責務分担アーキテクチャ全体図 (Full Technology Stack)

SpaceGuidance-FBB では、ベースプラットフォームである **FPGA-BoardlessBench (F-BB)** の基盤機能と、競技プラグインである **SpaceGuidance-FBB (SG-FBB)** の実装機能が明確に疎結合化されています。また、**PS（操縦・航法）⇄ PL（Verilator RTL / FPGA 実機）⇄ 外部物理プラント（宇宙力学＋公式審判）** の 3 層構造を採用し、`pilot.py` からハードウェアへのアクセス経路を `/dev/uio0`（RTL 実装 40 レジスタ `0x00`〜`0x9C` ＋ シミュレーション・ロックステップ用 `STEP_COMMIT @ 0xA0` の計 41 レジスタ契約）のみに厳格制限しています。

```mermaid
flowchart TB
    %% 凡例 (Legend)
    subgraph LEGEND["凡例 / 責務分担 (Responsibility Separation)"]
        direction LR
        LEG_FBB["[F-BB] ホスト基盤プラットフォーム<br/>(C-Shim・Verilator橋渡し・Webダッシュボード)"]:::fbb
        LEG_SG["[SG-FBB] 宇宙探査プラグイン<br/>(PSアビオニクス・PL Verilog IP・宇宙物理・3D表示)"]:::sg
    end

    subgraph PS["1. PS (Processing System): Python & Zero-Dep Rust"]
        PILOT["[SG-FBB] Autopilot Scripts (pilot.py)<br/>(PD誘導・S字加減速・12ch SysID・制御配分)"]:::sg
        PY_WRAP["[SG-FBB] Python ctypes ラッパー<br/>(ros2/nodes/sg_avionics.py: SgAvionics / SgNavState)"]:::sg
        RUST_LIB["[SG-FBB] ゼロ依存 Rust ライブラリ (avionics_rs)<br/>(libsg_avionics.so / 外部クレート依存ゼロ・デッドレコニング航法)"]:::sg
        PILOT --> PY_WRAP --> RUST_LIB
    end

    subgraph PL["2. PL (Programmable Logic): Verilator RTL / AMD Zynq FPGA"]
        UIO["[F-BB] Linux UIO / C-Shim (libfpgashim.c)<br/>(/dev/uio0 -> /tmp/vfpga_reg 透過MMIO)"]:::fbb
        TOP["[SG-FBB] AXI4-Lite Top IP & 状態ラッパー<br/>(scenario/*/vfpga_top.v + rtl/space_guidance_top.v)"]:::sg
        FILTER["[SG-FBB] 光学センサ重心フィルタ<br/>(rtl/line_sensor_filter.v)"]:::sg
        PWM["[SG-FBB] 32ch RCS PWM ジェネレータ<br/>(rtl/rcs_thruster_pwm.v)"]:::sg
        SAFETY["[SG-FBB] 9+12ch 安全遮断・SEU監視・WDT<br/>(rtl/safety_interlock.v)"]:::sg
        VSIM["[F-BB] vfpga_sim (Verilator サイクル精度シミュレータ)<br/>(FbbPlantBridge クライアント)"]:::fbb
        UIO <-->|"AXI4-Lite 40レジスタ (0x00〜0x9C) + STEP_COMMIT (0xA0)"| TOP
        TOP --> FILTER
        TOP --> PWM
        TOP --> SAFETY
        TOP <--> VSIM
    end

    subgraph PLANT["3. External World: Aerospace Physics & Referee (C++17)"]
        SOCK["[F-BB] FbbPlantBridge UNIXソケット<br/>(/tmp/fbb_plant_io.sock / FBP1 v1 / 256clk同期)"]:::fbb
        P_ENG["[SG-FBB] 宇宙物理プラント (space_physics_plant.cpp)<br/>(6-DoF剛体力学・弾性テザー・カオス衝突・PWM積算)"]:::sg
        REF["[SG-FBB] OfficialReferee 審判エンジン (SSOT)<br/>(include/official_referee.hpp / 改ざん不可)"]:::sg
        VSIM <-->|"PWMカウンタ値 / 生センサQ16.16"| SOCK <--> P_ENG
        P_ENG <--> REF
    end

    subgraph UI["4. Web Cockpit & Observability (ブラウザ・観戦系)"]
        TLM_JSON["[F-BB] 外部観測JSONテレメトリ契約<br/>(/tmp/fbb_scenario_telemetry.json)"]:::fbb
        DASH["[F-BB] Web Dashboard & WebSocket (:8080)<br/>(DPPA 動的ペインローダー / Waveform Tracer)"]:::fbb
        PANES["[SG-FBB] 4種専用ペイン (panes/)<br/>(Orbit Viewer / Telemetry & C&W / FDIR Scorecard / Pilot Editor)"]:::sg
        P_ENG -->|"状態・公式スコア・破損マトリクス出力"| TLM_JSON --> DASH --> PANES
    end

    RUST_LIB <==>|"/dev/uio0 経由のみ (バイパス完全禁止)"| UIO

    classDef fbb fill:#0f172a,stroke:#38bdf8,stroke-width:2px,color:#f8fafc;
    classDef sg fill:#2e1065,stroke:#c084fc,stroke-width:2px,color:#f8fafc;
```

本プラグインのハードウェア（PL 論理）およびソフトウェア（PS CPU）のフットプリントは、AMD Xilinx Zynq-7000 (Z-7010 / Zybo, Cora) や Kria KV260 実機において、**PS・PL ともに同一の `/dev/uio0` AXI4-Lite インターフェースのまま動作する高い Sim-to-Real 適合性**を備えています。

> ### 📐 上流基盤と実機展開（下流派生リポジトリ）の分離方針
>
> **SpaceGuidance-FBB（上流オリジナル）** は、特定の物理評価ボードを前提としない **「ボード非依存の拡張基盤・参照実装」** として設計されています。特定の評価ボード（Zybo Z7 / Cora Z7 / Kria KV260 等）向けの Vivado Block Design・`.xdc` ピン／クロック制約・Device Tree・実センサ／パワエレ回路ドライバを仮決めして本リポジトリへ混在させると、将来的な柔軟性と SoC 非依存性が損なわれます。
>
> そのため、実機 FPGA ボードへの実装・実機エビデンス取得（`/dev/uio*` 実機ログや ILA 波形採取等）が必要となった場合は、本リポジトリの [`rtl/`](./rtl/README.md) と [`avionics_rs/`](./avionics_rs) を基盤として **別の下流 GitHub リポジトリへ分離して拡張する** 設計方針を採っています。下流展開時の具体的な技術要件・RTL 点検項目は **[下流リポジトリ向け 実機 FPGA 展開リファレンスガイド](docs/DOWNSTREAM_HARDWARE_GUIDE.md)** を参照してください。

### 3.1 統合 Plant-in-the-Loop RTL 設計 (Unified PS / PL / Plant Separation)

SpaceGuidance-FBB の現行標準構成は、従来の独立 C++ デーモン（`/dev/shm` 経由）を置き換え、全 5 ステージが **F-BB Verilator RTL シミュレーション + 汎用 `FbbPlantBridge`（UNIX ソケット周期同期）** 上で一貫して実行されます：

1. **PS（Processing System: `pilot.py` ＋ `sg_avionics`）**:
   * **実装**: ゼロ依存 Rust クレート `avionics_rs`（`Cargo.toml` 依存パッケージ 0 件、`rlib` / `cdylib` 出力）＋ Python `ctypes` ラッパー `ros2/nodes/sg_avionics.py`（`SgAvionics` / `SgNavState`）。
   * **役割**: `/dev/uio0` の生レジスタ（IMU 角速度・加速度、スター トラッカー、レンジ、光学センサ ADC、推進剤残量、`HW_TIMESTAMP`）のみを読み取り、慣性航法・デッドレコニング推定 (`SgNavState`)、12ch SysID、PD/LOS 誘導を実行して指令値を AXI4-Lite レジスタへ書き込みます。`/dev/shm` や外部 JSON への直接アクセスは行いません。
   * **将来拡張**: Rust クレート本体 (`avionics_rs`) は Python (`cdylib`) だけでなくネイティブ Rust アプリ (`rlib`) からも同一 ABI で利用できます。
2. **PL（Programmable Logic: ピュア Verilog HDL IP コア）**:
   * **実装**: `rtl/space_guidance_top.v`, `rtl/line_sensor_filter.v`, `rtl/rcs_thruster_pwm.v`, `rtl/safety_interlock.v` および各ステージの `scenario/*/vfpga_top.v` / `rtl.f`（詳細仕様は [rtl/README.md](./rtl/README.md) 参照）。
   * **役割**:
     * **32ch 連続・最小インパルス PWM 出力**: カウンタ飽和判定により 255/256 のドロップアウトを排除し、最大指令時の 100% 連続出力（フルオン）を担保。
     * **9+12ch 安全インターロック & WDT**: 9 チャンネルの Q16.16 推力/トルククランプに加え、12ch `RCS_PULSE_MASK` も緊急停止・WDT・SEU 発生時にハードウェアで即時ゼロ遮断。
     * **10-bit 動的奇数パリティ SEU 監視**: CPU 書込み時のみ期待パリティを更新し、非同期レジスタビット反転を検知して自動緊急停止を発報。
     * **`: WO` ストローブ自動クリア & `reg_peek_data_o`**: `WATCHDOG_KICK` 書込みの自動クリア、および実機 ILA 連携可能な組み合わせ回路レジスタ参照ポートを備えます。
3. **External Physical Plant（`space_physics_plant`）**:
   * **実装**: `src/space_physics_plant.cpp`（6 自由度剛体力学・弾性テザー・3D トラス・カオス衝突）＋ `include/official_referee.hpp`（公式審判ロジック）。
   * **役割**: `vfpga_sim` から `FbbPlantBridge`（`/tmp/fbb_plant_io.sock`、`FBP1` v1 プロトコル）経由で 256 クロックごとの PWM パルス幅・安全指令を受け取って物理状態を積分し、生センサ値（Q16.16 変換・ADC 8bit 化・ハードウェア時刻）だけを RTL 入力ポートへ返します。

### 3.2 公式審判システムと厳格な情報隠蔽 (Official Referee & MMIO Blindness)

公平な競技性と自律アルゴリズムの真価（特に Stage EX の Online SysID）を担保するため、スコア計算・ゲート判定・破損ノズルの正解データは **`space_physics_plant` 内の `OfficialReferee` (`include/official_referee.hpp`)** のみが保持し、`/dev/uio0` の MMIO レジスタ空間からは意図的に完全排除されています。

```mermaid
flowchart LR
    subgraph PILOT_DOMAIN["PS ドメイン (pilot.py / sg_avionics)"]
        AUTOPILOT["自律誘導コード (pilot.py)<br/>- /dev/uio0 の生センサ・コマンドのみアクセス可<br/>- スコア・審判イベント・thruster_health 参照不可<br/>- Stage EX では IMU Δω 応答から破損ノズルを自力同定"]
    end

    subgraph PL_DOMAIN["PL ハードウェア防護 (space_guidance_top.v)"]
        RTL["Verilator RTL / Zynq PL<br/>- 9+12ch 安全遮断・WDT・SEU 検出<br/>- 32ch PWM / 生センサ Q16.16 入力<br/>- 40レジスタ (0x00〜0x9C) のみ公開"]
    end

    subgraph PLANT_DOMAIN["外部物理プラント & OfficialReferee (改ざん不可)"]
        PHYSICS["space_physics_plant.cpp<br/>- 決定論的カオス障害 (デブリ衝突・T1/T6等破損・リーク)<br/>- 6-DoF 物理積分 & PWM パルス駆動"]
        REFEREE["OfficialReferee (official_referee.hpp)<br/>- デタンブル/ゲート/接触ペナルティ/Grade S-C 判定<br/>- Web UI 専用テレメトリ出力"]
        PHYSICS <--> REFEREE
    end

    subgraph DASHBOARD["Web 3D コックピット (:8080)"]
        WEB["観戦・評価 UI (Dashboard)<br/>- 3D Orbit Viewer / Scorecard / 破損マトリクス"]
    end

    AUTOPILOT <==>|"/dev/uio0 (MMIO)"| RTL
    RTL <==>|"FbbPlantBridge (PWM / Raw Sensor)"| PHYSICS
    REFEREE -->|"Observability JSON (/tmp/fbb_scenario_telemetry.json)"| WEB
    PHYSICS -->|"機体状態・破損マトリクス (UI専用)"| WEB

    classDef pilot fill:#14532d,stroke:#4ade80,stroke-width:2px,color:#fff;
    classDef rtl fill:#1e1b4b,stroke:#818cf8,stroke-width:2px,color:#fff;
    classDef plant fill:#450a0a,stroke:#f87171,stroke-width:2px,color:#fff;
    classDef web fill:#0f172a,stroke:#38bdf8,stroke-width:2px,color:#fff;
    class PILOT_DOMAIN pilot;
    class PL_DOMAIN rtl;
    class PLANT_DOMAIN plant;
    class DASHBOARD web;
```

* **構造的改ざん防止**: パイロット側が公式スコアやゲート判定、さらには破損スラスタマスク (`thruster_health`) を「カンニング」する経路を MMIO ハードウェア境界で遮断しています。
* **UI 観測分離**: 観戦用の公式スコア・イベントログ・Stage EX のスラスタ健全性マトリクスは、`space_physics_plant` が `/tmp/fbb_scenario_telemetry.json` へ書き出し、Web ダッシュボードのみが可視化します。

### 3.3 統一 AXI4-Lite ハードウェア MMIO レジスタマップ (`0x00` 〜 `0xA0`: RTL 40レジスタ + 仮想ロックステップ 1)

全 5 ステージ共通で PL (`space_guidance_top.v`) が `/dev/uio0` 空間に公開する 32-bit 40 レジスタ（`0x00`〜`0x9C` / 160バイト）に加え、ADR #005 の厳密ステップ同期（`--plant-sync commit`）用仮想ストローブ `STEP_COMMIT @ 0xA0` を `config.gtr` および `avionics_rs` で定義しています（計 41 レジスタ契約、詳細ビット仕様は [rtl/README.md](./rtl/README.md) 参照）：

| オフセット | レジスタ名 | 属性 | 説明 |
| :--- | :--- | :---: | :--- |
| `0x00` | `CR_CTRL` | R/W | システム制御（Bit 0: Enable, Bit 1: E-STOP, Bit 2: Fault Clear パルス(自己クリア), Bit 3: Mission Engage） |
| `0x04` | `SR_STATUS` | R | ステータス（Bit 0: Active, Bit 1: E-STOP Interlock, Bit 2: SEU Alert, Bit 3: WDG_TIMEOUT, Bit 4: SENSOR_SATURATED ※Stage 1 または外部飽和入力時のみ） |
| `0x08` | `SENSOR_RAW` | R | センサ受光強度 ADC 生データ（Stage 1: 8ch 光学 / Stage 4: QPD / Stage 5: `gyro_mag[15:8]` のみ、`[7:0]` 健全性マスクと `[31:24]` `is_detumbled` オラクルは `0x00FFFF00u` で遮断） |
| `0x0C` | `SENSOR_EDGE` | R | Stage 1/4: 符号付き Q16.16 偏差 / Stage 2: 光学マーク整数値 / Stage 3: パック整数 `(det_cnt << 24) \| (det_mask << 20) \| (joint_mask << 16) \| uint16(px*100)` |
| `0x10` | `THRUST_CMD_X` | R/W | X軸（メイン推進 / 登坂）推力指令値（安全クランプ後の値をリードバック、Q16.16） |
| `0x14` | `THRUST_CMD_Y` | R/W | Y軸（ラテラル横移動）推力指令値（Q16.16） |
| `0x18` | `THRUST_CMD_Z` | R/W | Z軸（垂直）推力指令値（Q16.16） |
| `0x1C` | `TORQUE_CMD` | R/W | RCS Yaw 回転トルク指令値（Q16.16） |
| `0x20` | `SAFETY_LIMIT` | R/W | ハードウェア安全クランプ上限値（リセット初期値: `0x0001_0000` = 1.0 Q16.16） |
| `0x24` | `WATCHDOG_KICK` | WO | ウォッチドッグタイマ更新ストローブ（書込み時パルス生成、読出し時は常に `0`） |
| `0x28` | `CHAOS_FAULT_INJ` | R/W | カオス障害注入制御（Bit 0: SEU 保護パス反転テスト有効化 等） |
| `0x2C` | `WHEEL_TORQUE_CMD` | R/W | リアクションホイール Z軸（Yaw）トルク指令値（Q16.16） |
| `0x30` | `TORQUE_CMD_X` | R/W | 拡張 6-DoF: RCS ロールトルク指令値（Q16.16） |
| `0x34` | `TORQUE_CMD_Y` | R/W | 拡張 6-DoF: RCS ピッチトルク指令値（Q16.16） |
| `0x38` | `WHEEL_TORQUE_X` | R/W | 拡張 6-DoF: リアクションホイール X軸（ロール）トルク指令値（Q16.16） |
| `0x3C` | `WHEEL_TORQUE_Y` | R/W | 拡張 6-DoF: リアクションホイール Y軸（ピッチ）トルク指令値（Q16.16） |
| `0x40` | `RCS_PULSE_MASK` | R/W | Stage EX: 12基 RCS スラスタ直接パルス噴射マスク（Bit `[11:0]`、インターロック連動） |
| `0x44` | `ACTUATOR_MODE` | R/W | アクチュエータ動作モード（クローズドループ制御 / Inspection スキャンコマンド 等） |
| `0x48` | `HW_TIMESTAMP_LO` | R | ハードウェア時刻カウンタ下位 32bit（マイクロ秒） |
| `0x4C` | `HW_TIMESTAMP_HI` | R | ハードウェア時刻カウンタ上位 32bit（マイクロ秒） |
| `0x50`〜`0x58` | `IMU_GYRO_X/Y/Z` | R | 3軸ジャイロ角速度生データ ($\text{rad/s}$、Q16.16) |
| `0x5C`〜`0x64` | `IMU_ACCEL_X/Y/Z` | R | 3軸加速度計生データ ($\text{m/s}^2$、Q16.16) |
| `0x68`〜`0x70` | `STAR_ROLL/PITCH/YAW` | R | スタートラッカー姿勢角（Roll / Pitch / Yaw $\text{rad}$、Q16.16） |
| `0x74`〜`0x7C` | `RANGE_X/Y/Z` | R | レンジファインダ / 相対位置測定値（Q16.16） |
| `0x80`〜`0x88` | `RW_TACH_X/Y/Z` | R | 3軸リアクションホイール回転数タコメータ（RPM、Q16.16） |
| `0x8C` | `TANK_FUEL_Q16` | R | 推進剤タンク残量（% / kg 相当、Q16.16） |
| `0x90` | `LOAD_CELL_Q16` | R | ロードセル / ケーブル張力計測値（Q16.16） |
| `0x94`〜`0x98` | `AUX_SENSOR_0/1` | R | ステージ固有補助生センサ（ライン速度・曲率ヒント・ターゲット角速度等、Q16.16） |
| `0x9C` | `HW_CAP_INFO` | R | ハードウェア識別情報（`{16'h5347 ('SG'), 8'h02 (Rev 2), stage_profile_i}`） |
| `0xA0` | `STEP_COMMIT` | WO | 仮想シミュレーション・ロックステップ同期ストローブ（ADR #005、`config.gtr` 定義＋ F-BB C++ `sim_main.cpp` でインターセプト、`: WO` 自動クリア対象） |

### 3.4 サイクル同期・実行速度ベンチマーク実測値

`FbbPlantBridge`（256 クロック単位 UNIX ソケット同期）を用いた Verilator RTL ＋ Rust `sg_avionics` ＋ C++ 宇宙物理プラント協調シミュレーションの実測パフォーマンスは以下のとおりです（計測環境: Linux コンテナ環境、ビルド済み状態）：

| 計測対象 | 動作モード / 設定 | 実測結果 | 備考 |
| :--- | :--- | :---: | :--- |
| **統合回帰スイート全 8 項目** (`bash tests/run_tests.sh`) | `FBB_PLANT_REALTIME=0` (高速検証モード) | **46.78 秒** (`8 / 8 PASS`) | Rust `cargo test` ＋ Verilator 単体/Co-Sim 2種 ＋ 全 5 ステージ E2E（障害/クラッシュ検証含む）を完走 |
| **Stage EX 単体 E2E** (`fbb test ./scenario/05_panic_control`) | `FBB_PLANT_REALTIME=0` (256clk/step 同期) | **実時間 6.75 秒** (`RC=0`) | シミュレート時間 **61.15 秒**（`hw_timestamp_us = 61,150,000`、約 156 万 RTL クロック）を約 **9.1 倍速**で完走 |
| **Web ダッシュボード観戦時** (`fbb lab`) | `FBB_PLANT_REALTIME=1` (`step_us=10000`) | **100 Hz** 物理/RTL 同期<br>**約 33 Hz** UI テレメトリ配信 | 9 倍超の速度余裕があるため 1.0x 実時間維持の計算負荷は小さく、描画滑らかさは主に JSON/WebSocket 更新周期に依存 |

---

## 4. クイックスタート (Quick Start)

SpaceGuidance-FBB は、F-BB（FPGA-BoardlessBench）の公式プラグイン規格（PPA / DPPA v1.0）に準拠したハイブリッド拡張パッケージです。F-BB 統合 CLI（`fbb`）を用いてワンステップで導入・検証・起動できます。

### ① プラグインのインストール (Plugin Installation)
F-BB 環境のターミナルにて、以下の統合 CLI コマンドを実行してインストールします（自動的に F-BB ルートの `./plugins/SpaceGuidance-FBB`（実体: `~/.fbb/plugins/SpaceGuidance-FBB`）へ展開され、C++ 物理プラントバイナリ（`bin/space_physics_plant`）が自動コンパイルされます）：

> **動作環境前提**: F-BB 本体の C-Shim（`linux/i2c-dev.h` 等）および本プラグインの実行は **Linux / Docker（Dev Container）環境**を前提としています（macOS ホスト上でのネイティブビルドには対応していません）。

```bash
# GitHub からワンショット導入（推奨）
fbb plugin install https://github.com/sirosiro/SpaceGuidance-FBB
```

導入後、プラグインの登録状況と仕様の健全性を確認します：
```bash
# 登録済みプラグイン一覧の確認（Hybrid: SpaceGuidance-FBB として検出）
fbb plugin list

# PPA / DPPA プラグイン仕様の整合性検証 (100% VALID チェック)
fbb plugin validate ./plugins/SpaceGuidance-FBB
```

### ② F-BB 統合ラボ環境での実行 (Web ダッシュボード・3D 観戦モード)
F-BB ルートディレクトリから、Verilator RTL シミュレータ、C-Shim、および Web ダッシュボードと全連動させて実行します。

```bash
# Stage 1: 小惑星パイプライン巡回の起動
fbb lab ./plugins/SpaceGuidance-FBB/scenario/01_asteroid_pipeline

# Stage 2: 宇宙テザークライマーの起動
fbb lab ./plugins/SpaceGuidance-FBB/scenario/02_tether_climber

# Stage 3: ISS トラスレール点検機の起動
fbb lab ./plugins/SpaceGuidance-FBB/scenario/03_iss_truss

# Stage 4: 深宇宙光レーザードッキングの起動
fbb lab ./plugins/SpaceGuidance-FBB/scenario/04_laser_docking

# Stage EX: パニックコントロール（最新最難関・デブリ衝突自律復旧）の起動
fbb lab ./plugins/SpaceGuidance-FBB/scenario/05_panic_control
```

> **ローカル開発環境（`fbb plugin link /workspaces/SpaceGuidance-FBB` を使用している場合）**:
> `fbb` CLI がエイリアスを自動解決するため、上記の `fbb lab ./plugins/SpaceGuidance-FBB/scenario/...` コマンドがそのまま動作します（直接スクリプトを呼ぶ場合は `./start_lab.sh ./plugins/fbb-plugin-space-guidance/scenario/05_panic_control` でも起動できます）。

* **Web ダッシュボード**: ブラウザで [http://localhost:8080](http://localhost:8080) を開くと、以下の分割画面が自動ロードされます：
  * **SG 3D Cyber Orbit Viewer**: 立体ワイヤーフレーム飛行ビュー（CHASE/FRONT/HERO/PATROL/TRACK/CINEMA 視点切替）。F-BB の波形シーク（Time-Travel Co-Debugging）と完全連動し、過去フレームの機体姿勢・位置・スラスタ噴射状態を瞬時に巻き戻し同期表示可能。
  * **SG Chaos FDIR & Scorecard**: 探査機の自律障害復旧状態、公式競技採点（`OfficialReferee` SSOT）、横偏差ゲージ、および Stage EX 破損スラスタ健全性マトリクスをリアルタイム表示（※ MMIO ではなく外部物理プラントの観測 JSON から取得するため、PS 操縦コードは直接参照できません）。
    > 👉 **詳細仕様・SVG画面図解**: [panes/README.md#1-sg-chaos-fdir--scorecard](panes/README.md#1-sg-chaos-fdir--scorecard)
  * **SG Telemetry & C&W**: NASA 宇宙機規格の 3 色マスター警報盤（Caution & Warning）、推進剤デルタV燃料計、リアクションホイール飽和監視、光学センサ太陽グレア発光、および 2×2 姿勢・速度計器。
    > 👉 **詳細仕様・SVG画面図解**: [panes/README.md#2-sg-telemetry--cw](panes/README.md#2-sg-telemetry--cw)
  * **SG Pilot Code Editor**: 外部エディタ不要でブラウザ上から `pilot.py` を直接チューニング・保存（`Ctrl+S`）できるゼロ依存の軽量 Python エディタ。TUNE ZONE クイックジャンプ、アイコン起動式 Find & Replace、および初期コードへの一括復元（`[↩ Revert Original]`）機能を搭載。
    > 👉 **詳細仕様・操作方法**: [panes/README.md#4-sg-pilot-code-editor-ブラウザ内自律航法スクリプトエディタ](panes/README.md#4-sg-pilot-code-editor-ブラウザ内自律航法スクリプトエディタ)
  * **Registers & Tracer**: 全レジスタのリアルタイム 16 進数監視およびオシロスコープ波形プロット（Time-Travel シーク対応）。
  * **UART: uart0**: 探査機がシリアル出力する航法テレメトリログ。

> 💡 **各専用ペインの UI 仕様・グラフィック図解・インジケータ解説**:  
> [panes/README.md](panes/README.md) にて SVG ビジュアル付きで詳しく解説されています。

### ③ CLI 自動テスト・回帰検証実行 (RTL Plant-in-the-Loop)
Web ダッシュボードを介さず、F-BB の `fbb test` およびマスター回帰スイートで全ステージ（Verilator RTL + Rust `sg_avionics` + C++ 宇宙物理プラント）を一括実行・検証する場合：

```bash
# F-BB ルートから単体ステージの RTL Plant-in-the-Loop テストを実行
fbb test ./plugins/SpaceGuidance-FBB/scenario/01_asteroid_pipeline
fbb test ./plugins/SpaceGuidance-FBB/scenario/05_panic_control

# SpaceGuidance-FBB の統合自動テストスイートを実行 (Rust単体 + Verilator RTL + 全5ステージ計8項目)
cd /workspaces/SpaceGuidance-FBB
bash tests/run_tests.sh
```

---

## 5. ディレクトリ構成 (Structure)

```text
SpaceGuidance-FBB/
├── fbb-plugin.json                  # PPA/DPPA ハイブリッドプラグインマニフェスト
├── CMakeLists.txt                   # C++ ビルド定義 (space_physics_plant)
├── README.md                        # ポータル: プロジェクト総合ガイド（本ドキュメント）
├── docs/                            # 設計・拡張リファレンス資料
│   ├── [DOWNSTREAM_HARDWARE_GUIDE.md](./docs/DOWNSTREAM_HARDWARE_GUIDE.md) # 下流実機リポジトリ向け FPGA 展開ガイド
│   └── history/                     # ADR #004 統合以前の歴史的構想アーカイブ (3件)
├── [rtl/](./rtl/README.md)                     # Verilog HDL ハードウェア回路（詳細仕様・40レジスタマップ）
│   ├── space_guidance_top.v         # 統合 AXI4-Lite IP コアトップ (0x00〜0x9C)
│   ├── line_sensor_filter.v         # Stage 1: 8ch 光学センサ重心検出回路
│   ├── rcs_thruster_pwm.v           # 32ch RCS パルス幅変調ジェネレータ
│   └── safety_interlock.v           # 9+12ch 安全遮断・WDT・10-bit SEU パリティ監視
├── avionics_rs/                     # ゼロ依存 Rust PS アビオニクスライブラリ (rlib / cdylib)
│   ├── Cargo.toml                   # 外部依存パッケージ 0 件
│   └── src/
│       ├── lib.rs                   # エントリ・モジュール公開
│       ├── regs.rs                  # 41レジスタ MMIO オフセット・定数定義 (0x00〜0xA0)
│       ├── hal.rs                   # /dev/uio0 直接 MMIO 生レジスタアクセス
│       ├── navigator.rs             # 慣性航法推定・SgNavState 構築
│       └── ffi.rs                   # Python 等向け C ABI エクスポート
├── [ros2/](./ros2/README.md)                    # Python PS サポートライブラリ（HAL ＆ ROS 2 連携ブリッジ）
│   └── nodes/
│       └── sg_avionics.py           # libsg_avionics.so ctypes ラッパー (SgAvionics / SgNavState)
├── include/
│   ├── space_physics.hpp            # 6-DoF 物理エンジンヘッダ
│   └── official_referee.hpp         # 公式審判ロジック (OfficialReferee SSOT)
├── src/                             # C++ 物理プラントシミュレータ
│   ├── space_physics.cpp            # 剛体力学・弾性テザー・レール・6-DoF 力学エンジン
│   └── space_physics_plant.cpp      # 外部プラントプロセス (FbbPlantBridge / Telemetry JSON 配信)
├── scripts/
│   └── run_stage.sh                 # 全5ステージ共通 RTL Plant-in-the-Loop 起動ランナー
├── scenario/                        # ステージ別独立シナリオ (config.gtr / config.dts / main.c / CMakeLists.txt / fbb_layout.json / vfpga_top.v / rtl.f / pilot.py / pilot.default.py / panes/ / run.sh / README.md 等)
│   ├── 01_asteroid_pipeline/        # 【Stage 1】小惑星回廊シナリオ
│   ├── 02_tether_climber/           # 【Stage 2】宇宙テザークライマー
│   ├── 03_iss_truss/                # 【Stage 3】ISS トラス点検機
│   ├── 04_laser_docking/            # 【Stage 4】深宇宙レーザードッキング
│   └── 05_panic_control/            # 【Stage EX】パニックコントロール・自律復旧
├── tests/                           # 統合自動検証スイート (Rust + Verilator RTL + 全5ステージ Co-Sim)
│   ├── run_tests.sh                 # マスターテストランナー (8/8 PASS)
│   ├── test_rtl_top.cpp             # Verilator RTL 単体検証
│   ├── test_physics_sim.cpp         # RTL + 物理クローズドループ Co-Sim 検証
│   ├── test_stage1_run.py           # Stage 1 自動合否テスト
│   ├── test_stage2_run.py           # Stage 2 自動合否テスト
│   ├── test_stage3_run.py           # Stage 3 自動合否テスト
│   ├── test_stage4_run.py           # Stage 4 自動合否テスト
│   └── test_panic_control.py        # Stage EX (Panic Control) 自動合否テスト
└── panes/                           # DPPA Web ダッシュボード動的ペイン
    ├── sg-orbit-viewer/             # 3D サイバー・ワイヤーフレーム描画
    ├── sg-telemetry-gauge/          # テレメトリ＆C&W レッドアラート
    ├── sg-chaos-fdir/               # 公式審判スコアカード＆カオス FDIR コンソール
    └── sg-pilot-editor/             # 軽量 Python スクリプトエディタ (pilot.py)
```

> **実行環境・関連プラグイン**:
> - 本プラグインおよび F-BB 本体の実行には **Linux / Docker（Dev Container）環境**が必要です。
> - 関連公式プラグイン: [RetroCoreTracer-FBB](https://github.com/sirosiro/RetroCoreTracer-FBB)（Z80 CPU 実行トレース）／ [GridAligner-FBB](https://github.com/sirosiro/GridAligner-FBB)（AXI DMA / AXI4-Stream レンズ歪み補正・画像フィルタ）

---

## 6. ライセンス (License)

本プロジェクトは **MIT License** の下で公開されています。商用・非商用問わず、誰でも自由に改変・再配布・利用することが可能です。
