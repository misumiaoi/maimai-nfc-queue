# maimai-nfc-queue

舞萌 NFC 排卡器。C++ 固件负责现场刷卡、队列和墨水屏；Python 服务负责联网同步、网页管理及后续 QQ 通知。

| 包 | 运行位置 | 开发入口 |
| --- | --- | --- |
| `firmware/` | ESP32 | PlatformIO / C++17 |
| `server/`（下一步添加） | 电脑或服务器 | Python |

## 固件开发

用 VS Code / PlatformIO 打开 `firmware/`，或从仓库根目录执行：

```sh
cd firmware
pio run
pio run -t upload
bash test/run.sh
```

硬件、接线与支持的卡片见 [固件说明](firmware/README.md)。本次目录调整不改变刷卡规则、引脚或闪存数据格式。

GitHub CI 从 `firmware/` 运行电脑端逻辑测试和 ESP32 编译。Python 服务会在单独的 PR 中添加，便于分别审核。
