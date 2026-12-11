import SwiftUI

struct ClientSettings: View {
    @ObservedObject var model: ClientModel
    @AppStorage("settingsCategory") private var category = "通用"
    var body: some View {
        VStack(alignment: .leading, spacing: 24) {
            Picker("设置分类", selection: $category) {
                Label("通用", systemImage: "gearshape").tag("通用")
                Label("通知", systemImage: "bell").tag("通知")
                Label("隐私", systemImage: "hand.raised").tag("隐私")
            }.pickerStyle(.segmented).labelsHidden()
            switch category {
            case "通知": notifications
            case "隐私": privacy
            default: general
            }
            Spacer(minLength: 0)
        }.padding(24).frame(width: 520, height: 370).font(.system(size: 13)).background(Color(nsColor: .windowBackgroundColor))
            .task { await model.readNotificationStatus() }
    }
    private var general: some View {
        VStack(alignment: .leading, spacing: 20) {
            Text("通用").font(.system(size: 20, weight: .semibold))
            Toggle("登录 Mac 时启动 DeckMate", isOn: Binding(get: { model.loginEnabled }, set: { model.setLogin($0) }))
            Toggle("在菜单栏中显示 DeckMate", isOn: $model.showMenuBar)
            Text("关闭主窗口后继续连接设备。隐藏菜单栏后，可从“应用程序”重新打开窗口；退出应用会结束客户端拥有的桥接。").foregroundStyle(.secondary).fixedSize(horizontal: false, vertical: true)
            Divider()
            DeckInfo(title: "外观", value: "跟随 macOS")
            DeckInfo(title: "版本", value: "0.1.1 · Apple Silicon")
        }
    }
    private var notifications: some View {
        VStack(alignment: .leading, spacing: 20) {
            Text("通知").font(.system(size: 20, weight: .semibold))
            Toggle("任务完成或失败时通知我", isOn: Binding(get: { model.completionNotifications }, set: { enabled in Task { await model.setNotifications(enabled) } }))
            DeckInfo(title: "系统授权", value: model.notificationStatus)
            Text("仅在观察到任务由工作中转为完成或失败时提醒。通知正文不包含任务标题；首次读取历史记录不会提醒。").foregroundStyle(.secondary).fixedSize(horizontal: false, vertical: true)
            Button("系统通知设置…") { model.open("x-apple.systempreferences:com.apple.Notifications-Settings.extension") }
            Text("设备提示音由固件管理，本版尚未提供开关。").font(.system(size: 12)).foregroundStyle(.secondary)
        }
    }
    private var privacy: some View {
        VStack(alignment: .leading, spacing: 18) {
            Text("隐私").font(.system(size: 20, weight: .semibold))
            Label("应用状态在本机检测", systemImage: "desktopcomputer")
            Text("读取应用和可执行文件元数据、支持的本机任务与额度记录。连接服务仅监听本机回环地址；账号授权及配对保留在此 Mac。").foregroundStyle(.secondary).fixedSize(horizontal: false, vertical: true)
            Label("不保存设备录音和测试文字", systemImage: "mic.slash")
            Text("语音由所选输入工具处理，其识别服务和隐私政策由该工具提供。诊断导出不含账号、聊天或任务内容。").foregroundStyle(.secondary).fixedSize(horizontal: false, vertical: true)
            HStack { Button("按键控制权限…") { model.requestKeyboardPermission() }; Button("麦克风权限…") { model.open("x-apple.systempreferences:com.apple.preference.security?Privacy_Microphone") } }
        }
    }
}

struct OnboardingView: View {
    @ObservedObject var model: ClientModel
    var finish: () -> Void
    @State private var step = 0
    private let titles = ["连接你的设备", "检测这台 Mac 的 Agent", "按需准备语音输入"]
    var body: some View {
        VStack(alignment: .leading, spacing: 24) {
            HStack(spacing: 8) {
                ForEach(0..<3) { index in
                    Capsule().fill(index <= step ? Color.accentColor : Color.secondary.opacity(0.2)).frame(height: 3)
                }
            }.accessibilityLabel("首次使用，第 \(step + 1) 步，共 3 步")
            Image(systemName: ["cable.connector", "square.stack.3d.up", "mic"][step]).font(.system(size: 32, weight: .light)).foregroundStyle(Color.accentColor)
            VStack(alignment: .leading, spacing: 8) {
                Text(titles[step]).font(.system(size: 23, weight: .semibold))
                Text(["插入 USB，客户端会自动尝试连接。现在也可以先了解设置，稍后再连接设备。", "无需注册客户端账号。已打开的应用、任务信号和额度分别检测，不把未知状态当作正在运行。", "语音为可选功能。可以先使用设备同步，之后再设置输入法、音频组件和按键权限。"][step]).foregroundStyle(.secondary).fixedSize(horizontal: false, vertical: true)
            }
            Group {
                if step == 0 {
                    DeckCard { DeckStatus(title: model.connectionTitle, good: model.connected); Text("蓝牙接管需要设备独立供电，并先完成系统配对。").font(.system(size: 12)).foregroundStyle(.secondary); Button("重新检测") { Task { await model.refresh(force: true) } } }
                } else if step == 1 {
                    DeckCard { DeckInfo(title: "已打开的 Agent", value: String(model.openedAgents.count)); DeckInfo(title: "已检测到安装", value: String(model.agents.filter { $0.installed == true }.count)); Text("账户和额度授权在各 Agent 中独立完成，不会从其他 Mac 迁移。").font(.system(size: 12)).foregroundStyle(.secondary) }
                } else {
                    DeckCard { DeckInfo(title: "输入工具", value: model.selectedInput?.installed == true ? model.selectedInput!.name : "尚未准备"); DeckInfo(title: "按键权限", value: model.keyboardAccess == true ? "已允许" : "使用语音时设置"); Text("当前固件需要 BlackHole 2ch。进入语音页后可逐项检查，权限仅在你选择设置时请求。").font(.system(size: 12)).foregroundStyle(.secondary) }
                }
            }
            Spacer(minLength: 0)
            HStack {
                if step > 0 { Button("上一步") { step -= 1 } }
                Spacer()
                if step == 2 {
                    Button("暂不设置语音") { complete(voice: false) }
                    Button("设置语音") { complete(voice: true) }.buttonStyle(.borderedProminent).keyboardShortcut(.defaultAction)
                } else { Button(step == 0 && !model.connected ? "稍后连接，继续" : "继续") { step += 1 }.buttonStyle(.borderedProminent).keyboardShortcut(.defaultAction) }
            }
        }.padding(32).frame(width: 520, height: 485).background(Color(nsColor: .windowBackgroundColor))
    }
    private func complete(voice: Bool) {
        UserDefaults.standard.set(true, forKey: "onboardingComplete")
        model.requestedPage = voice ? .voice : .device
        finish()
    }
}
