# Agent Deck · macOS 客户端设计 V1

设计目标：在新 Mac 上完成必要的首次设置，此后设备连接、Agent 同步和语音准备在后台完成；用户按需打开窗口查看或处理问题。

本目录是 **HTML/CSS/JavaScript 可交互设计原型**。所有设备、Agent、额度、任务和权限状态均为示例；不读取本机状态，不连接桥接，不调用麦克风或系统授权接口，不执行安装、升级或额度重置。它不是已实现的原生客户端。展示名称暂定为 Agent Deck。

## 预览

直接打开 `index.html` 即可使用，也可以运行：

```sh
python3 -m http.server 43127 --bind 127.0.0.1 --directory design/macos-client
```

打开 <http://127.0.0.1:43127>。

页面外的“连接场景”和“首次使用”属于设计评审工具，不进入正式产品界面。可切换 USB、蓝牙接管、设备离线与额度过期场景。主窗口可收起、重新打开，侧边栏可折叠；菜单栏菜单、Agent 详情、输入工具检测说明、语音测试演示、设置分类、首次使用流程和诊断示例均可交互。

## 信息架构

```text
Agent Deck
├─ 菜单栏菜单：连接状态、打开窗口、语音入口、设置、退出
├─ 主窗口
│  ├─ 设备：连接、设备信息、Agent/语音准备、蓝牙接管
│  ├─ Agent：已安装/已打开、任务、额度窗口、数据来源
│  ├─ 语音输入：输入工具、当前输入源、实际快捷键、使用准备、测试
│  ├─ 固件更新：当前版本、更新通道、恢复说明
│  └─ 诊断：检查结果、恢复入口、必要事件、诊断导出
├─ 设置窗口（应用菜单，⌘,）：通用、通知、隐私
└─ 首次使用：连接设备 → 检测 Agent → 按需设置语音
```

常规窗口以当前状态与操作为主；通用偏好单独放在设置窗口。语音是独立的任务区，不放进底部导航。菜单栏入口使用短菜单，不复制一份设备仪表板。

### 常规与紧凑布局

```text
常规窗口                         紧凑预览
┌────────┬──────────────────┐    ┌────────────────────┐
│ 导航   │ 页面标题 / 操作  │    │ 导航开关 / 页面标题 │
│        │ 设备 / 当前状态  │    │ 主要状态            │
│        │ 相关设置 / 详情  │    │ 信息依次堆叠        │
└────────┴──────────────────┘    └────────────────────┘
```

常规设计窗口为 1060 × 710，侧边栏 188。正式 Mac 窗口建议最小约 760 × 560，内容垂直滚动。更窄的浏览器预览使用折叠侧边栏与单列内容，它用于评审可达性，不意味着提供 iPhone 应用。

## 设计取舍

- 视觉焦点是设备本身的黑色方屏。系统控件、分组列表和文字保持安静，延续硬件上单色有框的 Agent 图标。
- 设备屏幕是布局示意，不是实时截图，也不代表已经改变硬件导航。
- 任务、应用打开状态、额度来源分开表达。未提供额度不显示为 0%，缓存过期时隐藏旧百分比。重置次数只读，不提供默认执行重置的操作。
- Agent 详情保留额度窗口、来源、更新时间、恢复时间和手动重置剩余次数。示例列表仅包含 5 家，不代表这 5 家都具备完整额度适配。
- 语音页区分输入法已安装、当前输入源、语音开关、实际快捷键、麦克风路由与设置状态。未安装或未验证适配的输入工具不能直接启用。
- 首次使用可以先完成设备同步，语音、系统通知和登录启动按需设置。没有强制注册客户端账号的步骤。
- 删除了总 token 大数字卡片、重复任务导航和装饰性波形。它们不能帮助用户确认连接或完成设置。

## 视觉令牌

样稿使用语义 CSS 变量；下表颜色用于设计和对比度验证。**原生实现应映射动态系统颜色，而不是把这些近似值作为固定系统颜色。**

| 角色 | 浅色 | 深色 | 原生语义 |
|---|---|---|---|
| 内容底色 | `#FFFFFF` | `#2A2A2D` | 窗口/分组内容背景 |
| 页面底色 | `#F7F7F9` | `#222225` | 窗口内容背景 |
| 主文字 | `#1D1D1F` | `#F2F2F5` | label |
| 次文字 | `#63636B` | `#B1B1BA` | secondaryLabel |
| 交互强调 | `#0063D1` | `#94C5FF` | controlAccentColor |
| 正常状态 | `#18713B` | `#80D8A0` | 状态色，配合图标和文字 |

待处理状态额外使用浅色 `#925000` / 深色 `#FFD194`，配合时钟或警告图标。该状态不会仅凭颜色传达。

实际色对的 WCAG 比值：主文字为 16.83:1 / 12.81:1；次文字为 5.95:1 / 6.72:1；强调文字为 5.67:1 / 7.97:1；正常状态在对应底色为 5.53:1 / 7.20:1。更多结果由 `previews/verification.json` 记录。

字体使用系统字体栈，中文由系统字体呈现。主标题 23、分组标题 15、正文/控制 13、辅助说明 12；常规按钮高度不低于 28，侧边栏行高 35。间距以 4、8、12、16、24、32 为主，分组圆角 10。

动效仅用于按钮与开关状态，支持 `prefers-reduced-motion`；不会在空闲时播放波形、闪烁或循环动画。深浅色跟随系统，没有产品内外观切换。原型提供减少透明度和增强对比度的回退。

## apple-design 依据

已读取本机 apple-design 技能及 accessibility、layout、typography、color、designing-for-macos、cross-platform、the-menu-bar、settings、onboarding、privacy、sidebars、windows 共 12 份参考。关键依据：

- `the-menu-bar.md › Desktop (macOS) › Menu bar extras`："Display a menu — not a popover — when people click your menu bar extra." 因此使用短菜单，并保留主窗口入口。[Apple HIG](https://developer.apple.com/design/human-interface-guidelines/the-menu-bar)
- `settings.md › Desktop (macOS)`："Include a settings item in the App menu." 因此通用设置放在应用菜单和 ⌘,，没有占用主窗口工具栏。[Apple HIG](https://developer.apple.com/design/human-interface-guidelines/settings)
- `onboarding.md › Additional requests`："Postpone nonessential setup flows or customization steps." 因此首次连接可以跳过语音配置。[Apple HIG](https://developer.apple.com/design/human-interface-guidelines/onboarding)
- `privacy.md › Requesting permission`："Request permission only when your app clearly needs access to the data or resource." 语音与通知权限在使用相应功能时说明用途。[Apple HIG](https://developer.apple.com/design/human-interface-guidelines/privacy)
- `accessibility.md › Vision`："Convey information with more than color alone." 状态使用文字和图标；主要文字色对按至少 4.5:1 检查。[Apple HIG](https://developer.apple.com/design/human-interface-guidelines/accessibility)

## 原生实现映射

| 原型表面 | 建议的原生组件 |
|---|---|
| 主窗口与侧边栏 | 系统 `NSWindow` / SwiftUI `WindowGroup`、`NavigationSplitView` |
| 菜单栏入口 | `MenuBarExtra` 的 menu 样式；使用单色模板图标 |
| 设置 | 独立 `Settings` scene，固定分类工具栏，恢复上次分类 |
| 表单、选择与开关 | `Form` / `LabeledContent` / `Picker` / `Toggle` |
| Agent 数据 | `Table` 或 `List`，详情仅在请求时显示 |
| 图标 | SF Symbols；Agent 品牌图形继续沿用本项目的单色资源 |
| 偏好与语义色 | 系统外观与 accentColor；辅助功能状态来自系统 |

网页中的标题栏、窗口控制和菜单只是视觉说明。正式客户端应使用真实系统窗口、菜单和控件，不复制网页绘制的系统外观。

## 验证与边界

`verify.cjs` 使用全新的无头浏览器上下文，验证导航、搜索空状态、额度过期、语音自动切换选项、离线禁用、首次使用、权限说明、⌘, 对应的设置入口、设置分类箭头键、菜单栏与窗口重开、色对和不同宽度布局。它还检查没有 JavaScript 错误和外部服务请求。

原生 VoiceOver、系统字号放大、实际 macOS 权限弹窗、签名安装、硬件与桥接集成仍需后续实现和验证。浏览器中通过不等于原生客户端已经验收。

```sh
# 需要本机 Chrome 和 Playwright；不访问用户现有浏览器数据。
NODE_PATH=/path/to/node_modules node design/macos-client/verify.cjs
```
