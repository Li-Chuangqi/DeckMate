# DeckMate Mac 客户端 0.1.1

Apple Silicon 菜单栏客户端，构建目标 macOS 14.2 及以上；目前实测系统为 macOS 27.2.1。Intel 不在本版范围内。

## 安装与首次使用

1. 将 `DeckMate.app` 放入“应用程序”，打开应用。
2. 按首次使用引导的提示连接设备、设置按键控制权限，并检查音频组件和输入法。
3. 选择已经安装且有已验证适配的语音输入工具。目前只有豆包完成实际适配；其余三款可检测，尚不能当成可用适配选择。
4. 可在“设置 → 通用”（⌘,）中选择登录时启动。关闭窗口后继续在菜单栏运行；选择“退出 DeckMate”结束应用拥有的桥接。

本版内置 Python 3.12、Node 24 和六个 arm64 原生辅助工具，使用应用内的 16 个 Agent 适配依赖文件，不需要 ESP-IDF、Xcode、Homebrew、系统 Python 或系统 Node。

如果旧开发桥接仍在运行，客户端先复用它；“由客户端接管”只会关闭能确认属于同一用户的旧桥接，语音输入进行中不会接管。

## 当前范围

- 默认设备首页、Agent 搜索与实时详情、语音输入及测试框、固件信息、诊断。
- 独立通用／通知／隐私设置与可跳过语音配置的首次使用引导。
- 无设备也可检测独立应用和命令；任务与额度沿用连接服务的数据源，未连接时不生成示例。
- 额度展示各窗口、恢复时间、来源、更新时间和剩余手动重置次数，超过五分钟或恢复时间后隐藏旧百分比。
- 完成提醒在用户开启系统通知后生效，通知不包含任务标题。
- 设备页方屏是布局示意，不是设备实时截图。固件页尚未接入自动下载或刷写。
- USB 优先、已配对蓝牙接管，沿用现有固件协议。
- 读取本机支持的数据源。账号、授权及配对在每台 Mac 上独立处理，不随安装包迁移。
- 未连接设备、未授权、未提供额度时显示实际状态，不填充假数据。
- 诊断导出只包含版本、连接、组件状态和计数，不包含账号凭据、聊天、录音或识别文字。

**现有固件仍通过串口或蓝牙传输音频，所以本版仍需 BlackHole 2ch。** 安装按钮打开 BlackHole 官方下载页面；未嵌入未经验证的安装器。设备改为标准 USB 音频及按键设备的固件属于下一阶段，尚未刷入或验收；设备可连接时再完成实测。

当前包为本地 ad hoc 测试签名，尚未完成 Developer ID 签名及 Apple 公证。它可用于本机开发验证，不能视为已完成新 Mac 的正式分发验收。正式签名后还需在另一台 Apple Silicon Mac 上验证首次安装与权限流程。

## 构建与验证

先用 Xcode 命令行工具编译原生辅助工具，设置 `MACOSX_DEPLOYMENT_TARGET=14.2`；MMKV 源码路径通过 `HACHI_MMKV_SOURCE` 指定。Node 许可证必须为完整的匹配版本，当前 v24.15.0 文件 SHA-256 为 `4573185d56580da2b890ba34a85a409257640f1c5632eade4300137266194d18`。

```sh
python3 tools/build-mac-client.py \
  --python-source /path/to/relocatable-python-3.12 \
  --dependency-python /path/to/python-with-bridge-dependencies \
  --output '/path/to/DeckMate.app'
python3 tools/check-mac-client.py '/path/to/DeckMate.app' --output /path/to/startup-validation.json
```

验证包括导入、完整服务启动、带令牌的本地接口、40 家 Agent 目录、辅助工具检测、正常退出和父进程退出清理。启动测试使用临时用户目录、独立端口及不存在的串口，不连接设备。搬移测试使用干净的 HOME 和只有系统目录的 PATH。

界面可使用 `--no-device --skip-onboarding --capture-pages /path/to/screenshots --exit-after-capture` 在无设备条件下检查。此参数不生成示例额度或任务数据。

## 视觉资源

应用名称为 DeckMate。主图标使用用户确认的立体黑白小精灵拧线造型；菜单栏使用简化头像单色模板图标，跟随系统反色。原图和提示词见 `Assets/`。
