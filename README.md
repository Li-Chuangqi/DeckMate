# DeckMate

<img src="firmware-s3/mac-client/Assets/deckmate-mascot-3d-v2.png" alt="DeckMate 黑白立体小精灵，双手拧起两根线" width="180">

连接桌面 Agent 与 ESP32 方屏的设备面板和原生 Mac 客户端。

DeckMate 面向 Waveshare **ESP32-S3-Touch-AMOLED-2.16 / 480 × 480**，在设备上显示时间、可读取的 Agent 任务和额度，并通过板载麦克风调用计算机输入法。Mac 客户端仅支持 Apple Silicon，构建目标为 macOS 14.2 及以上。

## 当前功能

- 原生菜单栏客户端，单色精灵头像自动适配深浅背景。
- 设备首页、Agent 搜索与详情、语音输入测试、固件信息和诊断。
- 独立通用、通知、隐私设置，以及可跳过语音配置的首次引导。
- 40 家 Agent 目录；分别显示应用打开、任务和额度状态，不从“应用已打开”推测“任务进行中”。
- 可读取的额度窗口、恢复时间、来源、更新时间及剩余手动重置次数。未提供的额度不会显示为 0%，过期百分比会隐藏。
- USB 优先、已配对蓝牙接管；包含现有局域网协议实现及其测试，实际使用需要另行配对和验收。
- 语音键检查所选输入法、语音开关与实际快捷键。目前豆包已完成本机适配；微信、网易叭哥说、Typeless 可检测，适配仍待验证。

Mac 客户端版本为 **0.1.1**，固件源码版本为 **0.6.5-smooth-scroll**。设备页中的屏幕为布局示意，不是实时截图。

## 使用与边界

将构建后的 `DeckMate.app` 放入应用程序，按首次引导连接设备。设置入口在菜单栏菜单或 **⌘,**；关闭窗口后仍在后台运行，退出应用会停止其拥有的桥接。

当前固件仍以 USB 串口／蓝牙传输音频，需要 **BlackHole 2ch**；标准 USB 麦克风＋按键固件仍待硬件联调。固件页目前不提供自动下载或一键刷写。本地测试包尚未完成 Developer ID 签名和 Apple 公证，另一台 Mac 的首次安装和权限流程仍需验收。

账号授权、输入法权限和设备配对在每台 Mac 上独立完成，不随源码迁移。应用不保存设备录音或语音测试文字；语音识别服务由所选输入工具提供。

## 目录

```text
firmware-s3/
  mac-client/     原生 SwiftUI / AppKit 客户端和图标原图
  main/          ESP32-S3 固件与方屏界面
  tools/         本机桥接、Agent 采集、构建和诊断工具
  tests/         固件状态、传输、输入法和本机服务测试
  ports/         固件依赖适配代码
  design/        Mac 客户端交互设计原型
firmware/        S3 所需的上游音频、字体及 WAMR 准备支持文件
pc/              所需上游 Agent 适配及内置组件／动画素材
licenses/        保留的上游和第三方许可
SOURCE-PROVENANCE.json  源码来源及引入快照
```

这里只包含 DeckMate 所需的代码及上游依赖片段，不是完整 HachimoDock P4 桌面应用。

## 开发

Mac 构建需要 Xcode 命令行工具、可搬移 Python 3.12、Node 24.15.0 和构建阶段使用的 Python 依赖；这些运行环境会被打入最终应用，最终用户无需自行安装开发环境。

```sh
python3.12 -m venv .venv
.venv/bin/pip install -r requirements-host.txt
# 编译 arm64 原生辅助工具；MMKV 源码会按固定摘要准备。
bash firmware-s3/tools/build-macos-tools.sh
# 准备匹配 Node v24.15.0 的完整许可证。
mkdir -p firmware-s3/build/mac-client/licenses
cp licenses/Node-v24.15.0-LICENSE.txt firmware-s3/build/mac-client/licenses/Node-LICENSE.txt
.venv/bin/python firmware-s3/tools/build-mac-client.py \
  --python-source /path/to/relocatable-python-3.12 \
  --dependency-python "$PWD/.venv/bin/python" \
  --node /path/to/node-24 \
  --output "$PWD/dist/DeckMate.app"
```

详细步骤和验证方法见 [Mac 客户端说明](firmware-s3/mac-client/README.md)、[输入法与音频说明](firmware-s3/tools/macos/README.md) 和 [S3 固件说明](firmware-s3/README.md)。固件开发使用 ESP-IDF 6.0.1；组件缓存和依赖下载步骤见固件说明。

```sh
# 需要先按固件说明准备 components；其中 C 状态测试使用固定版本 cJSON。
bash firmware-s3/tools/test.sh
# 检查最终安装包独立启动、接口、退出及父进程退出清理；不会连接硬件。
.venv/bin/python firmware-s3/tools/check-mac-client.py \
  "$PWD/dist/DeckMate.app" --output /tmp/deckmate-startup-validation.json
```

拉取请求和推送到 `main` 时，GitHub Actions 会在 Ubuntu 上运行主机测试，见 [`.github/workflows/host-tests.yml`](.github/workflows/host-tests.yml)。该工作流只读取仓库内容，不构建 ESP-IDF 固件，也不构建、签名或公证 Mac 客户端。未能在 Linux CI 运行的项目会在工作流日志中列出。

本仓库不包含本机账号、凭据、配对文件、录音、Flash 备份、日志或开发构建产物。

## 来源与许可

基于 [HachimoDock](https://github.com/ai-maker-lab/HachimoDock) 的 S3 适配及后续 DeckMate 修改，保留上游署名、许可证和第三方通知。具体快照见 [SOURCE-PROVENANCE.json](SOURCE-PROVENANCE.json)。

**本仓库不是 MIT / Apache 开源授权，也不宣称为上游官方发行。** 上游自有部分按根目录 [LICENSE](LICENSE) 的非商业、源码可见条款提供；第三方代码、字体、驱动和素材继续遵循各自许可，见 [THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md) 和 `licenses/`。本次导出不重新授予上游作品权利。
