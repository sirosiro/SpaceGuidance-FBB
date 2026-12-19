# Stage 2: 宇宙テザークライマー (Orbital Tether Climber)

**難易度: Level 2 (初中級) | 物理空間: 1D直線運動 ＋ 弦の弾性波・連成共振力学**

---

## 1. ミッション概要 (Mission Overview)

静止軌道ステーション（GEO: 標高100m）と小惑星採掘基地を結ぶ超長大カーボンナノチューブ・テザーケーブルを昇降機（Climber）が超高速で自律昇降するミッションです。

テザーケーブルは長大かつ軽量であるため、「弾性を持つ弦（String）」として振る舞います。昇降機の加速・減速時の急激な推力変化（Jerk: 加速度の微分）はテザーに縦波・横波の衝撃波として伝播し、昇降機の駆動周波数がケーブルの固有振動数（$f_0 \approx 5.0\text{ Hz}$）に一致すると **激しい共振現象** を引き起こします。

共振振幅が限界を超え、ケーブル張力が破断閾値（$15,000\text{ N}$）を超過すると **ケーブル断裂事故（即時ゲームオーバー・失格）** に至ります。プレイヤーは **「S字加減速ジャーク制限」と「逆位相アクティブ制振ダンピング」** を設計・チューニングし、ケーブル破断を回避しながら最短タイムでGEO静止軌道プラットフォームへドッキングしなければなりません。

---

## 2. 機体・テザー仕様 & 物理連成モデル (Hardware Specs & Coupled Physics)

本シナリオの物理エンジンは、100Hz（$\Delta t = 0.01\text{s}$）周期で昇降機の運動方程式とテザー弦振動方程式を連成数値積分しています。

### (1) クライマー機体 & テザー物理諸元
* **軌道貨物列車（トレイン）総質量 ($M$)**: $1,200.0\text{ kg}$（クライマー自重 $100.0\text{ kg}$ ＋ 牽引式軌道貨物コンテナ $1,100.0\text{ kg}$）
* **テザー全長 ($L$)**: $100.0\text{ m}$（超高強度カーボンナノチューブ連続繊維）
* **臨界共振周波数 ($f_0$)**: $5.0\text{ Hz}$（$\omega_0 = 2\pi f_0 \approx 31.416\text{ rad/s}$）
* **真空空間減衰比 ($\zeta$)**: $0.03$（大気摩擦のない深宇宙微小減衰）
* **公称基準初期張力 ($T_0$)**: $10,000.0\text{ N}$
* **ケーブル許容限界張力 ($T_{\max}$)**: $15,000.0\text{ N}$（破断リミット・即時失格）
* **張力応力換算係数 ($k_{\text{vib}}$)**: $50,000.0\text{ N/m}$（横振動 $1\text{cm}$ あたり $+500\text{N}$ の張力増加、$10\text{cm}$ 超過で破断リミット到達）

### (2) 昇降機・テザー連成運動方程式
昇降機の登坂位置 $x(t)$ と、ケーブルの横振動変位 $y_{\text{vib}}(t)$ は以下の連成微分方程式系として振る舞います：

$$M \ddot{x} + F_{\text{drag}} = F_{\text{drive}}(t)$$

$$\ddot{y}_{\text{vib}} + 2\zeta \omega_0 \dot{y}_{\text{vib}} + \omega_0^2 y_{\text{vib}} = K_{\text{jerk}} \cdot \frac{d F_{\text{drive}}}{dt}$$

$$T(t) = T_0 + M \cdot \max(0, \ddot{x}) + k_{\text{vib}} \cdot |y_{\text{vib}}(t)|$$

* **ジャーク励起係数 ($K_{\text{jerk}}$)**: $0.0028\text{ m}/(\text{N/s})$（1,200kg 重貨物トレイン連成モデル）
* 急激な推力ステップ（$\Delta F / \Delta t$ が大）を与えるほど、テザーに大きな横変位が励起され張力 $T(t)$ が跳ね上がります（例: `max_accel_step` を `0.20` 前後以上へ急増させると $15,000\text{ N}$ 破断リミットに到達します）。

### (3) 推進・アクチュエータ出力仕様 & 制御換算式
制御レジスタ（MMIO）は実機FPGA互換の 32-bit 符号付き Q16.16 固定小数点形式（$1.0 = \text{0x00010000} = 65,536$）です。

#### ① デュアル・高トルクピンチモータ (`thrust_cmd_x`)
* **レジスタ換算式**:
  $$F_{\text{drive}} = \frac{\text{thrust\_cmd\_x}}{65,536} \times 1,440.0\text{ N} \quad (-1,440.0\text{ N} \le F_{\text{drive}} \le +1,440.0\text{ N})$$
* **最大登坂加速度**:
  $$a_{x,\max} = \frac{F_{\text{drive},\max} - F_{\text{drag}}}{M} \approx \frac{1,440.0\text{ N} - 60.0\text{ N}}{1,200.0\text{ kg}} = 1.15\text{ m/s}^2$$

#### ② 電力量（バッテリー）消費モデル
$$\frac{d(\text{Battery})}{dt} = - |F_{\text{drive}}| \times 0.00008 \quad [\%/\text{s}]$$

### (4) 3D ワイヤーフレームモデル (Cyber Orbit Viewer)
Web ダッシュボードの 3D ビューアでは、Stage 2 専用の立体モデルが自動ロードされます：
1. **テザークライマー機体**: 中央観測ゴンドラポッド、ケーブルを上下から挟み込むデュアルピンチローラー駆動部、左右ソーラーアレイ翼、アウトリガー配置のツイン大推力スラスター噴煙。
2. **大型軌道貨物コンテナ (1,100kg Payload Pod)**: クライマー直下にデュアル油圧ダンパーと牽引ロッドで連結された高輝度アンバーゴールドの八角柱貨物モジュール。テザーケーブルを貫通ガイドしながら追従走行。
3. **GEO 静止軌道ステーション**: 高度 100m 地点に配置された巨大回転式トーラスドッキングステーション。
4. **小惑星採掘基地**: 高度 0m 起点に配置された 3D ワイヤーフレーム小惑星ロックおよびテザーアンカービーコン。

---

## 3. ハードウェア・レジスタマップ (Unified `/dev/uio0` MMIO)

| オフセット | レジスタシンボル | R/W | 幅 | 物理的意味 / Stage 2 主用途 |
| :---: | :--- | :---: | :---: | :--- |
| `0x00` | `CR_CTRL` | R/W | 32-bit | 制御レジスタ（Bit 0: Enable, Bit 1: E-STOP, Bit 2: Fault Clear, Bit 3: Mission Engage） |
| `0x04` | `SR_STATUS` | RO | 32-bit | ステータス（Bit 0: Active, Bit 1: E-STOP Interlock, Bit 2: SEU Alert, Bit 3: WDG_TIMEOUT） |
| `0x08` | `SENSOR_RAW` | RO | 32-bit | 振動光度センサ ADC 生値 |
| `0x0C` | `SENSOR_EDGE` | RO | 32-bit | **1mピッチ高度光学マーク通過累積カウント** |
| `0x10` | `THRUST_CMD_X` | R/W | 32-bit | **ピンチモータ昇降推力指令 (Q16.16)** |
| `0x20` | `SAFETY_LIMIT` | R/W | 32-bit | 安全推力クランプ上限設定 (Q16.16、初期値 `1.0`) |
| `0x24` | `WATCHDOG_KICK`| WO | 32-bit | ハードウェア・ウォッチドッグキック（`1` 書き込みでパルスリセット） |
| `0x28` | `CHAOS_FAULT_INJ`| R/W | 32-bit | カオス障害注入レジスタ |
| `0x48`〜`0x4C` | `HW_TIMESTAMP_LO/HI` | RO | 64-bit | ハードウェア時刻カウンタ（`us`） |
| `0x74` | `RANGE_X` | RO | 32-bit | レーザー測距高度 [m] (Q16.16) |
| `0x8C` | `TANK_FUEL_Q16` | RO | 32-bit | バッテリー残量ゲージ [%] (Q16.16) |
| `0x90` | `LOAD_CELL_Q16` | RO | 32-bit | テザー張力ロードセル計測値 [N] (Q16.16) |
| `0x94` | `AUX_SENSOR_0` | RO | 32-bit | テザー横振動変位計測値 [m] (Q16.16) |

*(※ 公式スコアや判定結果は PS 側から改ざん不能とするため MMIO には公開されず、外部物理プラント `space_physics_plant` の `OfficialReferee` が保持します)*

---

## 4. 外部観測テレメトリ JSON 仕様 (`/tmp/fbb_scenario_telemetry.json`)

外部物理プラント（`space_physics_plant`）から Web ダッシュボード向けに約 33Hz で配信される観測用 JSON ファイルには、公式審判フィールドが含まれます（`pilot.py` からの直接参照は禁止）：

```json
{
  "stage_id": 2,
  "pos_x": 45.2,
  "vel_x": 2.25,
  "cross_track_err": 0.015,
  "cable_tension": 10243.5,
  "cable_vibration": 0.015,
  "cable_snapped": 0,
  "fuel": 99.4,
  "score": 4000,
  "checkpoint_score": 4000,
  "bonus_score": 0,
  "passed_checkpoints": 4,
  "total_checkpoints": 9,
  "mission_status": "ACTIVE",
  "official_grade": "IN_FLIGHT",
  "last_event": "[BEACON 04] Alt=40.0m | Vib= 1.5cm | Tension=10244N | PERFECT +1000 pts | Score: 4000 pts",
  "elapsed_time": 21.4
}
```

---

## 5. ゲームプレイループと攻略ガイド

### (1) 編集対象ファイル
```text
~/.fbb/plugins/fbb-plugin-space-guidance/scenario/02_tether_climber/pilot.py
（※ローカル開発環境または fbb plugin link 経由の場合は /workspaces/SpaceGuidance-FBB/scenario/02_tether_climber/pilot.py）
```
（原本への初期化・リセットは `scenario/02_tether_climber/pilot.default.py` からコピー、または Editor の `[↩ Revert Original]` で復元可能）

### (2) 攻略の核心
1. **S字加減速 (Jerk Limiting)**: 推力変化幅 `max_accel_step` を制限し、テザーの 5.0Hz 共振モード励起を抑止。
2. **逆位相ダンピング (Active Damping)**: 横振動変位 `vibration` を打ち消す逆位相フィードバック。
3. **終端アプローチ制動 (GEO Docking Brake)**: 100m 地点到達時に $1,200\text{kg}$ の巨大な貨物慣性を滑らかに制動し、ソフトキャプチャ許容速度（$v_{\text{dock}} \le 0.40\text{m/s}$）で静止ドッキング。減速が遅れるとステーション大破失格、急ブレーキを乱暴に踏みすぎるとテザーが破断します。

### (3) TUNE ZONE チューニング
```python
target_velocity = 2.5      # 目標登坂巡航速度 (m/s) [推奨: 2.2 〜 3.5]
kp_speed = 0.85            # 速度追従比例ゲイン
max_accel_step = 0.04      # S字加減速ジャーク制限 (1ステップあたりの最大推力変化幅)
brake_dist = 22.0          # GEOドック終端アプローチ減速開始距離 (m) [推奨: 20.0 〜 30.0]
kvib_damping = 0.40        # テザー横振動ダンピングゲイン [推奨: 0.30 〜 0.60]
```

---

## 6. 採点基準 & 公式審判システム (Official Referee SSOT)

標高 100m 地点の GEO Orbital Platform 到達時に公式審判によって総合判定されます：

$$\text{Final Score} = \text{Beacon Score} + \text{Time Bonus} + \text{Stability Bonus} + \text{Battery Bonus} + \text{Docking Bonus}$$

### (1) 配点内訳
1. **ビーコン通過精度 (全9箇所: 10m 〜 90m)**:
   * 横変位 $|y_{\text{vib}}| \le 0.02\text{m}$: **PERFECT (+1,000 pts)**
   * 横変位 $|y_{\text{vib}}| \le 0.06\text{m}$: **GREAT (+800 pts)**
   * 横変位 $|y_{\text{vib}}| \le 0.12\text{m}$: **GOOD (+500 pts)**
   * 横変位 $> 0.12\text{m}$: **SHAKE (-200 pts)**
2. **GEO ドック精密接触ボーナス (Docking Precision Bonus)**:
   * 接触速度 $v_{\text{dock}} \le 0.40\text{ m/s}$: **PERFECT SOFT CAPTURE (+1,500 pts)**
   * 接触速度 $0.40 < v_{\text{dock}} \le 0.80\text{ m/s}$: **STANDARD DOCK (+800 pts)**
   * 接触速度 $0.80 < v_{\text{dock}} \le 1.20\text{ m/s}$: **HARD BUMP (-1,000 pts)**
   * 接触速度 $v_{\text{dock}} > 1.20\text{ m/s}$: **`DISQUALIFIED (DOCKING CRASH)`**（ステーション激突大破・失格）
3. **タイムボーナス**:
   $$\text{Time Bonus} = \max(0, (55.0 - \text{Clear Time}) \times 50.0)$$
4. **張力安定性ボーナス**:
   $$\text{Stability Bonus} = \max(0, (14,500.0 - T_{\text{peak}}) \times 0.35)$$
   （※ピーク張力を低く抑えるほど高得点。通常運転で約 1,200〜1,400点）
5. **バッテリー残量ボーナス**:
   $$\text{Battery Bonus} = \text{Battery}(\%) \times 10.0$$
6. **ケーブル断裂失格**: 張力が $15,000\text{ N}$ を超えた瞬間に即座に `DISQUALIFIED (CABLE RUPTURE)` となり失格・スコア 0 点。

### (2) フライトランク認定基準
* 🏆 **GRADE S (Master Climber)**: **12,000 pts 以上**（9ビーコンほぼPERFECT・低張力安定・精密ソフトキャプチャ必須）
* 🥇 **GRADE A (Certified)**: 9,500 pts 以上
* 🥈 **GRADE B (Standard)**: 7,000 pts 以上
* 🥉 **GRADE C (Pass)**: 7,000 pts 未満

---

## 7. クイックスタート

```bash
# Web 3D 観戦モード (F-BB 統合ラボ — F-BB ルートディレクトリから実行)
# F-BB 統合 CLI による起動（./plugins/SpaceGuidance-FBB または ~/.fbb/plugins/fbb-plugin-space-guidance を解決）
fbb lab ./plugins/SpaceGuidance-FBB/scenario/02_tether_climber

# （start_lab.sh を直接呼ぶ場合）
# ./start_lab.sh /workspaces/SpaceGuidance-FBB/scenario/02_tether_climber

# CLI 自動テスト実行 (RTL Plant-in-the-Loop)
bash scenario/02_tether_climber/run.sh
```
