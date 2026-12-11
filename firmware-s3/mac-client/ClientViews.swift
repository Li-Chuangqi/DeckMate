import AppKit
import SwiftUI

enum ClientPage: String, CaseIterable, Identifiable {
    case device = "设备", agents = "Agent", voice = "语音输入", firmware = "固件更新", diagnostics = "诊断"
    var id: String { rawValue }
    var symbol: String {
        switch self { case .device: return "display"; case .agents: return "square.stack.3d.up"; case .voice: return "mic"; case .firmware: return "arrow.down.circle"; case .diagnostics: return "stethoscope" }
    }
    var subtitle: String {
        switch self {
        case .device: return "设备连接、桌面同步和输入准备。"
        case .agents: return "应用、任务和额度，各自显示已验证的状态。"
        case .voice: return "使用设备麦克风，将语音输入当前编辑位置。"
        case .firmware: return "查看当前固件和恢复方式。"
        case .diagnostics: return "检查连接与组件，处理当前问题。"
        }
    }
}

struct DeckCard<Content: View>: View {
    @ViewBuilder var content: Content
    var body: some View {
        VStack(alignment: .leading, spacing: 16) { content }.padding(20).frame(maxWidth: .infinity, alignment: .leading)
            .background(Color(nsColor: .controlBackgroundColor), in: RoundedRectangle(cornerRadius: 10))
            .overlay(RoundedRectangle(cornerRadius: 10).stroke(Color(nsColor: .separatorColor).opacity(0.5)))
    }
}
struct DeckInfo: View {
    var title: String, value: String
    var body: some View {
        HStack(alignment: .firstTextBaseline) {
            Text(title).foregroundStyle(.secondary); Spacer(minLength: 16)
            Text(value).multilineTextAlignment(.trailing).textSelection(.enabled)
        }.font(.system(size: 13))
    }
}
struct DeckStatus: View {
    var title: String, good: Bool
    var body: some View {
        Label(title, systemImage: good ? "checkmark.circle.fill" : "clock")
            .font(.system(size: 12)).foregroundStyle(good ? Color(nsColor: .systemGreen) : .secondary)
    }
}
struct AgentIcon: View {
    var model: ClientModel, id: String
    var body: some View {
        ZStack {
            RoundedRectangle(cornerRadius: 8).fill(.white)
            if let image = NSImage(contentsOf: model.tools.appendingPathComponent("agents/masks/\(id).png")) {
                Image(nsImage: image).resizable().scaledToFit().padding(4)
            } else { Image(systemName: "sparkle").foregroundStyle(.black) }
        }.frame(width: 32, height: 32).overlay(RoundedRectangle(cornerRadius: 8).stroke(.black.opacity(0.16))).accessibilityHidden(true)
    }
}

struct ClientView: View {
    @ObservedObject var model: ClientModel
    var openSettings: () -> Void
    @State private var page: ClientPage? = .device
    @State private var query = ""
    @State private var openedOnly = false
    @State private var selectedAgent: AgentSelection?
    @State private var testText = ""
    @State private var onboarding = false
    var body: some View {
        NavigationSplitView {
            VStack(alignment: .leading, spacing: 0) {
                HStack(spacing: 10) {
                    Image(nsImage: NSImage(contentsOf: model.resourceRoot.appendingPathComponent("AgentDeck.icns")) ?? NSImage())
                        .resizable().scaledToFit().frame(width: 32, height: 32).accessibilityHidden(true)
                    VStack(alignment: .leading, spacing: 3) {
                        Text("DeckMate").font(.system(size: 16, weight: .semibold))
                        Text("桌面连接助手").font(.system(size: 11)).foregroundStyle(.secondary)
                    }
                }.padding(.horizontal, 16).padding(.vertical, 24)
                Text("管理").font(.system(size: 11, weight: .medium)).foregroundStyle(.secondary).padding(.horizontal, 20).padding(.bottom, 4)
                ScrollView {
                    VStack(spacing: 2) {
                        ForEach(ClientPage.allCases) { item in
                            Button { page = item } label: {
                                HStack(spacing: 10) {
                                    Image(systemName: item.symbol).frame(width: 20)
                                    Text(item.rawValue)
                                    Spacer(minLength: 0)
                                    if item == .agents && !model.openedAgents.isEmpty { Text(String(model.openedAgents.count)).font(.system(size: 11)) }
                                }.font(.system(size: 13)).padding(.horizontal, 10).frame(height: 35)
                                    .foregroundStyle(page == item ? Color.accentColor : Color(nsColor: .labelColor))
                                    .background(page == item ? Color.accentColor.opacity(0.12) : Color.clear, in: RoundedRectangle(cornerRadius: 6))
                                    .contentShape(Rectangle())
                            }.buttonStyle(.plain).accessibilityAddTraits(page == item ? [.isSelected] : [])
                        }
                    }.padding(.horizontal, 10)
                }
                VStack(alignment: .leading, spacing: 8) {
                    Label(model.connected ? (model.transport == "Bluetooth LE" ? "蓝牙已连接" : "USB 已连接") : "等待设备连接", systemImage: model.transport == "Bluetooth LE" ? "antenna.radiowaves.left.and.right" : "display")
                        .font(.system(size: 12)).foregroundStyle(.secondary)
                    Text("0.1.1 · Apple Silicon").font(.system(size: 11)).foregroundStyle(.tertiary)
                }.padding(16)
            }.navigationSplitViewColumnWidth(min: 170, ideal: 188, max: 210)
        } detail: {
            ScrollView {
                VStack(alignment: .leading, spacing: 24) {
                    HStack(alignment: .top) {
                        VStack(alignment: .leading, spacing: 6) {
                            Text((page ?? .device).rawValue).font(.system(size: 23, weight: .semibold))
                            Text((page ?? .device).subtitle).font(.system(size: 13)).foregroundStyle(.secondary)
                        }
                        Spacer()
                        Button { Task { await model.refresh(force: true) } } label: { Image(systemName: "arrow.clockwise") }
                            .help("重新检测").accessibilityLabel("重新检测").disabled(model.busy)
                    }
                    if let error = model.error {
                        Label(error, systemImage: "exclamationmark.triangle").font(.system(size: 13))
                            .padding(12).frame(maxWidth: .infinity, alignment: .leading)
                            .background(Color.orange.opacity(0.1), in: RoundedRectangle(cornerRadius: 10))
                    }
                    switch page ?? .device {
                    case .device: device
                    case .agents: agents
                    case .voice: voice
                    case .firmware: firmware
                    case .diagnostics: diagnostics
                    }
                }.padding(28).frame(maxWidth: 1100, alignment: .leading).frame(maxWidth: .infinity, alignment: .topLeading)
            }.background(Color(nsColor: .windowBackgroundColor))
        }.font(.system(size: 13)).controlSize(.regular)
            .onReceive(model.$requestedPage) { if let requested = $0 { page = requested } }
            .sheet(item: $selectedAgent) { id in AgentDetail(model: model, agentID: id.id) }
            .sheet(isPresented: $onboarding) { OnboardingView(model: model) { onboarding = false } }
            .onAppear { onboarding = !UserDefaults.standard.bool(forKey: "onboardingComplete") && !CommandLine.arguments.contains("--skip-onboarding") }
    }
    private var device: some View {
        VStack(alignment: .leading, spacing: 24) {
            DeckCard {
                ViewThatFits(in: .horizontal) {
                    HStack(alignment: .center, spacing: 28) { devicePreview; deviceDetails.frame(minWidth: 300) }
                    VStack(alignment: .leading, spacing: 24) { devicePreview.frame(maxWidth: .infinity); deviceDetails }
                }
            }
            if model.externalService {
                DeckCard {
                    Label("正在使用已有桥接", systemImage: "link").font(.system(size: 15, weight: .semibold))
                    Text("由客户端接管后，连接服务和辅助工具将随应用运行。").foregroundStyle(.secondary)
                    Button("由客户端接管") { Task { await model.takeOver(); await model.refresh(force: true) } }.disabled(model.busy || model.voiceActive)
                }
            }
            LazyVGrid(columns: [GridItem(.adaptive(minimum: 255), spacing: 16)], alignment: .leading, spacing: 16) {
                summary("Agent", symbol: "square.stack.3d.up", value: "\(model.openedAgents.count) 个应用已打开", detail: model.connected ? "任务与额度按可用来源同步。" : "应用检测可用；连接设备后同步任务与额度。", destination: .agents)
                summary("语音输入", symbol: "mic", value: model.voiceActive ? "正在语音输入" : model.voiceReady ? "准备就绪" : "需要准备", detail: model.selectedInput?.installed == true ? "\(model.selectedInput!.name) · \(model.selectedInput!.shortcut)" : "选择输入法并检查音频与按键权限。", destination: .voice)
            }
            VStack(alignment: .leading, spacing: 12) {
                Text("连接方式").font(.system(size: 15, weight: .semibold))
                DeckCard {
                    DeckInfo(title: "连接优先级", value: "USB 优先 · 已配对蓝牙接管")
                    Divider()
                    Text("设备独立供电时，拔线后尝试蓝牙；USB 握手成功后退出蓝牙。").foregroundStyle(.secondary)
                    HStack { Button("蓝牙设置…") { model.open("x-apple.systempreferences:com.apple.BluetoothSettings") }; Spacer(); Button("更多设备设置…") { model.advancedSettings() }.disabled(!model.serviceReady) }
                }
            }
        }
    }
    private var devicePreview: some View {
        VStack(spacing: 10) {
            VStack(alignment: .leading, spacing: 14) {
                HStack { Text(Date(), style: .time).font(.system(size: 24, weight: .medium)).monospacedDigit(); Spacer(); Image(systemName: model.transport == "Bluetooth LE" ? "antenna.radiowaves.left.and.right" : "display").font(.system(size: 13)) }
                if model.connected && !model.openedAgents.isEmpty {
                    ForEach(Array(model.openedAgents.prefix(3))) { agent in
                        HStack(spacing: 10) { AgentIcon(model: model, id: agent.id); Text(agent.name).font(.system(size: 12, weight: .medium)); Spacer() }
                        GeometryReader { geometry in
                            ZStack(alignment: .leading) {
                                Rectangle().fill(.white.opacity(0.1))
                                if let remaining = agent.remaining { Rectangle().fill(.white.opacity(0.5)).frame(width: geometry.size.width * Double(remaining) / 100) }
                            }
                        }.frame(height: 2)
                    }
                } else {
                    Spacer(minLength: 0)
                    Image(systemName: "cable.connector").font(.system(size: 28)).foregroundStyle(.white.opacity(0.6)).frame(maxWidth: .infinity)
                    Text(model.connected ? "等待 Agent 信号" : "等待设备连接").font(.system(size: 12)).foregroundStyle(.white.opacity(0.7)).frame(maxWidth: .infinity)
                    Spacer(minLength: 0)
                }
            }.padding(18).frame(width: 220, height: 220).foregroundStyle(.white).background(.black, in: RoundedRectangle(cornerRadius: 24))
            Text("屏幕布局示意 · 非实时截图").font(.system(size: 11)).foregroundStyle(.secondary)
        }.accessibilityElement(children: .ignore).accessibilityLabel("设备方屏布局示意，非实时截图")
    }
    private var deviceDetails: some View {
        VStack(alignment: .leading, spacing: 16) {
            DeckStatus(title: model.connectionTitle, good: model.connected)
            VStack(alignment: .leading, spacing: 6) {
                Text("ESP32-S3 Touch AMOLED").font(.system(size: 18, weight: .semibold))
                Text("方形触摸屏 · 480 × 480").foregroundStyle(.secondary)
            }
            DeckInfo(title: "连接", value: model.connected ? model.transport : "未连接")
            DeckInfo(title: "固件", value: model.firmware.isEmpty ? "等待设备信息" : model.firmware)
            DeckInfo(title: "设备标识", value: model.deviceID.isEmpty ? "等待设备信息" : model.deviceID)
            HStack { Button("重新检测") { Task { await model.refresh(force: true) } }; Button("管理固件") { page = .firmware } }
        }
    }
    private func summary(_ title: String, symbol: String, value: String, detail: String, destination: ClientPage) -> some View {
        DeckCard {
            Label(title, systemImage: symbol).font(.system(size: 15, weight: .semibold))
            Text(value).font(.system(size: 14, weight: .medium))
            Text(detail).font(.system(size: 12)).foregroundStyle(.secondary).fixedSize(horizontal: false, vertical: true)
            Button("查看\(title)") { page = destination }
        }.frame(maxHeight: .infinity, alignment: .top)
    }
    private var filteredAgents: [AgentInfo] {
        model.agents.filter { (!openedOnly || $0.opened == true) && (query.isEmpty || $0.name.localizedCaseInsensitiveContains(query) || $0.id.localizedCaseInsensitiveContains(query)) }
    }
    private var agents: some View {
        VStack(alignment: .leading, spacing: 16) {
            HStack {
                TextField("搜索 Agent", text: $query).textFieldStyle(.roundedBorder).frame(maxWidth: 300).accessibilityLabel("搜索 Agent")
                Spacer(); Toggle("仅显示已打开", isOn: $openedOnly).toggleStyle(.checkbox)
            }
            Text("已打开不等于正在执行任务。未提供的额度不会显示为 0%。").font(.system(size: 12)).foregroundStyle(.secondary)
            DeckCard {
                HStack { Text("应用与任务"); Spacer(); Text("主要额度窗口").padding(.trailing, 24) }.font(.system(size: 12)).foregroundStyle(.secondary)
                Divider()
                LazyVStack(spacing: 0) {
                    ForEach(filteredAgents) { agent in
                        Button { selectedAgent = AgentSelection(id: agent.id) } label: {
                            HStack(spacing: 12) {
                                AgentIcon(model: model, id: agent.id)
                                VStack(alignment: .leading, spacing: 5) {
                                    Text(agent.name).font(.system(size: 13, weight: .medium))
                                    Text("\(agent.appState) · \(agent.taskState)").font(.system(size: 12)).foregroundStyle(.secondary)
                                }
                                Spacer(minLength: 12)
                                VStack(alignment: .trailing, spacing: 5) {
                                    Text(agent.remaining.map { "\($0)% 剩余" } ?? (agent.observedAt != nil && !agent.fresh ? "待刷新" : "未提供"))
                                        .font(.system(size: 12)).monospacedDigit()
                                    if let remaining = agent.remaining { ProgressView(value: Double(remaining), total: 100).frame(width: 92).accessibilityLabel("剩余 \(remaining)%") }
                                }
                                Image(systemName: "chevron.right").font(.system(size: 10, weight: .semibold)).foregroundStyle(.tertiary)
                            }.padding(.vertical, 12).contentShape(Rectangle())
                        }.buttonStyle(.plain).accessibilityLabel("\(agent.name)，\(agent.appState)，查看详情")
                        if agent.id != filteredAgents.last?.id { Divider() }
                    }
                    if filteredAgents.isEmpty {
                        ContentUnavailableView(query.isEmpty ? "没有符合条件的 Agent" : "没有搜索结果", systemImage: "magnifyingglass", description: Text("试试其他名称，或关闭“仅显示已打开”。")).padding(.vertical, 24)
                    }
                }
            }
            Text("未检测到安装不代表不存在：IDE 扩展、自定义路径和浏览器内 Agent 需要各自的事件来源。").font(.system(size: 12)).foregroundStyle(.secondary)
        }
    }
    private var voice: some View {
        VStack(alignment: .leading, spacing: 24) {
            DeckCard {
                HStack { Label("语音路径", systemImage: "mic").font(.system(size: 15, weight: .semibold)); Spacer(); DeckStatus(title: model.voiceActive ? "正在输入" : model.voiceReady ? "准备就绪" : "待准备", good: model.voiceReady) }
                Text("设备麦克风  →  \(model.selectedInput?.name ?? "输入法")  →  当前输入位置").font(.system(size: 14, weight: .medium)).fixedSize(horizontal: false, vertical: true)
                Divider()
                DeckInfo(title: "麦克风通路", value: model.microphoneReady ? "设备音频已接通" : "等待设备与音频组件")
                DeckInfo(title: "当前系统输入源", value: model.currentInput)
                DeckInfo(title: "语音快捷键", value: model.selectedInput?.shortcut ?? "等待检测")
                DeckInfo(title: "语音开关", value: model.selectedInput?.enabled.map { $0 ? "已打开" : "尚未打开" } ?? "未提供")
                DeckInfo(title: "输入法麦克风", value: model.selectedInput?.microphoneSelected.map { $0 ? "已选择设备音频通路" : "将在语音键触发时准备" } ?? "等待检测")
                Text("按下设备语音键时自动切换到所选输入法、检查语音开关，并调用读取到的实际快捷键。").font(.system(size: 12)).foregroundStyle(.secondary)
            }
            VStack(alignment: .leading, spacing: 12) {
                Text("输入工具").font(.system(size: 15, weight: .semibold))
                DeckCard {
                    ForEach(model.voices) { item in
                        HStack(spacing: 12) {
                            Image(systemName: item.id == model.selectedVoice ? "checkmark.circle.fill" : "circle").foregroundStyle(item.id == model.selectedVoice ? Color.accentColor : .secondary)
                            VStack(alignment: .leading, spacing: 5) {
                                Text(item.name).fontWeight(.medium)
                                Text(!item.installed ? "未安装" : !item.adapterReady ? "已安装 · 适配待验证" : "\(item.current ? "当前输入源" : "已安装") · \(item.shortcut)").font(.system(size: 12)).foregroundStyle(.secondary)
                            }
                            Spacer()
                            if item.id == model.selectedVoice { Text("已选择").foregroundStyle(.secondary) }
                            else { Button("选择") { Task { await model.selectVoice(item.id) } }.disabled(!item.installed || !item.adapterReady || model.busy) }
                        }
                        if item.id != model.voices.last?.id { Divider() }
                    }
                    if model.voices.isEmpty { Text("等待本机输入工具检测…").foregroundStyle(.secondary) }
                }
            }
            DeckCard {
                Text("使用准备").font(.system(size: 15, weight: .semibold))
                DeckInfo(title: "按键控制权限", value: model.keyboardAccess.map { $0 ? "已允许" : "需要授权" } ?? "等待检测")
                DeckInfo(title: "音频组件", value: model.audioLoopback == true ? "BlackHole 2ch 已加载" : model.audioDriverOnDisk ? "已安装，等待加载" : "尚未检测到")
                HStack { Button("设置按键权限…") { model.requestKeyboardPermission() }; if model.audioLoopback != true { Button("音频安装指引…") { model.open("https://existential.audio/blackhole/") } } }
                Text("现有固件使用 BlackHole 2ch 传递设备音频，安装后可能需要重启 Mac。首次使用还需在输入法中允许麦克风访问。").font(.system(size: 12)).foregroundStyle(.secondary)
            }
            DeckCard {
                Text("试一下语音输入").font(.system(size: 15, weight: .semibold))
                Text("点击下面的输入框，再按设备语音键。屏幕按键点击开始／结束；实体 KEY3 按住说话、松开结束。测试文字仅留在此窗口，发送由你确认。").foregroundStyle(.secondary)
                TextField("点击这里，再按设备语音键说话", text: $testText, axis: .vertical).textFieldStyle(.roundedBorder).lineLimit(3...6).accessibilityLabel("语音输入测试框")
                HStack { Spacer(); Button("清空测试文字") { testText = "" }.disabled(testText.isEmpty) }
            }
        }
    }
    private var firmware: some View {
        VStack(alignment: .leading, spacing: 24) {
            DeckCard {
                Label("设备固件", systemImage: "cpu").font(.system(size: 15, weight: .semibold))
                DeckInfo(title: "当前版本", value: model.firmware.isEmpty ? "连接设备后读取" : model.firmware)
                DeckInfo(title: "设备", value: "ESP32-S3 Touch AMOLED · 480 × 480")
                DeckInfo(title: "客户端桥接", value: model.bridgeVersion.isEmpty ? "等待检测" : model.bridgeVersion)
                DeckInfo(title: "更新服务", value: "尚未接入自动更新")
            }
            DeckCard {
                Text("更新与恢复").font(.system(size: 15, weight: .semibold))
                Text("本版客户端提供设备管理，尚不提供固件下载和一键刷写。当前版本不代表已验证为最新版本。").foregroundStyle(.secondary)
                Divider()
                Text("连接异常时，先检查供电与 USB 数据线，再按设备 RESET 并重新检测。蓝牙接管需要设备独立供电和已完成配对。").foregroundStyle(.secondary)
                HStack { Button("重新读取设备") { Task { await model.refresh(force: true) } }; Button("检查连接") { page = .diagnostics } }
            }
        }
    }
    private var diagnostics: some View {
        VStack(alignment: .leading, spacing: 24) {
            DeckCard {
                DeckInfo(title: "连接服务", value: model.serviceReady ? (model.externalService ? "已有桥接" : "由客户端运行") : "未连接")
                Divider(); DeckInfo(title: "辅助组件", value: model.helpersReady ? "检测通过" : "等待检测")
                Divider(); DeckInfo(title: "设备连接", value: model.connected ? "正常 · \(model.transport)" : "未连接")
                Divider(); DeckInfo(title: "按键控制", value: model.keyboardAccess.map { $0 ? "已允许" : "需要授权" } ?? "未检测")
                Divider(); DeckInfo(title: "音频组件", value: model.audioLoopback == true ? "已加载" : model.audioDriverOnDisk ? "已安装，等待加载" : "未检测到")
                Divider(); DeckInfo(title: "最近检测", value: model.lastUpdated?.formatted(date: .omitted, time: .standard) ?? "尚未完成")
            }
            HStack { Button("重新检测") { Task { await model.refresh(force: true) } }.buttonStyle(.borderedProminent); Button("导出诊断…") { model.exportDiagnostics() }; Spacer(); Button("重新查看首次设置") { onboarding = true } }
            DeckCard {
                Label("诊断范围", systemImage: "lock.shield").font(.system(size: 15, weight: .semibold))
                Text("导出版本、连接、组件状态和计数；不导出账号凭据、配对密钥、任务标题、录音或测试文字。").foregroundStyle(.secondary)
                Button("隐私与设置…", action: openSettings)
            }
        }
    }
}

// The sheet stores an id so it continues to show live state after a refresh.
struct AgentSelection: Identifiable { let id: String }
struct AgentDetail: View {
    @ObservedObject var model: ClientModel
    var agentID: String
    @Environment(\.dismiss) private var dismiss
    private var agent: AgentInfo? { model.agents.first { $0.id == agentID } }
    var body: some View {
        VStack(alignment: .leading, spacing: 20) {
            HStack { AgentIcon(model: model, id: agentID); Text(agent?.name ?? "Agent").font(.system(size: 20, weight: .semibold)); Spacer(); Button("完成") { dismiss() }.keyboardShortcut(.defaultAction) }
            ScrollView {
                VStack(alignment: .leading, spacing: 16) {
                    if let agent {
                        DeckCard {
                            DeckInfo(title: "应用", value: agent.appState)
                            DeckInfo(title: "安装检测", value: agent.installed == true ? "已检测到" : "未检测到独立应用或命令")
                            DeckInfo(title: "任务", value: agent.taskState)
                        }
                        DeckCard {
                            Text("额度窗口").font(.system(size: 15, weight: .semibold))
                            ForEach(agent.windows) { window in
                                VStack(alignment: .leading, spacing: 10) {
                                    DeckInfo(title: window.title, value: agent.remaining(in: window).map { "\($0)% 剩余" } ?? "待刷新或未提供")
                                    if let remaining = agent.remaining(in: window) { ProgressView(value: Double(remaining), total: 100) }
                                    DeckInfo(title: "恢复时间", value: window.resetAt.map { Date(timeIntervalSince1970: $0).formatted(date: .abbreviated, time: .shortened) } ?? "未提供")
                                }
                                Divider()
                            }
                            if agent.windows.isEmpty { Text(model.connected ? "此来源未提供额度窗口。" : "连接设备后读取可用额度来源。").foregroundStyle(.secondary) }
                            DeckInfo(title: "剩余手动重置次数", value: agent.fresh ? agent.manualResets.map(String.init) ?? "未提供" : "未提供或待刷新")
                            DeckInfo(title: "来源", value: agent.source.isEmpty ? "未提供" : agent.source)
                            DeckInfo(title: "更新时间", value: agent.observedAt.map { Date(timeIntervalSince1970: $0).formatted(date: .abbreviated, time: .standard) } ?? "未提供")
                            Text("额度超过 5 分钟或窗口恢复时间后隐藏旧百分比；重置次数只读。").font(.system(size: 12)).foregroundStyle(.secondary)
                        }
                        if !agent.tasks.isEmpty {
                            DeckCard {
                                Text("最近任务").font(.system(size: 15, weight: .semibold))
                                ForEach(agent.tasks) { task in
                                    VStack(alignment: .leading, spacing: 5) { Text(task.title).textSelection(.enabled); Text(task.stateTitle).font(.system(size: 12)).foregroundStyle(.secondary) }
                                }
                            }
                        }
                    }
                }
            }
        }.padding(24).frame(width: 510, height: 590).background(Color(nsColor: .windowBackgroundColor))
    }
}
