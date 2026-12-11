# Python 服务与管理网页

Python 3.11+，推荐 3.12。FastAPI 提供 API 和静态管理页，SQLite 保存最后队列与操作记录，pyserial 连接 ESP32。无需 Node.js 前端构建步骤。

## 安装

从仓库根目录执行：

~~~sh
python -m venv .venv
# Windows PowerShell
.venv\Scripts\Activate.ps1
# macOS / Linux 改用 source .venv/bin/activate
python -m pip install -e './server[test]'
~~~

先生成自己的密钥：运行 python -c "import secrets; print(secrets.token_urlsafe(32))"，将结果保存到自己的环境变量，勿提交仓库。

## 无硬件演示

PowerShell：

~~~powershell
$env:MAIMAI_ADMIN_TOKEN = "替换为你生成的随机密钥"
$env:MAIMAI_DEMO = "1"
$env:MAIMAI_DB = "demo.sqlite3"
maimai-queue
~~~

macOS / Linux：

~~~sh
export MAIMAI_ADMIN_TOKEN='替换为你生成的随机密钥'
export MAIMAI_DEMO=1
export MAIMAI_DB=demo.sqlite3
maimai-queue
~~~

浏览器打开 http://127.0.0.1:3000，用相同密钥登录。黄色提示明确标记模拟设备。可以演示移除、清空和操作记录；不会连接真实硬件或发送 QQ 消息。重启演示设备会重置演示队列。

## 连接真实设备

先烧录本分支的 firmware 固件。关闭 PlatformIO 串口监视器，避免两个程序占用同一串口。

PowerShell：

~~~powershell
Remove-Item Env:MAIMAI_DEMO -ErrorAction SilentlyContinue
$env:MAIMAI_SERIAL_PORT = "COM3"
$env:MAIMAI_DB = "queue.sqlite3"
maimai-queue
~~~

macOS / Linux：

~~~sh
unset MAIMAI_DEMO
export MAIMAI_SERIAL_PORT=/dev/ttyUSB0
# macOS 通常类似 /dev/cu.usbserial-xxxx，按实际串口调整
export MAIMAI_DB=queue.sqlite3
maimai-queue
~~~

保留前面设置的 MAIMAI_ADMIN_TOKEN。Windows 可以从设备管理器查 COM 号；Linux 需要当前用户具有串口访问权限。

同一时刻只运行一个服务进程连接这台设备，不使用多个 uvicorn worker。拔线后保留最后队列并禁用管理；重新连接后自动重试。部分开发板打开串口时会重启，队列由 ESP32 NVS 恢复。

## 网页功能

- 登录与退出，密钥不存入浏览器 localStorage。
- 排卡总览：全部 24 个位置、卡片尾号、优先上机标记、在线状态。
- 移除队首、清空队列（输入“清空”二次确认）。
- 设备启动标识、队列版本、最近同步时间、最近 30 条管理记录。
- 提交只显示等待确认，不会在网页本地提前修改队列。
- 未收到确认显示“结果未确认”，不是成功也不是确定失败。
- 队列变化、设备重启、过期、退出确认进行中会拒绝旧管理请求。
- 本局选曲：排卡总览可以打开选曲页。单人一次选满 3 首；双人必须交替，当前只允许轮到的那一位选歌，顺序为 A、B、A、B，共 4 首。选满前不能跳着填。切换模式会清空已选歌曲。选曲保存在服务端，刷新后还在，但不会发给 ESP32，也不会改队列。

## 曲库

搜索用的歌曲来自 [misumiaoi/maimaiDX-CN-songs-database](https://github.com/misumiaoi/maimaiDX-CN-songs-database)，即 [CrazyKidCN/maimaiDX-CN-songs-database](https://github.com/CrazyKidCN/maimaiDX-CN-songs-database) 的副本。当前索引对应 `maidata.json` 提交 `f4b416f951ad327faee7d8eca9fdb661807078a2`，版本 Ver.CN1.56-F（2026-11-13），1306 首。仓库里只提交歌名、曲师、分类、版本和 MASTER / Re:MASTER 等级的精简索引，不提交封面目录或完整 `maidata.json`。

更新索引时，在本机另存那份 `maidata.json`，然后执行：

~~~sh
python server/scripts/build_song_index.py /path/to/maidata.json
~~~

## 配置

| 变量 | 默认/用途 |
| --- | --- |
| MAIMAI_ADMIN_TOKEN | 必填，至少 16 字符；建议生成 32 字节随机密钥 |
| MAIMAI_SERIAL_PORT | 留空时只显示离线状态；与模拟模式互斥 |
| MAIMAI_DEMO | 1 开启模拟设备 |
| MAIMAI_DB | queue.sqlite3 |
| MAIMAI_HOST | 127.0.0.1，仅本机访问 |
| MAIMAI_PORT | 3000 |
| MAIMAI_SECURE_COOKIE | HTTPS 对外服务时设为 1 |

若需要同一局域网的手机访问，设置 MAIMAI_HOST=0.0.0.0 并开放对应防火墙端口。对公网提供服务前配置 HTTPS 反向代理并开启 Secure Cookie；不将无 HTTPS 的开发服务直接暴露到公网。当前是单设备、共享管理密钥版本，还没有个人账号和权限分级。

## 测试

~~~sh
python -m pytest server/tests/test_service.py -v
python -m playwright install chromium
# PowerShell 用 $env:RUN_BROWSER_TESTS = "1" 后执行 pytest
RUN_BROWSER_TESTS=1 python -m pytest server/tests/test_browser.py -v
~~~

GitHub CI 会编译固件、运行 C++ 与 Python 测试，并用 Chromium 检查桌面与手机管理流程，截图保存在 admin-ui-screenshots artifact。

QQ 机器人与无线接入未在本版实现；先验证串口同步和设备执行确认，后续复用 Python 层的队列镜像与事件。
