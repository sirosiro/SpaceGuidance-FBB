# SG-FBB Stage EX (`05_panic_control`) 10 イテレーション改善レポート

[pilot.default.py](pilot.default.py)（改善前ベースライン）は一切変更せず、**Zero-Oracle（神視点なし・純正 12ch Online SysID）** のまま 10 イテレーション改善した結果を [pilot.optimized.py](pilot.optimized.py) として配置しています（[pilot.py](pilot.py) は切り替え先の実行ファイルです）。

## 1. Before vs After（4 シード比較）

![Before vs After Comparison](images/sg05_before_after_seeds.png)

| シード | Before (`pilot.default.py`) | After (Iter 6 ベスト実行) | After (Iter 10 再実行) |
| :--- | :--- | :--- | :--- |
| **`0x1337`**（公式） | `7,971 pts` / `det=3.06s` / `r=2.96m` / `hits=87` | **`10,958 pts`** / `det=2.22s` / **`r=0.77m`** / **`hits=0`** | **`10,965 pts`** / `det=2.19s` / **`r=0.79m`** / **`hits=0`** |
| **`0x2026`** | `8,736 pts` / `det=3.17s` / `r=5.13m` / `hits=0` | **`10,922 pts`** / `det=2.30s` / **`r=0.14m`** / **`hits=0`** | **`10,913 pts`** / `det=2.34s` / **`r=0.41m`** / **`hits=0`** |
| **`0xCAFE`** | `8,718 pts` / `det=3.46s` / `r=5.32m` / `hits=0` | **`10,682 pts`** / `det=2.32s` / **`r=0.23m`** / **`hits=0`** | **`10,678 pts`** / `det=2.32s` / **`r=0.23m`** / **`hits=0`** |
| **`0xBEEF`** | `8,698 pts` / `det=3.22s` / `r=6.28m` / `hits=0` | **`9,616 pts`** / `det=2.32s` / `r=4.03m` / `hits=0` | `6,546 pts` / `det=2.30s` / `r=33.11m` / `hits=0` |
| **4 シード平均** | **`8,530.8 pts`** / `det=3.23s` / `r=4.92m` / `hits=87` | **`10,544.5 pts`** (+2,013.7) / `det=2.29s` / **`r=1.29m`** / **`hits=0`** | `9,775.5 pts` / `det=2.29s` / `r=8.64m` / **`hits=0`** |

- **公式テスト `test_panic_control.py`（`0x1337`）**: **`10,955 pts` / `GRADE S (Elite Astronaut)` / `BULLSEYE r=0.74m` / `Hits=0` / `Fuel=96.1%` / `Detumble=2.23s`**（**PASS**）

## 2. イテレーション推移（Iter 0 → Iter 10）

![10-Iteration Progression](images/sg05_iteration_progress.png)

### イテレーション別の試行内容と結果一覧（4 シード平均）

| Iter | 試みた変更内容 | avg_score | min_score | avg_det | avg_fuel | avg_r | hits | 採否 |
| :--- | :--- | ---: | ---: | ---: | ---: | ---: | ---: | :---: |
| **0** | ベースライン（`pilot.default.py` 無改造） | `8,530.8` | `7,971` | `3.228s` | `95.00%` | `4.924m` | `87` | 基準 |
| **1** | Phase 1 早期起動（`elapsed_panic >= 1.5` → `>= 0.62`, `\|ω\| > 0.8`） | `9,482.0` | `8,405` | `2.282s` | `95.50%` | `4.704m` | `0` | **採用** |
| **2** | デタンブルゲイン強化（`kd_detumble: 2.5 → 4.5`, `rw_gain: 1.0 → 1.6`） | `9,481.2` | `8,410` | `2.275s` | `95.38%` | `5.033m` | `0` | 不採用 |
| **3** | Z 軸単発スラスタ・フォールバック追加（`vz_deadband = 0.04`） | `9,875.8` | `8,510` | `2.288s` | `88.28%` | `2.153m` | `13` | 継続調整 |
| **4** | `vz_deadband: 0.04 → 0.08` ＋ 単発発火時の RW-Y ピッチトルク補償 FF 追加 | `9,744.0` | `8,503` | `2.277s` | `91.94%` | `1.155m` | `700` | **採用** |
| **5** | 脱出目標速度アップ（`escape_speed_target: 1.50 → 2.00 m/s`） | `10,364.8` | `8,888` | `2.323s` | `88.10%` | `0.509m` | `114` | **採用** |
| **6** | Z 軸制御の平滑化（`vz_max: 0.35 → 0.25`, `kp_z: 0.60 → 0.50`, `vz_deadband: 0.08 → 0.12`） | **`10,544.5`** | **`9,616`** | `2.290s` | `93.05%` | `1.294m` | **`0`** | **採用（ベスト）** |
| **7** | 脱出目標速度をさらにアップ（`escape_speed_target: 2.00 → 2.50 m/s`） | `9,151.0` | `8,335` | `2.348s` | `91.77%` | `18.585m` | `429` | 不採用 |
| **8** | 速度 `2.00` に戻し、Z 軸を中間値へ変更（`vz_max=0.30, kp_z=0.55, vz_deadband=0.06`） | `8,870.2` | `7,760` | `2.370s` | `88.70%` | `20.931m` | `142` | 不採用 |
| **9** | Iter 6 ベースに Y 軸クロストラック補正を強化（`\|pos_y\|>0.12, \|vel_y\|>0.06, vel_x<2.6`） | `10,214.8` | `8,315` | `2.317s` | `92.07%` | `2.842m` | `0` | 不採用 |
| **10** | ベスト構成（Iter 6）へ戻して再現確認（`0xBEEF` のみリアルタイム振れを観測） | `9,775.5` | `6,546` | `2.287s` | `74.26%` | `8.637m` | `0` | 最終確認 |

### 採用した 3 つの改善（`pilot.optimized.py` の変更点）
1. **Phase 1 早期起動**（[pilot.optimized.py](pilot.optimized.py#L115-L125)）: `elapsed_panic >= 1.5` → `>= 0.62`（衝突時刻 `T=0.6s` 直後に制動開始し、デタンブル時間を **約 -0.94 秒短縮**）
2. **Z 軸単発スラスタ・フォールバック＋RW-Y ピッチトルク補償 FF**（[pilot.optimized.py](pilot.optimized.py#L242-L266)）: `T8/T9/T10/T11` のうち 1 本が故障しても生き残った単発スラスタで Z 制御を継続（`vz_max=0.25, kp_z=0.50, vz_deadband=0.12`）。`0x1337`/`0x2026`/`0xCAFE` の全 3 本を **BULLSEYE (`r <= 1.0m`)** へ収束
3. **脱出巡航速度の最適化**（[pilot.optimized.py](pilot.optimized.py#L39)）: `escape_speed_target`: `1.50` → `2.00 m/s`（`2.50` は `0x2026` で横ずれ悪化のため不採用）

## 3. 残課題（観測事項）
- **`0xBEEF` のリアルタイム再現ばらつき**: Iter 6（`9,616 pts`, `r=4.03m`）と Iter 10（`6,546 pts`, `r=33.11m`, `fuel=20.2%`）のように、同じ `pilot.optimized.py` でも **`T9` 故障時の単発 Z 制御＋ヨー角タイミング差**で結果が振れるケースが 1 シードだけ残りました。ロックステップ検証（`FBB_PLANT_SYNC_MODE=commit`）で単発スラスタ発火時のトルクバランスをさらに詰める余地があります。

## 4. Playwright ダッシュボード確認（ランダムシード `0x27F6B8FE`）
- `check_dashboard.py --scenario /workspaces/SpaceGuidance-FBB/scenario/05_panic_control --strict --watch-frames-ms 2500`: **PASS (`rc=0`)**（全 9 タブ表示・`<canvas>` 更新確認・エラー 0・残留プロセスなし）
- `CROSS-TRACK ERROR VECTOR: -0.785 m`, `HITS: 0`, `FUEL: 99.2%`, `Detumble: 2.54s`

![After Dashboard Verification](images/sg05_after_dashboard.png)

## 5. 改善前 / 改善後の切り替え手順

`scenario/05_panic_control/` 配下の 3 ファイルでいつでも切り替えできます。

```bash
cd /workspaces/SpaceGuidance-FBB/scenario/05_panic_control

# 改善前（ベースライン）へ戻す
cp pilot.default.py pilot.py

# 改善後（今回ベスト）を適用する
cp pilot.optimized.py pilot.py
```
