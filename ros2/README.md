# SpaceGuidance-FBB ROS 2 ＆ PS アビオニクス・サポートライブラリ

本ディレクトリ（`ros2/`）は、SpaceGuidance-FBB における **ガイダンス・ファームウェア（`pilot.py` や ROS 2 ノード）とハードウェア（`/dev/uio0` AXI4-Lite MMIO）を仲介する PS 側サポートライブラリ** を提供します。

---

## 1. コア設計思想: 「ゼロ依存 Rust アビオニクス＋軽量 Python ctypes」＋「ROS 2 拡張性」

標準サポートライブラリ [`ros2/nodes/sg_avionics.py`](./nodes/sg_avionics.py) は、外部クレート依存ゼロの Rust ライブラリ（[`avionics_rs/`](../avionics_rs) → `bin/libsg_avionics.so`）を Python 標準の `ctypes` で直接呼び出す設計を採用しています。ROS 2 (`rclpy`) を必須とせず、すべてのハードウェア入出力を **`/dev/uio0`（F-BB C-Shim 経由の Verilator RTL、または実機 Zynq UIO）のみ** に厳格統一しています。

```mermaid
graph TD
    subgraph STANDALONE_PATH["① 標準実行パス (Zero-Dependency PS Support Library)"]
        PILOT["パイロット自律操縦スクリプト<br/>(scenario/*/pilot.py)"]
        WRAP["SgAvionics / SgNavState<br/>(ros2/nodes/sg_avionics.py)"]
        RUST["ゼロ依存 Rust コア<br/>(avionics_rs / libsg_avionics.so)"]
        PILOT -->|Python API 呼出| WRAP -->|ctypes C ABI| RUST
    end

    subgraph ROS2_PATH["② ROS 2 連携パス (Optional ROS 2 Bridge)"]
        ROS2_ECO["ROS 2 エコシステム<br/>(Nav2 / RViz2 / Foxglove Studio)"]
        ROS2_NODE["ROS 2 ガイダンスノード<br/>(rclpy.node.Node)"]
        ROS2_ECO <-->|/cmd_vel, /odom, /imu| ROS2_NODE
        ROS2_NODE -->|バックエンドとして再利用| WRAP
    end

    subgraph HW_TARGET["単一ハードウェア境界 (Plant-in-the-Loop / Zynq 実機)"]
        UIO["/dev/uio0 (AXI4-Lite 40レジスタ MMIO)<br/>F-BB Verilator RTL ↔ FbbPlantBridge / 実機 Zynq PL"]
    end

    RUST <==>|"/dev/uio0 のみ (JSON / SHM バイパス禁止)"| UIO
```

### この 2 層構成（Rust + Python `ctypes`）を採用する工学的理由

1. **環境依存の完全排除（Rust `rlib`/`cdylib` ＋ Python 標準ライブラリのみ）**:
   * `avionics_rs` の `Cargo.toml` は外部クレート依存が 0 件であり、`ros2/` 側も `rclpy` や `numpy` を不要とするため、`python3 pilot.py` 一発で即座に動作します。
2. **確定的な MMIO 制御とデッドレコニング航法**:
   * Rust 側で `/dev/uio0` を直接 `mmap` し、`HW_TIMESTAMP` 同期および IMU・スタートラッカー・レンジ値からの航法状態推定 (`SgNavState`) を高速実行します。将来的に `pilot.rs` を構築する場合も、同じ Rust クレート (`rlib`) をそのまま共有できます。
3. **初学者・制御工学への集中**:
   * 初学者や教育競技において、ROS 2 のノード管理に煩わされることなく、純粋な姿勢制御（PD 制御、デタンブル、12ch SysID、制御配分）の設計に集中できます。

---

## 2. モジュール構成

| モジュール名 | ファイルパス | 責務と特徴 |
| :--- | :--- | :--- |
| **Unified PS Avionics** | [`nodes/sg_avionics.py`](./nodes/sg_avionics.py) | **現行標準 PS ライブラリ (`SgAvionics`, `SgRawRegs`, `SgNavState`)**<br>・`libsg_avionics.so` 経由で `/dev/uio0` の 40 レジスタ（`0x00`〜`0x9C`）のみへアクセス（バイパス経路なし）<br>・ハードウェア時刻ポーリング待機 (`wait_sim_us`)、ウォッチドッグ定期キック (`kick_watchdog`)<br>・Stage 3 点検スキャン補助 (`set_inspection_scan`)、Zynq PS UART1 ミラーリング (`UartTee`) |
| **Legacy Compatibility Driver** | [`nodes/guidance_controller.py`](./nodes/guidance_controller.py) | **旧 SIL 互換ドライバ (`SpaceGuidanceHardware`)**<br>・レガシー実行スクリプト（`run_mission.sh` / `/dev/shm` 版 `space_guidance_daemon`）との後方互換用 |

---

## 3. 主要 API 仕様 (`SgAvionics`)

現行全 5 ステージの `pilot.py` や ROS 2 ノードから使用する標準インターフェースです：

```python
from sg_avionics import SgAvionics

with SgAvionics("/dev/uio0") as av:
    av.set_safety_limit(1.0)
    av.engage(mission_engage=True)

    # 1. 慣性航法・センサ推定状態の取得 (MMIO生レジスタからの推定)
    nav = av.read_nav()
    pos_x, yaw = nav.pos_x, nav.yaw
    omega_z    = nav.omega_z
    edge_err   = nav.sensor_edge

    # 2. ハードウェア生レジスタ直読（必要な場合）
    raw = av.read_raw()
    sr_status = raw.sr_status

    # 3. ウォッチドッグ更新 & シミュレーション時刻ベースの正確な待機
    av.kick_watchdog()
    nav = av.wait_sim_us(delta_us=20_000, kick_wdt=True)

    # 4. 推進・ホイール・12chパルス指令の出力 (/dev/uio0 へ書込み)
    av.write_cmd(
        thrust_x=0.5,
        thrust_y=0.0,
        torque_z=-0.1,
        wheel_torque_z=0.05,
        rcs_pulse_mask=0,
    )
```

---

## 4. ROS 2 との連携（拡張方法）

ROS 2 のツールチェーン（Nav2、RViz2、Foxglove Studio、BehaviorTree.CPP 等）と統合したい場合は、`SgAvionics` をバックエンドとして呼び出すラッパーノードを作成することで、同一の `/dev/uio0` ハードウェア境界を維持したままシームレスに拡張できます。

### ROS 2 ブリッジノードの実装例

```python
#!/usr/bin/env python3
# ros2/nodes/space_guidance_ros2_bridge.py (拡張例)
import rclpy
from rclpy.node import Node
from geometry_msgs.msg import Twist
from nav_msgs.msg import Odometry
from sg_avionics import SgAvionics

class SpaceGuidanceBridgeNode(Node):
    def __init__(self):
        super().__init__('space_guidance_bridge')
        self.av = SgAvionics('/dev/uio0')
        self.av.engage()

        # サブスクライバー: ROS 2 からの速度・推力指令を受信
        self.sub_cmd = self.create_subscription(Twist, '/cmd_vel', self.cmd_callback, 10)

        # パブリッシャー: 宇宙機の 6-DoF オドメトリを配信
        self.pub_odom = self.create_publisher(Odometry, '/odom', 10)

        # 50Hz (20ms) 制御・監視タイマー
        self.timer = self.create_timer(0.02, self.timer_callback)

    def cmd_callback(self, msg: Twist):
        self.av.write_cmd(
            thrust_x=msg.linear.x,
            thrust_y=msg.linear.y,
            torque_z=msg.angular.z
        )

    def timer_callback(self):
        self.av.kick_watchdog()
        nav = self.av.read_nav()

        odom = Odometry()
        odom.header.stamp = self.get_clock().now().to_msg()
        odom.header.frame_id = 'odom'
        odom.pose.pose.position.x = nav.pos_x
        odom.pose.pose.position.y = nav.pos_y
        odom.pose.pose.position.z = nav.pos_z
        self.pub_odom.publish(odom)

    def destroy_node(self):
        self.av.close()
        super().destroy_node()

def main():
    rclpy.init()
    node = SpaceGuidanceBridgeNode()
    try:
        rclpy.spin(node)
    except KeyboardInterrupt:
        pass
    finally:
        node.destroy_node()
        rclpy.shutdown()

if __name__ == '__main__':
    main()
```

