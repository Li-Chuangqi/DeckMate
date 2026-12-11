# HachimoDock — ESP32-S3-Touch-AMOLED-2.16

0.6.4：主页、额度页和任务页始终显示固定四键“语音｜首页｜额度｜任务”，只高亮当前导航，不隐藏或替换入口。语音准备、结束状态在同一按钮显示；页头完成数量一致，空任务显示“暂无任务记录”。

2026-12-09：主机语音适配升级为 **0.6.2-input-source**，固件 0.6.4 固定四个底部入口。语音键自动切换/启动豆包、开启语音、读取实际快捷键并确认收音。默认检测四款，本机仅豆包已安装并实测。详见 [自动语音输入说明](tools/macos/README.md)。

> 2026-12-08：本机已运行 **0.6.4-fixed-navigation**。480×480 方屏、大字体、40 家 Agent 目录与动态列表和额度下划线保持。USB 或蓝牙连接时豆包自动选择 ESP32 麦克风；屏幕键点击开始/结束，实体 KEY3 按住/松开，匹配豆包实际语音快捷键。已验证 USB 优先、实际拔线蓝牙接管及 USB 接回断开蓝牙；0.5.7 蓝牙音频连续 30 秒检查通过，发送重试、队列与编码错误均为零。文字输入等待用户验收。详见 [豆包 Fn 说明](tools/macos/README.md)。

面向微雪 **16MB Flash / 8MB Octal PSRAM** 的 S3 适配分支，基于上游 v0.1.282。当前版本 `0.6.4-fixed-navigation`。设备界面保留黑底白字。

本版本使用独立的电脑端桥接和控制台。原版 Hachimodock 桌面应用不能和桥接器同时占用同一串口。当前支持范围不等于原 P4 全部功能：下方列出组件及无线的具体边界，实机结果以验证报告为准。

## 使用

1. 连接 USB，双击 `start-codex-bridge.command`。它启动常驻桥接并打开本机控制台；断开后自动重试。无需保持启动终端打开。
2. 首页显示时间、已打开 Agent 的任务和额度进度下划线；底部为“语音输入”和“任务列表”，点击右上角连接图标进入设置（电脑 / 蓝牙，同尺寸线性图标）。
3. 先点击任意 Agent 的输入框，再点设备“语音输入”开始、再次点击结束；或按住实体 KEY3 说话，松开结束。设备匹配豆包当前语音快捷键，发送由用户确认。
4. 双击 `stop-codex-bridge.command` 停止桥接。进程仅在本机本次登录期间常驻，未添加开机启动项。

串口默认 `/dev/cu.usbmodem1101`；改变时，在终端给启动脚本传入实际端口。桥接先核对完整板型和 S3 身份，等待音频初始化，再启用操作。固件约需数秒启动，首次 hello 可能早于音频就绪。

## 当前打开的 Agent

目录已扩展到 40 家，图标全部统一为白底黑色居中主体。完整范围、专用适配和待接入来源见 [Agent 对接清单](tools/agents/README.md)。Mac 本地工具读取应用 Bundle ID 及准确的可执行文件名，每三秒同步一次；关闭的应用从中间列表隐藏，正在执行/等待确认的优先，超过三家可上下滑动。一到两家时自动利用剩余高度。识别失败显示等待应用状态，避免把失败误报成全部关闭。橙色小点仍只来自真实工作状态，打开应用不会自动点亮。

Codex、Claude 使用已有本地日志监测，WorkBuddy 使用本地 Hook，Grok 使用本地缓存，DeepSeek Harness 复用已有认证状态接口。Muse 在没有任务事件时显示已打开，不推测任务进度；也可通过本机事件接口接入。

## 网络、蓝牙与组件

- **Wi-Fi**：在本机控制台通过 USB 填写 2.4GHz 网络和密码，连接后点“配对此电脑”。配对密钥仅保存在设备 NVS 和本机私有配置中；局域网使用双向认证、会话密钥、AES-256-GCM 及有序记录。桥接在 USB 和蓝牙不可用时尝试已配对的局域网地址。当前没有自动发现；设备 IP 改变时，通过 USB 更新配对信息。
- **蓝牙**：桥接默认使用 `--transport auto`。USB 心跳有效时断开蓝牙并停止广播；USB 不可用时通过加密 GATT 接管状态、语音键和板载麦克风。首次用 USB 固定设备身份，再在 Mac 配对框输入屏幕上的六位码。USB 接回后，桥接核对设备身份及绑定 ACK，才释放蓝牙。当前 KEY3 在非游戏页面作为 Fn 语音键；游戏运行时保留游戏输入。蓝牙采用本地桥接，不作为系统蓝牙耳机。
- **组件**：复用上游 Hachi WASM 解释器、导入白名单和执行额度。内置成语笺、消星星、今天吃点什么、2048、模拟琴键、中国象棋；适配圆屏触控、KEY3 A 键、存档及音调。可安装、更新和删除兼容的 `.clawpkg`；校验大小、路径、SHA-256 和运行时，语音期间拒绝安装。
- **兼容边界**：P4 声明式 PetUI、专属 3D 图形、网络服务、桌面扩展及音频采样资源包尚未完整移植。不能把“支持 WASM 组件”理解为全部 P4 组件兼容。未实现 P4 OTA、H.264 解码或原客户端完整替换。

0.3.3 已实机验证六个组件和安装/删除、蓝牙初始化及实际广播、蓝牙开启时的双工音频计数与AEC。Wi-Fi 实际入网、局域网实际传输、蓝牙电脑配对、物理听感和触控需要在对应环境验收；未有报告支持的项目不能视为已通过。

## 语音和隐私

默认使用豆包输入法的全局 Fn 语音输入。USB 或蓝牙连接时，ES7210 板载麦克风经本地 BlackHole 2ch 保持就绪，Fn 决定豆包的识别和文字输入。桥接不保存录音、不读取草稿、不操作剪贴板、不发送回车。连接结束时恢复豆包原麦克风，Mac 默认输入/输出设备不变。

构建、依赖、按键语义和恢复记录见 [豆包 Fn 说明](tools/macos/README.md)。设备两秒无主机保活自动停止。控制台只监听 `127.0.0.1:21347`，使用独立本机令牌。

旧豆包语音助手仅在显式选择 `voiceMode=legacy_cloud` 时启用。原有密钥保留于本机私有配置，未进入源码、固件或分发包。

## 构建和验证

现有本机工具链：ESP-IDF v6.0.1，Python 3.12。保持其他 Muse 工程及全局 SDK 不变。

```sh
source /path/to/esp-idf/export.sh
# 初次准备，组件缓存只读；不要覆盖已有适配目录。
python3 firmware-s3/tools/prepare_deps.py --cache /path/to/managed_components
python3 firmware-s3/tools/fetch_audio_deps.py
python3 firmware-s3/tools/fetch_wamr.py
python3 firmware-s3/tools/prepare_assets.py
bash firmware-s3/build.sh
bash firmware-s3/tools/test.sh
```

依赖版本和来源分别记录在准备脚本、`components/source-provenance.json` 和下载校验记录中；自有适配代码位于可跟踪的 `ports/`。LVGL 元数据、WASM 池及帧缓冲使用 PSRAM，显示 DMA、音频实时缓冲保留内部 SRAM；UI 和 WASM 运行在同一个注册的 pthread，避免 ESP-IDF 的 pthread 身份断言。音频采用独立实时 I/O 泵和 DSP 任务，按帧配对参考；60 秒持续测试没有参考积压、codec 错误或超过 20ms 的 DSP 帧。

主机检查包含 C ASan/UBSan、58 项 Node 测试及 69 项 Python 测试，覆盖语音与 Fn 生命周期、麦克风恢复、局域网认证/篡改/重放和组件包校验。当前实机验证与验收边界见 [豆包 Fn 说明](tools/macos/README.md)。历史服务报告只代表各自版本已验证的项目。

实际偏移使用 `build/flasher_args.json`。app 分区为 0x10000 / 4MB；storage 为 0x410000 / 剩余空间。仅应用 BIN 不包含素材。固件不自动擦除 NVS，不在挂载失败时格式化。

## 备份和许可

原设备完整 16MB 备份位于 `/path/to/local-user/muse-esp32/backups/hachimodock-before-s3-20261201/`，已与设备摘要核验。新增模块前的音频版应用另备份在 `/path/to/local-user/muse-esp32/backups/hachimodock-before-services-20261201/audio-app-4mb.bin`，SHA-256 为 `dcdbc415629dec51c63ab49af5b08e35faa90ca4700da4be41f67a61d4db1d77`。完整 Flash 备份可能含配置，不能打入公开分发包。

继承根目录 LICENSE、THIRD_PARTY_NOTICES.md 及原素材、MiSans、驱动许可。`ports/s3_hid_gap` 基于 ESP-IDF 官方 HID 示例（CC0/Unlicense）；本修改版不是官方发行版。
