# S3 迁移状态（2026-12-02）

用户目标：微雪 ESP32-S3-Touch-AMOLED-2.16，黑底白字，显示/触控/KEY3、豆包全双工、Wi-Fi、蓝牙、组件。基于上游 v0.1.282，独立 firmware-s3 目标，分支 port/waveshare-s3-amoled-216。尚未全部完成，不能宣称兼容全部P4组件。

## 当前触摸修复（优先于下方旧版本记录）

- 用户报告按钮无反应/很慢，确认属于点击响应问题。0.3.4先加入独立100Hz触摸采样、64项事件队列、原始时间戳、无数据保持/故障取消、10ms LVGL读周期、20ms刷新；设置页相同文字不再每10ms重绘；底部按钮上移圆屏安全区；语音按钮即时显示连接/结束状态。
- 0.3.4实测用户仍完全无反应，但 input/status 显示18次按下、18次抬起、零I2C错误/取消/溢出，navClicks=0。最后原坐标(405,231)，按钮在底部；据此定位坐标轴未跟随CO5300旋转。
- 官方本地Waveshare BSP相同LCD MADCTL=0xA0，默认touch_flags swap_xy=1 / mirror_y=1（驱动先镜像再交换）。新增便携映射 `display_x=479-raw_y, display_y=raw_x`，保持0..479边界；导航点和用户真实报点加入C ASan/UBSan回归。
- **实机已刷0.3.5-s3-port，摘要校验通过，桥接已恢复并核对实际fw。** 当前等待用户再次轻点“组件→设置→宠物”，异步问题给出正确切换/按钮对应不对/仍无反应三选一。
- `input/status`可通过本机 `/api/command`读取：page、navClicks/voiceClicks、原始rawX/rawY、映射lastX/lastY、downs/ups、I2C错误、取消、队列溢出和最大输入延迟。`touch-validation.json`记录0.3.5基线和观测。当前初始基线导航0/触摸0，**尚不能声称物理触摸验收通过**。正在只读观察用户触摸；不要再盲调刷新速度。
- 0.3.5编译、C协议/触摸ASan+UBSan、37项Node及15项Python通过。新版本尚未打分发包，现有0.3.3 zip是上一个已验音频版本。
- 刷0.3.4前实际语音正在运行，桥接计数33986 mic帧、538回复帧、2会话、零mic overrun，有1次完整ASR及3轮音频输出完成事件。为刷写已说明并结束当轮测试；不要把旧0.3.1无声报告等同于当前链路未工作，物理听感仍以用户反馈为准。

## 早先音频实机：0.3.3

- 用户此前已按请求重新插拔USB，随后0.3.1可刷入。**不要再次要求重插来替代诊断。** 目前0.3.3的bootloader+app已写入并摘要校验通过，NVS和storage资源保留。
- 0.3.1短测通过但用户仍报告无声。实测桥接曾建立豆包会话、上传550帧、发送283帧回复，随后设备音频错误导致旧桥接整体重连。
- 长测找到真正可复现故障：0.3.1约13秒报AFE reference_overflow；0.3.2改FD_LOW_COST和64B缓存行仍约19秒溢出。保留 `audio-long-0.3.2-failed.json`，旧0.3.1 zip存在已知长会话故障，不作为最终交付。
- **0.3.3结构修复**：codec I/O泵 CPU0/优先级14，DSP CPU1/优先级12。8帧有界输入队列，每个包同时携带麦克风与实际提交的扬声器参考，DSP成对喂入；不再让播放独立推进参考FIFO。FD_LOW_COST、64KB数据缓存/64B缓存行；会话快照与WAMR runtime BSS移到PSRAM，保持内部RAM。
- `audio-long-validation.json`：60秒3000发送帧，AEC持续ready，micFrames3001/ioFrames3004，DSP输入积压0、输入错误0、codec/队列错误0，referenceSamples固定64，DSP最大16083us，p95 12527us、p99 12988us，over20ms=0。最后3个播放帧尚在队列时测试结束，不能把该长测说成全部3000帧播放完；下面短测已验证实际播放增量。
- `audio-validation-services.json`：0.3.3，蓝牙广播开启时，200播放帧全部完成，225帧麦克风数据（166非零），AEC ready，错误均0，DSP最大15724us、over20ms=0。
- `services-validation.json`：0.3.3，六原WASM组件、安装/启动/删除、错位分片拒绝通过。
- 蓝牙初始化已由独立16KB、CPU0 pthread完成，stage1→5、advertising=true、ESP_OK；实际电脑配对和快捷键仍待人工验收。
- 常驻 Python 桥接已恢复，本机控制台已打开。已再次用 `/api/status` 验证 connected=true、USB、fw=0.3.3，voice=false、localTest=false；不能只根据PID推断连接。
- **用户真实语音听感仍未通过。** 最新问题要求屏幕“设置→开始语音”，无声时点电脑控制台“播放测试音”，等待三选一反馈。之前三声本地琴键音API成功，但用户尚未确认听到/喇叭是否连接。不要将数字播放计数当成物理有声证明。

## 后续重点

1. 先保持0.3.3桥接，读取用户新测试的cloudEvents、metrics、voiceError和audio/status；不要无故重刷/重启打断对话。
2. 若本地测试音也无声，需要确认外接喇叭连接、供电/codec/功放/音量。官方板卡PWR/Key1是电源，Key3是GPIO18；优先让用户用屏幕按钮。
3. Wi-Fi仍未配置（此前online=false），通过本机控制台填写Wi-Fi并配对此电脑；不要在聊天里索要密码。实际LAN传输尚待验收。
4. 蓝牙电脑配对、KEY3短/双/长效果需验收；不自动向用户电脑发送键盘测试输入。
5. 完整P4声明式PetUI、3D、组件网络服务/桌面扩展、音频采样资源、P4 OTA/H264未迁移，不能说全部功能已完成。当前兼容六个WASM内置及同ABI安装包。

## 主机和诊断

- `tools/voice_bridge.py`：Codex状态+豆包Seeduplex，只有主动开始才上传mic；无录音/文本保存，录音代次隔离。音频设备错误现会保留明确reason并结束当前会话，不再重启整条桥接丢掉原因。高层cloud事件只计数不存内容。
- 10秒心跳和自动重连；完整hello严格核对S3型号，旧固件空hello视为心跳。曾遇到真正硬件无响应，单纯重开串口不能代替硬重启，但目前已恢复。
- `tools/local_control.py` + control.html：127.0.0.1:21347，本机令牌在私有controller.json和URL fragment。单串口复用，API不返回豆包或配对密钥；敏感配置只在本机。
- `/api/speaker-test`：三声WASM钢琴，不开启麦克风/云端。`/api/audio-check`：5~60秒本地持续捕获+静音播放，mic数据仅在本机丢弃，不上传；local_test_active禁止并行开始云语音，finally停止音频。长测报告来自这一条实际桥接路径。
- start/stop `.command` 使用桥接服务，常驻本次登录、不配置登录自启。原版Hachimodock和Python桥接不能同时占串口。
- Python15项、Node37项、C ASan/UBSan通过；新增Python回归涵盖音频错误不再断开整条连接。界面JS语法检查通过。
- Tauri未构建（本机无Rust）；不要把已装原版客户端宣称为本次编译成果。

## 硬件、构建、凭据

板卡：S3 rev0.2，Flash16MB、Octal PSRAM8MB，CO5300 QSPI480×480、CST9220（CST9217驱动）、ES7210双mic、ES8311 speaker、AXP2101。I2C15/14；I2S42/9/45/8/10；amp46，Key3 18。DCDC1和ALDO1仅开启，不改原电压或充电设置。

```
source /path/to/local-user/muse-esp32/env.sh
bash firmware-s3/build.sh
bash firmware-s3/tools/test.sh
```

ESP-IDF v6.0.1、Python3.12；不要修改Muse工程/全局SDK。独立components ignored，自有ports受跟踪；WAMR固定SHA，音频依赖官方组件逐文件校验。源目录main引用上游font和AFE，分发源码是完整上游仓库上的overlay，不是独立仓库。

串口最近 `/dev/cu.usbmodem1101`；操作需要require_escalated，属于已授权迁移，无需重复问许可。app0x10000/4MB，storage0x410000/余下Flash。更改cache/BSS时也更新bootloader；不能只刷app而保留不匹配启动配置。

**豆包密钥只在 `~/.config/hachimodock-s3/doubao.json`（0600），不得打印、入仓、刷入或打包。** 用户明确选豆包，不再走OpenAI。端点/model/音频格式见doubao_duplex.py；此前session.created验证通过。

原始完整备份：`/path/to/local-user/muse-esp32/backups/hachimodock-before-s3-20261201/flash-16mb.bin`，SHA256 d8befa61b7add00593842a898f85207458c89a4f561ab6cf9b88cac024c6318b，已设备摘要核验。音频旧app备份：`/path/to/local-user/muse-esp32/backups/hachimodock-before-services-20261201/audio-app-4mb.bin`，SHA256 dcdbc415629dec51c63ab49af5b08e35faa90ca4700da4be41f67a61d4db1d77。完整备份可能含配置，不打包。

`tools/package.py`要求报告版本+image SHA匹配当前构建，包含ports/tests/双脚本/许可，不含私有配置或构建日志。0.3.3已生成并验证119个文件校验和，未含豆包Key或完整Flash备份：`dist/HachimoDock-S3-AMOLED-2.16-0.3.3-s3-port.zip`，ZIP SHA256 563583398bc2d8d93e731753dbb2600a49c9cd2ba852e8018dbfdc396728521c。真实听感、Wi-Fi实际联网及电脑蓝牙配对仍待验收。最近network/status显示paired=true但online=false；蓝牙已广播但connected=false。0.3.1 zip只保留历史，不推荐。
