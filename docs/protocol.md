# 串口同步协议 v1

第一版选择 USB 串口，115200 baud，UTF-8 / ASCII 换行分帧。ESP32 是队列唯一修改来源；Python 镜像不能代替现场设备修改队列。开机日志和屏幕调试日志不属于协议，Python 仅处理以 MQ 加空格开头的行。

## 状态：设备 → Python

~~~json
{"type":"state","boot":"0123456789abcdef","revision":7,"uptime_ms":12000,"ready":true,"entries":["1234","5678"]}
~~~

实际串口行前加 MQ 和一个空格。每次成功保存队列后及每秒空闲心跳发送。entries 是最多 24 个、4–6 位十进制或十六进制显示尾号，不上传完整卡号、UID、hash 或设备盐。

boot 是每次启动随机生成的 16 位十六进制标识，revision 是本次启动内成功保存修改的递增计数，uptime_ms 为设备 millis()。重启恢复旧队列时仍生成新 boot，旧命令失效。ready=false 时只能查看，不能管理。

屏幕刷新与现场长按按钮仍同步阻塞；超过三秒无状态时网页按离线处理，因此不会在旧快照上继续发出管理请求。

## 管理：Python → 设备

~~~text
MQCMD <32位命令ID> <16位boot> <revision> <deadline_ms> <remove_head或clear>
~~~

deadline_ms = 最近状态 uptime_ms + 5000（按 uint32 回绕）。设备要求剩余时间在 1–5000ms 内，并检查 boot、revision、ready 和没有正在退出确认。参数长度受限，超长/格式错误的帧会丢弃。

操作成功保存后才增加 revision；保存失败回退本次内存修改，屏幕显示 STORAGE ERROR，并暂停现场修改。NVS 队列格式保留原有 Q1 编码，启动时检查存储打开和盐值写入失败。

## 确认：设备 → Python

~~~json
{"type":"ack","id":"0123456789abcdef0123456789abcdef","status":"succeeded","reason":""}
~~~

同样加 MQ 空格前缀。status 为 succeeded / rejected。常见拒绝原因：stale_queue、expired、device_not_ready、confirmation_in_progress、queue_empty、storage_error。

每次只允许一个待处理管理请求，Python 每秒最多重发一次同一命令。ESP32 缓存最近命令的结果，ACK 丢失后的重试不再执行。发生其他队列变化时，revision 同样阻止旧命令再次执行。设备重启由 boot 阻止重放。

五秒内未发出的请求记 expired，已发送但未确认记 unknown；后者不能当成执行失败，设备可能已保存而 ACK 丢失。迟到 ACK 可以将 unknown 解析为最终结果。网页队列只随设备状态变化。

## Python API

- POST /api/login：JSON token，校验管理员密钥，创建 8 小时 HttpOnly、SameSite=Strict 会话。
- POST /api/logout：注销会话。
- GET /api/state：授权后读取队列、在线状态、最近管理记录、是否模拟模式。
- POST /api/commands：action、boot、revision，返回 202 queued，只代表接收。
- POST 请求要求 X-Requested-With: maimai-admin。服务不开放跨域访问。

SQLite 持久化最后队列与命令记录，服务重启后必须收到新心跳才能重新显示在线。串口是设备信任边界，不提供未认证的网络设备写入端点。未来 Wi-Fi/MQTT 适配必须增加设备身份认证，不能直接将本串口入口公开。

## 实机审核

- 两张真实卡刷入后，网页尾号与屏幕顺序一致。
- 网页移除队首后，设备保存并更新屏幕，网页最终显示“已执行”。
- 连续点击、断线重连、设备重启，不能让旧请求再次移除下一个人。
- 现场刷卡与网页确认同时发生时，旧 revision 请求被拒绝。
- 拔线保留最后队列，显示离线并禁用管理；恢复后自动同步。
- 现场长按按钮后，网页版本和队列随之变化。
- 清空需要输入“清空”；断电重启仍维持真实设备保存的队列。
- 通过故障注入模拟 NVS 失败时不确认成功，设备暂停修改。

模拟模式和自动化测试不能验证 PN532、墨水屏、USB 电气连接及真实断电行为。
