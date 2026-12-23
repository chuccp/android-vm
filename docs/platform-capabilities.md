# nestVM 平台能力框架

> 文档状态：最终架构规范（目标实现）
>
> 实现状态：当前代码仅覆盖其中一部分能力
>
> 兼容目标：直接运行未经修改的 Android APK，不排除系统服务或 API 类别
>
> 适用范围：网络、蓝牙、传感器、定位、媒体、存储和其他平台能力

## 1. 范围

平台能力是 Guest APK 通过 Android API 使用宿主硬件、系统服务和网络资源的通道。
它们不属于 UI Scene Role。

```text
UI Role
  描述 View 的可点击、可编辑、可滚动等界面行为

Platform Capability
  描述蓝牙、网络、GPS、传感器、相机等系统能力
```

例如：

```text
semanticRole = ACTION_CLICK
```

表示一个 UI 动作，而：

```text
capabilityId = BLUETOOTH_GATT
```

表示 Guest 请求使用真实蓝牙 GATT 服务。

本文是最终目标规范。第 4 节列出的部分 Guest API、Framework 和 Host Bridge
文件在当前代码中尚未存在，后续实现应落在这些边界中。

## 2. 最终原则

- Guest 公开 Android API 保存业务状态和回调关系。
- Host 提供真实平台能力、设备数据和 I/O。
- Guest 不持有宿主 `jobject`，Host 不持有 Guest `VObject*`。
- 每个请求必须携带 process、window、session 或 capability scope。
- 所有平台能力必须显式区分可用、无权限、不可用和错误。
- 不允许包名、签名、应用名称或调用方特判。
- 不允许通过修改 APK 获得平台能力。
- 未实现能力必须进入兼容性矩阵并补齐。

## 3. 能力分类

| Capability | Guest API 示例 | Host 来源 |
| --- | --- | --- |
| Network | Socket、DNS、TLS、HTTP、NetworkInterface | Host socket/TLS、Guest Native syscall、ConnectivityManager |
| Connectivity | ConnectivityManager、NetworkCapabilities、NetworkCallback | Host ConnectivityManager |
| Wi-Fi | WifiManager、WifiInfo、扫描和连接状态 | Host WifiManager |
| Bluetooth | BluetoothManager、Adapter、Device、GATT、BLE | Host BluetoothAdapter/BluetoothGatt |
| Sensors | SensorManager、Sensor、SensorEvent | Host SensorManager |
| GPS/Location | LocationManager、LocationProvider、Location | Host LocationManager/GNSS |
| Telephony | TelephonyManager、订阅、网络和运营商信息 | Host TelephonyManager |
| Audio | AudioManager、MediaPlayer、录音和音量 | Host AudioManager/Media APIs |
| Camera | Camera2、CameraX、预览和图像流 | Host Camera/Camera2 |
| Notification | NotificationManager、Channel、权限状态 | Host NotificationManager |
| Clipboard | ClipboardManager 和 ClipData | Host ClipboardManager |
| Storage | 文件、ContentResolver、MediaStore、SAF | Guest VFS + Host ContentResolver |
| Power/Battery | BatteryManager、PowerManager、充电状态 | Host system services |
| Haptics | Vibrator、VibrationEffect、触觉反馈 | Host VibratorManager |
| NFC/USB | NFC、USB host/device、文件描述符 | Host platform services |

## 4. 代码框架

### 4.1 Guest API

```text
runtime-lib/src/main/java/android/net/**
runtime-lib/src/main/java/android/bluetooth/**
runtime-lib/src/main/java/android/hardware/**
runtime-lib/src/main/java/android/location/**
runtime-lib/src/main/java/android/telephony/**
runtime-lib/src/main/java/android/media/**
runtime-lib/src/main/java/android/content/**
runtime-lib/src/main/java/android/os/**
```

Guest API 负责：

- 参数校验。
- 业务状态和 listener 集合。
- callback ordering。
- permission 检查结果投影。
- 将资源句柄和 ID 转换为公开对象。

### 4.2 Framework Semantics

```text
app/src/main/cpp/framework/intrinsics/framework_net.cc
app/src/main/cpp/framework/intrinsics/framework_sensor.cc
app/src/main/cpp/framework/intrinsics/framework_location.*（目标）
app/src/main/cpp/framework/intrinsics/framework_bluetooth.*（目标）
app/src/main/cpp/framework/intrinsics/framework_telephony.*（目标）
app/src/main/cpp/framework/intrinsics/framework_media.cc
app/src/main/cpp/framework/intrinsics/framework_content_storage.cc
app/src/main/cpp/framework/intrinsics/framework_os.cc
```

Framework 层负责：

- 实现 Android API 语义。
- 建立 Guest 对象和 opaque handle 的映射。
- 向 Host 发送 capability request。
- 将 Host response/event 转换为 Guest callback。
- 维护超时、取消、异常和生命周期。

### 4.3 Host Platform Services

```text
app/src/main/java/com/nestvm/host/platform/
  TlsBridge.java
  SensorBridge.java
  BluetoothBridge.java（目标）
  NetworkBridge.java（目标）
  LocationBridge.java（目标）
  TelephonyBridge.java（目标）
  CameraBridge.java（目标）
  AudioBridge.java（目标）
  CapabilityPump.java（目标）
```

第 4 节中未标注“目标”的现有实现仍需按照本文补齐完整能力；标注“目标”的路径
是最终架构要求新增的文件。

Host 层负责：

- 调用真实 Android 系统服务。
- 处理宿主权限和系统限制。
- 保持平台对象句柄。
- 发送有界事件。
- 在会话结束时释放监听器、socket、GATT、camera 和 location request。

## 5. 能力协议

### 5.1 Capability Descriptor

```text
CapabilityDescriptor
  capabilityId
  state
  owner
  requiredPermissions
  callbackMode
  payloadKinds
```

state：

```text
AVAILABLE
PERMISSION_DENIED
DISABLED
NO_HARDWARE
UNAVAILABLE
ERROR
```

owner：

```text
GUEST_VM
HOST_PLATFORM
HYBRID
PLUGIN
```

### 5.2 Request 与 Reply

```text
CapabilityRequest
  requestId
  processId
  windowId
  capabilityId
  operation
  payload
  deadline

CapabilityReply
  requestId
  status
  handle
  payload
  errorCode
  errorMessage
```

### 5.3 Event

```text
CapabilityEvent
  eventId
  requestId
  processId
  windowId
  capabilityId
  kind
  timestamp
  payload
```

事件必须经过有界队列，禁止在 Host 回调线程直接修改 Guest 对象。

## 6. 数据流

```text
Guest Android API
  -> Framework capability semantic
  -> CapabilityRequest
  -> Host capability worker
  -> Android system service / hardware
  -> CapabilityReply / CapabilityEvent
  -> Guest UiDispatcher or capability callback queue
  -> Guest listener
```

同步请求和异步事件使用同一个 requestId。取消或会话销毁后到达的 reply/event 必须
被丢弃。

## 7. 蓝牙

最终需覆盖：

- `BluetoothManager`、`BluetoothAdapter`。
- bonded devices、remote device、BluetoothClass。
- discovery 和 cancelDiscovery。
- pairing/bond state。
- BluetoothSocket/RFCOMM。
- BluetoothGatt/BLE scan、connect、discoverServices、read/write、notify。
- GATT descriptor 和 MTU。
- adapter state、device state 和 callback ordering。
- ACCESS_FINE_LOCATION、BLUETOOTH_CONNECT、BLUETOOTH_SCAN 等权限投影。

Host 蓝牙对象通过 opaque handle 管理。Guest 的 `BluetoothDevice`/GATT 对象只保存
稳定 ID 和公开字段，不保存宿主地址。

## 8. 网络

最终需覆盖：

- TCP/UDP socket、DNS、IPv4/IPv6、timeout 和 cancellation。
- TLS、SNI、证书链和主机名校验。
- NetworkInterface、NetworkCapabilities、NetworkRequest。
- ConnectivityManager callback 和默认网络变化。
- WifiManager、WifiInfo、扫描和连接状态。
- HTTP 库所需的 socket、NIO、proxy、gzip 和 DNS 行为。
- offline、airplane mode、network switch 和权限失败。

网络不能通过伪造成功结果绕过宿主权限。TLS 必须使用宿主真实证书验证链。

## 9. 传感器

最终需覆盖：

- Sensor 描述表和 SensorEventListener 注册/注销。
- type、accuracy、timestamp、values 和 wake-up 标记。
- sampling period 和相关 system API。
- 事件速率限制、队列背压和会话销毁。
- UI task 上的 callback ordering。

传感器事件只进入 VM 队列，不直接触碰 Guest 堆。

## 10. GPS 与定位

最终需覆盖：

- LocationManager。
- GPS_PROVIDER、NETWORK_PROVIDER 和 fused provider。
- lastKnownLocation。
- requestLocationUpdates 和 removeUpdates。
- accuracy、altitude、bearing、speed、elapsedRealtime、provider 和 extras。
- fine/coarse location 权限。
- GPS disabled、provider unavailable 和 callback cancellation。

Host location callback 必须转换为带 requestId 的 CapabilityEvent。

## 11. 其他系统能力

同样纳入能力协议：

- Telephony：运营商、网络类型、信号、订阅和数据状态。
- Audio：音量、路由、录音状态和音频焦点。
- Camera：camera ID、preview、frames、permissions 和 close。
- Notification：channel、权限、post/cancel 和回调。
- Clipboard：ClipData、MIME 和 ownership。
- Storage/SAF：URI、metadata、stream 和 revoke。
- Power/Battery：充电、容量、temperature 和 power save。
- Vibrator/Haptics：amplitude、effect 和 capability 查询。
- NFC/USB：开关、tag、fd、device attach/detach。

## 12. 权限与身份

- 权限检查使用 Guest package、PID、UID 投影。
- 宿主权限不足时返回标准错误，不伪造可用状态。
- runtime permission request 必须进入 Host Activity 流程。
- permission grant/revoke 变化产生 capability event。
- 会话销毁后所有 capability handle 和 callback 失效。

## 13. 并发与生命周期

| 资源 | 所有者 | 释放时机 |
| --- | --- | --- |
| socket/TLS handle | Capability scope | close 或 session destroy |
| sensor listener | Capability scope | unregister 或 process destroy |
| GATT connection | BluetoothRecord | disconnect 或 process destroy |
| location request | LocationRecord | removeUpdates 或 process destroy |
| camera session | CameraRecord | close 或 Activity destroy |

Host worker 可以并行处理不同能力请求，但同一 Guest UI dispatcher 的回调仍然串行。

## 14. 错误策略

| 状态 | 行为 |
| --- | --- |
| 无权限 | 返回标准 SecurityException 或权限状态 |
| 无硬件 | API 返回 Android 定义的空值/不可用语义 |
| 服务关闭 | 回调 disabled/disconnected |
| 超时 | 明确 timeout，不返回默认成功 |
| 请求取消 | 丢弃后续 reply/event |
| 未知能力 | 记录 capabilityId，进入兼容性缺口 |

## 15. 验收

- 有硬件、无硬件、权限允许、权限拒绝和设备服务关闭。
- 同步 request、异步 event、cancel、timeout 和 session destroy。
- socket/TLS、Wi-Fi callback、sensor stream、GPS updates、BLE 和 RFCOMM。
- callback 只发生在 Guest 预期线程。
- 无宿主对象泄漏、无失效 handle、无僵尸 listener。
- 未修改 APK 的真实应用测试样本。

## 16. 完成定义

1. 所有平台能力通过统一 Capability 协议表达。
2. Bluetooth、Network、Sensors、GPS 不进入 UI Role。
3. Guest API 状态与 callback 关系由 Guest 持有。
4. Host 只提供真实系统服务、设备数据和 opaque handle。
5. 权限、无硬件、服务关闭和错误状态可区分。
6. 所有异步事件有 requestId、生命周期和队列边界。
7. 未通过能力进入兼容性矩阵，不排除 APK。

