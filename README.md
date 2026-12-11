# maimai-nfc-queue

面向舞萌（maimai DX）机厅场景的 **NFC 刷卡排队机**与**网页管理原型**。

- **硬件端（ESP32 + PN532 + 4.2" 墨水屏）**：刷一次交通联合卡或固定 UID 卡片加入队尾，已在队列中的卡再刷一次进入 5 秒退队确认；队列保存在 ESP32 内部 NVS 闪存中，断电不丢失。
- **隐私优先**：只读卡片公开卡号或固定 UID，**不写卡、不读余额与乘车记录、不保存完整卡号**——设备内仅保存加盐 64 位 FNV-1a 散列与末尾 6 位字符。
- **网页管理原型（`web/index.html`）**：单文件零构建设计，默认采用 *maimai でらっくす CiRCLE* 主题配色与 Noto Sans 排版，可直接部署至 Cloudflare Pages 或后续内嵌至 ESP32 LittleFS。页头提供 15 套 maimai 历代配色，外观默认跟随系统，也可手动切换亮色或暗色，偏好保存在当前浏览器。

---

## 功能特性

### 1. 硬件端（ESP32 固件，已实现）
- **防误触刷卡判定（`TapGate`）**：
  - 卡片持续贴在读卡器上只算刷一次，必须拿开（连续 3 次轮询无卡）后再次贴卡才算下一次。
  - 同一张卡拿开后 1 秒内再次被读到会被忽略，避免卡片停在感应边缘时重复触发。
- **二次刷卡退队确认（`QueueManager`）**：
  - 队列最多容纳 24 张卡；已在队中的卡首次刷卡后，墨水屏将该行反色提示，**刷新完成后 5 秒内**再刷同一张卡才确认退出（刷新墨水屏的 1~4 秒不计入窗口）。
- **智能尾号去重显示**：
  - 墨水屏默认显示末尾 4 位；当队中出现末 4 位重号时，自动逐位扩长至 5~6 位以便区分。
- **物理管理按钮（GPIO27）**：
  - 按住 **3 秒**，屏幕提示 `RELEASE: REMOVE #1`，松开移除队首。
  - 按住 **10 秒**，屏幕提示 `RELEASE: CLEAR ALL`，松开清空整个队列（如营业前清理前一日残留队列）。
- **低功耗与防残影**：
  - 默认关闭无线并将 CPU 降频至 80 MHz；墨水屏日常使用局部刷新，每 20 次自动整屏刷新清除残影。

### 2. 网页管理控制台原型（`web/index.html`，本地交互模拟）
> 当前为前端原型与交互验证版本，后续将通过 HTTP / WebSocket 与 ESP32 固件及云端服务对接。

- **双视角切换**：支持**管理员工作台**与**玩家看板**（含尾号快速高亮、预计等待查询和预选歌），支持日间晴空与夜场深色模式。
- **多模式排机与实时倒计时**：
  - **两人拼机（4 曲）**：两张不同的卡在同一个 5 秒窗口内刷入后配对共用 1 台机台，默认 14 分钟倒计时。
  - **一人单刷（3 曲）**：独自占用整台机台，默认 10 分钟 3 曲倒计时。
  - **单人 / 双人固定时长包机**：支持立即排队或**预约未来时段**（带日期时间控件与机台冲突检测），按预约时长倒计时。
  - 窗口内第三张卡会显示拦截警示。现场模拟器可选择队中卡片重刷。
  - 等待中的拼机退出一人，搭档留队单刷。已上机的单刷玩家可在窗口内邀请新卡或等待中的玩家加入同一台机，从头开始双人倒计时。任何一位上机玩家确认刷退后，本轮所有人一起离队，下一组从完整时间开始。
  - 队列中每位玩家的预计等待时间会结合前方各机台实时剩余倒计时动态推算。
- **队列预选歌**：从队列条目打开，单刷选 3 首，已配对的两人按 1P、2P、1P、2P 轮流选 4 首。歌单跟随同一组玩家上机，换搭档或退出时清除，选歌数据仅保存在当前页面内。
  - 支持曲名和曲师搜索，以及六大分类、绿黄红紫白难度、精确等级的组合筛选。按难度或等级筛选时可选中具体的标准谱或 DX 谱；随机抽歌只从当前筛选下尚未选过的歌曲中抽取。
  - 已选歌曲可长按右侧手柄拖动，或用键盘上下键改序。单人插入目标位置，双人交换两首歌的位置，出曲轮次仍按 1P、2P、1P、2P 排列。
  - 搜索结果中的歌曲点一次选中、再点一次取消。也可直接点上方已选歌曲取消，剩余曲目的相对顺序与谱面选择保留。
- **4.2" 墨水屏实时镜像**：实时复刻 `QueueDisplay` 黑白排版，内置现场刷卡模拟器方便脱离硬件测试。
- **微信通知推送预留接口（`WeChatNotifier`）**：预留标准 JSON Webhook 接口（默认相对路径 `./api/notify/wechat`，兼容子路径挂载），加入、退出和轮到上机可独立开启，支持模拟报文预览与真实发包切换，可对接 Cloudflare Pages Functions / 企业微信群机器人 / 第三方微信推送网关。

---

## 支持的卡片类型

| 卡片类型 | 识别方式 | 屏幕显示 | 说明 |
| :--- | :--- | :--- | :--- |
| **交通联合卡**（实体卡 / Apple Pay / 手机钱包） | 读取 T-Union（JT/T 978）电子钱包应用 FCI 中的公开卡号 | 卡号末 4~6 位数字 | iPhone 需将该卡设为**快捷交通卡**，否则读到随机 UID 会提示 `UNSUPPORTED CARD` |
| **固定 UID 的 ISO14443A 卡**（Mifare 规格 Aime 卡、门禁卡等） | 读不出交通联合卡号时，回退至固定 UID 加盐散列 | UID 末 4~6 位十六进制 | 首字节为 `0x08` 的 4 字节随机 UID 会被拒绝 |
| **FeliCa**（Amusement IC、部分 Aime 卡） | 暂不支持 | — | 当前使用的 `Adafruit PN532` 库无 FeliCa 接口，后续需更换读卡库 |

---

## 硬件清单与接线

### 硬件物料
- **主控**：ESP32 DevKit
- **NFC 读卡器**：PN532 模块（请将模块上的拨码开关拨到 **I2C** 模式）
- **显示屏**：4.2 寸黑白墨水屏（Waveshare 4.2" V2 / GoodDisplay `GDEY042T81`）
  - *注：旧批次（SSD1683 之前）屏幕请将 `src/QueueDisplay.cpp` 中的 `PanelDriver` 替换为 `GxEPD2_420`。*
- **管理按钮**：轻触开关 × 1

### 引脚接线（定义见 `src/config.h`）

| 外设 | 接口 | 引脚映射（ESP32 GPIO） |
| :--- | :--- | :--- |
| **4.2" 墨水屏** | SPI | `SCK=18` · `MOSI=23` · `CS=5` · `DC=17` · `RST=16` · `BUSY=4` |
| **PN532 读卡器** | I2C | `SDA=21` · `SCL=22` · `IRQ=25` · `RST=26` |
| **管理按钮** | GPIO（内部上拉） | `GPIO27` → 按钮 → `GND` |

---

## 目录结构

```text
.
├── platformio.ini            # PlatformIO 构建与依赖配置（ESP32 / Arduino）
├── src/
│   ├── main.cpp              # 主循环：刷卡轮询、按钮检测、持久化与刷屏调度
│   ├── config.h              # 引脚定义、机台数、确认窗口、防抖与刷新参数
│   ├── CardReader.{h,cpp}    # PN532 I2C 读卡封装（优先 T-Union，回退固定 UID）
│   ├── TUnion.{h,cpp}        # 交通联合卡只读 APDU 与 BER-TLV 卡号解析（无硬件依赖）
│   ├── CardId.{h,cpp}        # 加盐 64 位 FNV-1a 散列与尾号提取（无硬件依赖）
│   ├── TapGate.h             # 贴卡防连刷与边缘抖动冷却状态机（无硬件依赖）
│   ├── QueueManager.{h,cpp}  # 核心队列规则、去重标签与二进制序列化（无硬件依赖）
│   ├── QueueStorage.{h,cpp}  # 基于 ESP32 Preferences (NVS) 的盐与队列持久化
│   └── QueueDisplay.{h,cpp}  # 4.2" 墨水屏排版与局刷/整刷控制
├── test/
│   ├── test_logic.cpp        # 不依赖硬件的核心逻辑单元测试
│   └── run.sh                # 本地 g++ 编译并运行单元测试
├── web/
│   └── index.html            # 独立单文件网页管理原型（零构建、可直接部署）
└── .github/workflows/ci.yml  # GitHub Actions：自动跑逻辑测试 + 编译 ESP32 固件
```

---

## 开发、测试与部署

### 1. ESP32 固件构建与烧录
需要安装 [PlatformIO](https://platformio.org/)：

```bash
# 编译固件
pio run

# 烧录到 ESP32
pio run -t upload
```

### 2. 本地逻辑测试（无需硬件）
卡号解析（`TUnion`）、身份散列（`CardId`）、防连刷状态机（`TapGate`）和队列逻辑（`QueueManager`）均与 Arduino 解耦，可直接在电脑上编译测试：

```bash
bash test/run.sh
```

推送到 GitHub 后，`.github/workflows/ci.yml` 会自动执行上述单元测试并编译 ESP32 固件。

### 3. 网页原型预览与 Cloudflare Pages 部署
- **本地预览**：直接用浏览器打开 `web/index.html` 即可体验全部交互。
- **更新曲库**：下载 [SaltMeta 的分地区元数据](https://meta.salt.realtvop.top/meta.next.unformatted.json)，再运行 `python3 tools/update-song-catalog.py /path/to/meta.next.unformatted.json`。脚本把国服标准谱和 DX 谱的曲名、曲师、分类及等级写入单文件页面，可离线搜索。封面按曲目编号从 [SaltMeta](https://github.com/realtvop/SaltMeta) 加载。
- **Cloudflare Pages 线上部署**：
  1. 在 Cloudflare Dashboard 选择 **Workers & Pages → Pages → Connect to Git** 关联本仓库。
  2. **Framework preset** 选 `None`，**Build command** 留空，**Build output directory** 填 `web`。
  3. 如需挂载到已有主域名的子路径（例如 `example.com/maimainfcqueue`），可通过 Cloudflare Worker Route 剥离前缀并反代至生成的 `*.pages.dev` 地址。

---

## 后续计划

- [ ] 将 `web/index.html` 的多模式排机与配置协议对接至 ESP32（本机 Wi-Fi Web 服务 / 云端 WebSocket）
- [ ] 使用 Cloudflare Pages Functions 实现 `./api/notify/wechat` 微信推送中转后端
- [ ] 替换 NFC 驱动库以支持 FeliCa（Amusement IC / 日版 Aime 卡）
