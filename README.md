# maimai-nfc-queue

用 NFC 卡排队的舞萌现场排卡器，带 Python 管理服务与中文网页。

| 包 | 运行位置 | 职责 |
| --- | --- | --- |
| [firmware/](firmware/README.md) | ESP32 / C++17 / PlatformIO | 读卡、现场队列、NVS、墨水屏、串口同步和执行管理操作 |
| [server/](server/README.md) | 电脑 / Python 3.11+ | FastAPI、SQLite 队列镜像、USB 串口连接、管理网页 |

ESP32 是队列唯一修改来源。电脑关闭或连接断开后，现场刷卡器仍可独立排卡；网页明确标记离线并暂停远程操作。

## 固件

用 VS Code / PlatformIO 打开 firmware/，或执行：

~~~sh
cd firmware
pio run
pio run -t upload
bash test/run.sh
~~~

接线、卡片支持、按钮手势见 [固件说明](firmware/README.md)。

## 管理网页

~~~sh
python -m venv .venv
# 激活虚拟环境后
python -m pip install -e './server[test]'
~~~

设置 MAIMAI_ADMIN_TOKEN 为自己生成的随机密钥，再设置 MAIMAI_SERIAL_PORT 为设备串口，运行 maimai-queue。浏览器打开 http://127.0.0.1:3000。

没有硬件时可设置 MAIMAI_DEMO=1，使用明确标记的模拟设备体验网页。真实与模拟模式互斥。Windows / macOS / Linux 完整命令见 [服务说明](server/README.md)。

管理页支持登录、全部队列查看、设备状态、移除队首、二次确认清空、操作记录，以及上机前的本局选曲。单人连续选 3 首；双人轮流，一次一首，共 4 首，顺序是玩家 A、玩家 B、玩家 A、玩家 B。曲目搜索使用国服曲库的精简索引，来自 [misumiaoi/maimaiDX-CN-songs-database](https://github.com/misumiaoi/maimaiDX-CN-songs-database)（上游 [CrazyKidCN/maimaiDX-CN-songs-database](https://github.com/CrazyKidCN/maimaiDX-CN-songs-database) 的 `maidata.json`）。封面和完整数据库不放进本仓库。选曲只保存在管理页，不会改动排卡器里的队列。命令提交不代表成功，只有设备保存并确认后才显示“已执行”。目前先通过 USB 打通，不要求机厅 Wi-Fi。

[通信协议与实机验收](docs/protocol.md)。QQ 推送、无线联网、个人账号权限以及按局推进规则留在后续版本，不在本版假装已接入。

## 验证

GitHub Actions 运行原有固件逻辑测试、远程命令及存储失败回归、ESP32 编译、Python API/存储测试与 Chromium 桌面/手机流程测试。网页截图保存在 CI 的 admin-ui-screenshots artifact。实体读卡、屏幕刷新与断电恢复仍需实机验收。
