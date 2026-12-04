# ESP32-S3 BLE Desktop Monitor

基于 **ESP32-S3 N16R8 + ST7789 240×320** 的桌面电脑状态屏。Windows 电脑通过 BLE 发送监控数据，ESP32 本地绘制界面；USB 为开发板及屏幕供电，并用于上传固件。

已在 Windows 11、ESP32-S3 N16R8、ST7789 和 NVIDIA RTX 4060 Laptop GPU 组合上由项目使用者验证数据展示。其他开发板、显卡和系统组合需要单独适配或验证。

## 功能

- CPU、内存、NVIDIA GPU 占用率。
- GPU 核心温度、显存已用量与总量。
- 网络上下行速度、电脑本地时间。
- 最近 60 个样本的 CPU 曲线。
- 数据超时提示、自动重连和设备端诊断计数。
- 屏幕目标刷新约30 FPS，CPU/内存/GPU 数字与进度条约450ms平滑过渡，局部离屏缓冲减少擦除闪烁。

设备只显示一个页面，无需旋钮、按键或触摸。界面使用 Adafruit GFX，不使用 LVGL。AMD/Intel GPU 的指标读取尚未实现；无法获取的 GPU 指标显示 `--`。

## 工作原理

```mermaid
flowchart LR
    A[Windows 系统指标 / NVIDIA NVML] --> B[Python 采集程序]
    B -->|BLE GATT Write| C[ESP32-S3]
    C -->|SPI| D[ST7789 显示屏]
    E[USB 电源] --> C
    C -->|供电| D
```

ESP32-S3 使用 BLE，当前工程不是经典蓝牙 SPP 串口。电脑端通过 Bleak 访问自定义 GATT 服务；每条监控消息分块写入，ESP32 收到完整行后校验并更新界面。

## 硬件与接线

| 硬件 | 配置 |
| --- | --- |
| 开发板 | ESP32-S3 N16R8，16MB Flash / 8MB PSRAM |
| 显示屏 | ST7789，240×320，程序横屏显示 320×240 |
| 电脑 | Windows 10/11，支持 BLE；项目使用者实测 Windows 11 |
| 显卡 | NVIDIA，已安装可工作的显卡驱动 |
| 连接线 | USB 数据线、屏幕连接线 |

接线前断开电源。下表是 **GPIO 编号**，不是排针顺序。

| 屏幕引脚 | ESP32-S3 |
| --- | --- |
| SCL / SCK | GPIO12 |
| SDA / MOSI | GPIO11 |
| RES / RST | GPIO8 |
| DC | GPIO9 |
| CS | GPIO10 |
| 3V | 3V3 |
| GND | GND |
| BLK | 按所用屏幕模块的背光驱动/限流电路连接 |

本项目所用模块标有 `3V`，应接 3.3V。示例硬件的 BLK 接 3V3 并已显示，但仅凭 ST7789 型号不能保证其他模块也能这样接；请以具体模块资料为准。

确认 GPIO8～12 已引出且未被板载器件占用。N16R8 只描述内存规格，不能确定开发板的天线和全部引脚用途；外置天线版本需要正确连接天线。

## 工程结构

```text
.
├── platformio.ini          # 固件编译与依赖配置
├── src/
│   ├── main.cpp            # ESP32 固件
│   └── ui_animation.h      # 屏幕插值与刷新参数
├── pc/
│   ├── pc_monitor_ble.py   # Windows 采集和 BLE 发送
│   ├── gpu_metrics.py      # NVIDIA NVML 读取
│   └── requirements.txt
├── tools/
│   └── ble_probe.py        # 单次 BLE 扫描/连接/读取诊断
├── tests/
│   └── ui_animation_compile_test.cpp # 编译期插值边界检查
└── docs/
    ├── protocol.md         # 数据协议
    ├── troubleshooting.md  # 常见问题
    └── github-upload.md    # 首次上传 GitHub 的操作说明
```

## 1. 编译和上传固件

1. 安装 VS Code 与 PlatformIO IDE 扩展。
2. 用 VS Code 打开项目根目录，确认能看到 `platformio.ini`。
3. 等待 PlatformIO 安装依赖，点击 **Build**。
4. USB 连接开发板，点击 **Upload**。
5. 必要时按住 BOOT、按一下 RESET，再松开 BOOT，重新查看上传端口。
6. 上传后复位，屏幕应显示标题和等待状态。

固定固件环境：

| 项目 | 版本/配置 |
| --- | --- |
| PlatformIO 平台 | `espressif32@6.12.0` |
| Arduino 框架 | 该平台提供的 Arduino-ESP32 2.0.17 |
| BLE 库 | `NimBLE-Arduino@1.4.3` |
| 板型 | `esp32-s3-devkitc-1`，覆盖为 16MB Flash 和 `qio_opi` |
| 显示库 | Adafruit GFX / Adafruit ST7735 and ST7789 Library |

不要只修改 NimBLE 主版本号：2.x 与本工程 1.4.3 使用的部分 API 不同。不同厂商的 N16R8 板应核对实际 Flash/PSRAM 配置。

新版固件顶部诊断标识为 **S2**，蓝牙名称仍为 `S3-Desktop-N1`，服务 UUID、数据协议和电脑程序保持兼容。首次有效数据直接显示；后续变化平滑过渡。未知指标或超时立即变为 `--`，不会从伪造的零值开始动画。

电脑仍约每秒采集一次。屏幕在相邻读数之间插值，目标约30 FPS；这不是把真实数据采集提高到30次/秒，实际帧率还取决于 SPI、连线和运行负载。温度、显存、网速和时间按实际数据更新，不做数值插值。CPU 曲线保留原始样本，在移动或新增线段时做视觉过渡。

显示采用两个小区域 RGB565 缓冲，像素缓冲约19 KiB，不需要全屏缓冲。只有数字、进度条或其他区域内容变化时才推送对应区域。参数位于 `src/ui_animation.h`：`kFrameIntervalMs=33`、`kTransitionMs=450`；将过渡时长设为0可关闭插值。

串口详细日志默认关闭，避免周期性输出影响动画。需要排查蓝牙时，可在 `platformio.ini` 的 `build_flags` 下加入 `-DMONITOR_SERIAL_DIAGNOSTICS=1`，编译并上传。屏幕上的 UP/L/W/OK/BAD 诊断仍然保留。

## 2. 安装电脑端依赖

安装 Python 3.11 或更新版本，在项目根目录打开 PowerShell：

```powershell
py -m pip install -r .\pc\requirements.txt
```

项目使用者验证环境包含 Python 3.13.14、Bleak 3.1.0、winrt-runtime 4.2.1。

先独立检查 GPU：

```powershell
py .\pc\pc_monitor_ble.py --gpu-test
```

输出显卡名称以及三组数值后自动结束。GPU 占用率单位为百分比，温度为摄氏度，显存单位为 MiB；`-1` 表示该项不可用。

## 3. 启动状态屏

开启电脑蓝牙，给开发板供电，运行：

```powershell
py .\pc\pc_monitor_ble.py
```

默认设备名称为 `S3-Desktop-N1`。不需要先在 Windows 设置里手动连接或配对；程序会自动扫描、连接和发送。

成功时电脑输出 `Connected`、`Sent #1: M2,...`，屏幕显示 `BLE DATA ONLINE` 并更新读数。保持电脑程序运行，按 `Ctrl+C` 停止。当前版本不会自动设置开机启动。

若有多块同名设备，先扫描，再填实际地址：

```powershell
py .\pc\pc_monitor_ble.py --scan
py .\pc\pc_monitor_ble.py --address AA:BB:CC:DD:EE:FF
```

## 蓝牙连接排查

本项目调试中出现过“能扫描到设备，但 GATT 服务发现超时”。使用者清除 Windows 中该开发板的旧配对记录、重新连接后，通过了服务读取并确认监控数据展示。固件或 BLE 库更换后，旧记录与当前设备状态不一致是值得排查的因素；这不证明所有同类超时都由同一原因导致。

如果出现类似问题：

1. 停止所有本项目电脑程序，保证只有一个客户端连接。
2. 在 Windows 蓝牙设置中移除这块开发板的旧配对记录。
3. 开关一次电脑蓝牙，复位开发板，保持设备靠近、天线无遮挡。
4. 直接运行 Python 程序，不先手动添加设备。

最小诊断：

```powershell
py .\tools\ble_probe.py --debug
```

该工具不发送 CPU/GPU 监控数据。输出 `READ: b'N1 READY\x00'` 和 `PASS` 表示服务发现和读取通过，随后主动断开属于正常结束。

更多说明见 [连接与显示问题排查](docs/troubleshooting.md)、[数据协议](docs/protocol.md)。

## 已知限制

- GPU 采集仅实现 NVIDIA NVML，能读取哪些指标取决于显卡和驱动。
- 网络速度取系统网卡累计计数差值；VPN、虚拟网卡可能造成重复计数。
- GPU 利用率与任务管理器某个独立引擎的百分比可能不同。
- 不提供开放式 AI、歌曲信息、CPU 温度、触摸或电脑控制功能。
- BLE 服务没有实现配对鉴权和应用层身份认证，当前面向个人桌面原型使用。
- 原版已由用户确认可用；S2 动画更新已通过目标编译器语法与编译期插值检查，屏幕实际帧率及长期运行稳定性仍需实机验证。

## 参考

- [NimBLE-Arduino](https://github.com/h2zero/NimBLE-Arduino)
- [Adafruit ST7735 / ST7789 驱动](https://github.com/adafruit/Adafruit-ST7735-Library)
- [Adafruit GFX](https://github.com/adafruit/Adafruit-GFX-Library)
- [Bleak](https://github.com/hbldh/bleak)
- [NVIDIA Python NVML 绑定](https://pypi.org/project/nvidia-ml-py/)
- [psutil](https://github.com/giampaolo/psutil)
