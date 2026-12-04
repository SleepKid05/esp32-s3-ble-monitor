# 常见问题

先确认运行的是当前项目里的电脑程序，不是先前下载的旧副本。

## 数字跳变、刷新闪烁

S2 固件采用目标约30 FPS、450ms插值与局部离屏绘制。升级需要同时替换 `src/main.cpp` 和新增的 `src/ui_animation.h`，再编译上传；不需要为此重装电脑端依赖。

若仍显示旧的 N1 诊断标识，说明没有运行新固件。蓝牙设备名称仍叫 S3-Desktop-N1，这是兼容性保留，不代表固件没有升级。

CPU、内存、GPU 百分比显示的是插值过渡值，可能短暂滞后真实采样。希望立即显示原始读数，可把 ui_animation.h 的 kTransitionMs 设为0。

实际数据采集仍约1Hz；温度/显存/网速/时钟更新不会变为每秒30次。SPI 较慢或绘图负载较大时，实际屏幕帧率可能低于目标。

## 能扫描到设备，但连接超时

扫描成功仅说明收到广播；GATT 服务发现仍需要稳定的 BLE 连接。

本项目实际调试中，Windows 有旧配对记录时出现过 ACTIVE/CLOSED 反复变化、服务发现超时；清除该开发板的旧记录后，已成功枚举服务、读取 N1 READY 并展示监控数据。

按顺序尝试：

1. 停止所有本项目的 Python 程序，避免多个副本同时连接。
2. Windows 设置 → 蓝牙和设备 → 设备 → 找到本开发板 → 删除设备。只删除本开发板。
3. 开关电脑蓝牙，复位 ESP32；保持设备靠近，天线避开金属、屏幕背板和线路板。
4. 不先手动配对，直接运行一次最小诊断：

```powershell
py .\tools\ble_probe.py --debug
```

若无法按名称找到，可先查看广播：

```powershell
py .\tools\ble_probe.py --scan-only --scan-time 20
```

按自己的实际地址测试：

```powershell
py .\tools\ble_probe.py --address AA:BB:CC:DD:EE:FF --debug
```

诊断程序使用默认缓存策略、不过滤服务、只连接一次；它不发送监控数据。成功后主动断开是正常结束。

## 缓存、配对与服务过滤参数

主程序可选参数：

```powershell
py .\pc\pc_monitor_ble.py --cache uncached --verbose
py .\pc\pc_monitor_ble.py --cache cached --verbose
py .\pc\pc_monitor_ble.py --service-filter --verbose
py .\pc\pc_monitor_ble.py --pair --verbose --bleak-debug
```

每次只改变一个参数。默认 cache=auto、不开服务过滤、不要求配对；这些可选参数不是通用修复。

若日志显示 `Device is already paired. Skipping pairing.`，意味着 --pair 复用了旧记录，而不是重新配对。更换固件或 BLE 库后，名称改变也不等于 Windows 缓存已刷新。

## 屏幕显示 BLE LINK UP / NO DATA

说明固件看到了连接，但尚未解析有效监控数据。

- W0：未收到特征写入，先查电脑程序是否完成连接并出现 Sent。
- W 增加、OK0、BAD 增加：查消息格式、换行符与两端版本。
- OK 增加：固件已解析消息；如果数值不符合预期，再查采集源或绘图。

日常运行的是 `pc/pc_monitor_ble.py`，不是 `--gpu-test`、`--scan` 或 `tools/ble_probe.py`。

## 信号弱、连接后掉线

查看扫描输出中的 RSSI，并改变摆放位置做对照。单次 RSSI 不能证明根因。

检查天线附近是否被金属、屏幕背板、线束或手掌遮挡。模块如果是外置天线版本，应正确连接天线。鼠标键盘专用接收器、某些 USB 3.0 设备/线缆也可能影响2.4GHz无线环境；可以一次只移除一项做对照，保留电脑蓝牙适配器。

## GPU 显示 --

```powershell
py .\pc\pc_monitor_ble.py --gpu-test
```

确认 NVIDIA 驱动可用，并从同一个 Python 环境安装 pc/requirements.txt。读不到单项数据会用 -1 传输、在屏幕上显示 --。默认选择 NVIDIA GPU 0，多卡机器可用 --gpu-index 1。

## 串口、上传或屏幕问题

- 串口消失：检查 USB 数据线、接口，进入 BOOT 下载模式后重新查看端口。
- 上传端口被占用：关闭串口监视器再上传。电脑 BLE 程序本身不使用 COM 端口。
- GPIO 编号不等于排针位置；GPIO8～12需在具体板上可用。
- 黑屏先查供电、共地、背光，再核对 SPI。模块标注3V时不要改接5V。
- 画面倒置：将 setRotation(1) 改为 setRotation(3)，再编译上传。
- 花屏可缩短屏幕连线，或降低 SPI 速率后复测。
