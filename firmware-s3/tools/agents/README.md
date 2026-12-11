# Agent 目录与接入约定

`catalog.json` 是 40 家 Agent 的唯一名称、稳定 ID、图标、应用/CLI 标识及接入能力来源。目录包括原有六家本机应用和 34 个桌面、CLI、IDE、云端产品；这是覆盖清单，不是市场份额排名。Muse 和 DeepSeek Harness 的公开产品文档尚未确认，以本机已验证的安装标识为准。

应用打开、任务执行和订阅额度是独立信息。检测到 VS Code、浏览器或数据库文件存在，不代表其中某个 Agent 已打开或正在执行任务。扩展和云端必须提供独立信号。应用识别失败或过期返回未知。产品更名保留稳定 ID；Bundle ID 优先于显示名称，避免同一应用重复出现。

## 自动适配与真实数据

- 本机任务适配：Codex、Claude、Grok、DeepSeek Harness、Antigravity、Hermes、MiMo。适配就绪不表示本机已有任务记录；数据库或日志不存在时不会生成任务。
- 事件钩子：WorkBuddy、Gemini CLI、Cursor/Grok Build、Copilot CLI。`node tools/install-agent-hooks.cjs` 仅处理已存在的配置目录，备份后追加自己的观察钩子，保留其他设置，重复运行不重复添加，尊重禁用设置。WorkBuddy 使用原有独立安装器。新钩子不转发提示词、回复或工具参数，不作权限决定。Gemini 的 Notification 不足以确认权限等待，故不映射为“等待确认”。
- 全部 40 家均可使用本机任务/心跳/额度事件通道；没有专用来源的条目仍需生产方或 CLI 包装器上报。云端账号、官方 API 和 IDE 插件没有自动授权，也没有自动安装。
- 当前自动额度来源为 Codex 本地 rate-limit 记录和 Grok 缓存。其余需真实生产方上报。token 消耗不是订阅余量；手动重置次数没有来源时是未知，不能以零代替。设备目前显示最多两个额度窗口。

## 事件接入

本机控制台只监听 `127.0.0.1:21347`，`POST /api/agent-event` 需要 `X-Hachi-Token`，令牌由本机私有 `~/.config/hachimodock-s3/controller.json` 的 URL fragment 提供，不能放入固件或公开文件。

```json
{"kind":"presence","agent":"opencode","running":true,"ttl":30}
{"kind":"task","agent":"opencode","id":"stable-task-id","title":"修复登录问题","state":"working","content":"正在验证"}
{"kind":"task","agent":"opencode","id":"stable-task-id","title":"修复登录问题","state":"done"}
{"kind":"quota","agent":"opencode","windows":[{"remaining":37,"resetAt":1893456000}],"manualResets":null}
```

使用目录里的稳定 `id`。任务状态支持 `working / waiting_user / done / error / idle`。同一任务保持同一 ID。只有实际观测到执行/等待转为完成/失败才提醒，历史首次加载不提醒。`done` 对钩子表示本轮 Agent 回复结束，不代表整个项目已完成。任务本身不会冒充应用打开信号，须同时提供原生应用识别或有效心跳；心跳 TTL 为 5–300 秒。长任务应每 10 秒续期，退出时发送 `running:false`。CLI 包装器已处理心跳与退出释放。

```sh
python3 tools/agent-task.py --agent opencode --title '修复登录问题' -- opencode run '修复登录问题并运行相关检查'
```

包装器跟踪一次命令从执行到退出，适用于单次 CLI 工作。交互式 CLI 整体退出不等于每一轮任务结束，轮次应使用官方钩子。quota 百分比只能填写服务实际提供的剩余比例，resetAt 为 Unix 秒，manualResets 为账号真实允许手动重置的剩余次数或 null。额度事件一天后过期；超过 15 分钟的记录在屏幕标星提示旧记录。

`POST /api/agents` 返回目录和本机识别/记录存在状态。完整目录不送入设备音频通道；设备仅接收已确认显示的 Agent，并按任务优先排序。主机与固件均支持 40 行任务，JSON 记录限制 32 KiB，任务包按实际 UTF-8 字节预算限制在 30,000 字节；每家优先保留一项。

## 图标与生成

全部使用 48×48 白色圆角框、黑色品牌主体；36×36 居中画布，主体最长边 34px。原有本机素材保留；Codex 自 0.6.1 起采用与本机应用相同的结形标志，替换 `>_` CLI 图形。其余来自原有本机提取素材、固定提交的 LobeHub 图标、Simple Icons 或官方品牌资源。来源、SHA-256 和许可证分类记录在 `icons-src/sources.json`；LobeHub MIT 许可随附。品牌及商标权仍属于各权利人。

Continue 原始 SVG 是完整字标，构建时仅裁取其原有图形（viewBox 20 20 65 65），不重绘品牌。`masks/*.a4` 是确定性输出，共 25,920 字节；固件启动时在 PSRAM 解码为 51,840 字节 A8，适配 LVGL 软件绘制。

```sh
node tools/build-agent-icons.cjs       # 需要 sharp；支持本机 Codex 已有依赖
python3 tools/generate-agent-icons.py
python3 tools/generate-agent-catalog.py
bash tools/build-macos-tools.sh
bash tools/test.sh
```

新增条目需要同步生成固件表并重新刷写，不能只改主机 JSON。编译会校验 app 分区容量；当前 4MB app 分区余量有限。
