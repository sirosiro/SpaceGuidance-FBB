# SG-FBB Stage EX (`05_panic_control`) 10 イテレーション改善レポート

[pilot.default.py](pilot.default.py)（改善前ベースライン）は一切変更せず、[pilot.py](pilot.py) のみを **Zero-Oracle（神視点なし・純正 12ch Online SysID）** のまま 10 イテレーション改善しました。改善後の控えとして [pilot.optimized.py](pilot.optimized.py) を同フォルダに配置しています。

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

### 採用した 3 つの改善（`pilot.py` の変更点）
1. **Phase 1 早期起動**（[pilot.py](pilot.py#L115-L125)）: `elapsed_panic >= 1.5` → `>= 0.62`（衝突時刻 `T=0.6s` 直後に制動開始し、デタンブル時間を **約 -0.94 秒短縮**）
2. **Z 軸単発スラスタ・フォールバック＋RW-Y ピッチトルク補償 FF**（[pilot.py](pilot.py#L242-L266)）: `T8/T9/T10/T11` のうち 1 本が故障しても生き残った単発スラスタで Z 制御を継続（`vz_max=0.25, kp_z=0.50, vz_deadband=0.12`）。`0x1337`/`0x2026`/`0xCAFE` の全 3 本を **BULLSEYE (`r <= 1.0m`)** へ収束
3. **脱出巡航速度の最適化**（[pilot.py](pilot.py#L39)）: `escape_speed_target`: `1.50` → `2.00 m/s`（`2.50` は `0x2026` で横ずれ悪化のため不採用）

## 3. 残課題（観測事項）
- **`0xBEEF` のリアルタイム再現ばらつき**: Iter 6（`9,616 pts`, `r=4.03m`）と Iter 10（`6,546 pts`, `r=33.11m`, `fuel=20.2%`）のように、同じ `pilot.py` でも **`T9` 故障時の単発 Z 制御＋ヨー角タイミング差**で結果が振れるケースが 1 シードだけ残りました。ロックステップ検証（`FBB_PLANT_SYNC_MODE=commit`）で単発スラスタ発火時のトルクバランスをさらに詰める余地があります。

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
