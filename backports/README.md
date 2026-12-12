# 跨分支异常处理

本次按 20 个远端分支的代码版本核对了存储、刷卡、预约、通知和串口异常。主线基准为 `8506ec8`。这里的补丁供尚未进入主线的功能分支使用，主线构建不会执行补丁。

| 分支 | 处理方式 |
| --- | --- |
| `main`、`cursor/system-theme-glass-e9e8`、`cursor/material-design`、`feat/web-admin-prototype`、`cursor/narrow-queue-layout-9585` | 共享固件和网页异常路径。主线已修改，旧版网页另需清理转预约后的退队确认。 |
| `appearance`、`material-design`、`feat/queue-song-preselection`、`feat/web-machine-rounds`、`feat/theme-mode-system` | 共享通知与预约修复。拼机窗口使用多张卡的 ID，保留其原有清理逻辑。 |
| `feat/nfc-machine-rounds`、`feat/nfc-pairing-window` | 两者已有运行时回滚。使用 `nfc-machine-rounds.patch` 补充启动检查和尾号校验，保留旧队列兼容和拼机票号。 |
| `feature/python-admin-console`、`cursor/song-preselect-e96e` | 使用 `python-admin.patch` 校验串口回执 ID，忽略未发送命令的提前回执，允许超时后的有效回执。 |
| `improve-tap-handling`、`refactor/firmware-package` | 前者使用主线固件路径。后者需按 `firmware/` 目录迁移固件修复。 |
| `cursor/active-buzzer-feedback-740f`、`cursor/display-name-45a5` | 保存失败仍可能反馈成功。合入时需将成功蜂鸣移至保存之后，显示名表也需要独立处理回滚。 |
| `feat/queue-hardening`、`fix/reliable-taps-and-storage` | 已有运行时回滚。前者的员工卡与队列共用存储，需单独保留其校验格式。后者已有启动检查，仍需区分键不存在和底层读取错误。 |

## 应用功能分支补丁

在目标分支的干净工作区执行下列对应的一组命令。两份补丁分别在 `9a6ca90` 和 `b63e50d` 上构建或测试，同组另一分支通过了补丁适用性检查。

```sh
git show origin/gpt6.3-shoot:backports/nfc-machine-rounds.patch | git apply --check
git show origin/gpt6.3-shoot:backports/nfc-machine-rounds.patch | git apply
bash test/run.sh
pio run
```

```sh
git show origin/gpt6.3-shoot:backports/python-admin.patch | git apply --check
git show origin/gpt6.3-shoot:backports/python-admin.patch | git apply
PYTHONPATH=server/src python -m pytest server/tests/test_service.py
```
