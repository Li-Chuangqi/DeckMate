import AppKit
import Combine
import CoreGraphics
import Foundation
import ServiceManagement
import UniformTypeIdentifiers
import UserNotifications

struct QuotaWindow: Identifiable {
    let id: Int
    var remaining: Int?, resetAt: Double?, minutes: Int?
    var title: String {
        if let minutes { return minutes >= 1440 ? "\(minutes / 1440) 天窗口" : minutes >= 60 ? "\(minutes / 60) 小时窗口" : "\(minutes) 分钟窗口" }
        return id == 0 ? "主要窗口" : "次要窗口"
    }
}
struct AgentTask: Identifiable {
    let id: String, title: String, state: String
    var updated: Double?
    var stateTitle: String {
        switch state { case "working": return "正在工作"; case "waiting_user": return "等待确认"; case "done": return "已完成"; case "error": return "执行失败"; case "idle": return "空闲"; default: return "状态未提供" }
    }
}
struct AgentInfo: Identifiable {
    let id: String, name: String
    var opened: Bool?, installed: Bool?, taskObserved = false
    var source = "", observedAt: Double?, windows: [QuotaWindow] = [], manualResets: Int?, tasks: [AgentTask] = []
    var fresh: Bool { guard let observedAt else { return false }; let age = Date().timeIntervalSince1970 - observedAt; return age >= -60 && age <= 300 }
    var remaining: Int? { fresh ? windows.first.flatMap { remaining(in: $0) } : nil }
    func remaining(in window: QuotaWindow) -> Int? {
        guard fresh, window.resetAt == nil || window.resetAt! > Date().timeIntervalSince1970 else { return nil }
        return window.remaining
    }
    var appState: String { opened == true ? "已打开" : opened == false ? "未打开" : "等待应用信号" }
    var taskState: String { tasks.first?.stateTitle ?? (taskObserved ? "已有任务信号" : "任务未提供") }
}
struct VoiceInfo: Identifiable {
    let id: String, name: String
    var installed = false, current = false, adapterReady = false, recording = false, microphoneSelected: Bool?
    var shortcut = "未提供", enabled: Bool?
}
enum ClientFailure: LocalizedError {
    case message(String)
    var errorDescription: String? { if case .message(let text) = self { return text }; return nil }
}

@MainActor final class ClientModel: ObservableObject {
    @Published var connected = false
    @Published var serviceReady = false
    @Published var busy = false
    @Published var externalService = false
    @Published var transport = ""
    @Published var firmware = ""
    @Published var deviceID = ""
    @Published var voiceActive = false
    @Published var microphoneReady = false
    @Published var agents: [AgentInfo] = []
    @Published var voices: [VoiceInfo] = []
    @Published var selectedVoice = "doubao"
    @Published var currentInput = "等待检测"
    @Published var keyboardAccess: Bool?
    @Published var audioLoopback: Bool?
    @Published var helpersReady = false
    @Published var audioDriverOnDisk = false
    @Published var message = "正在检查本机连接…"
    @Published var lastUpdated: Date?
    @Published var error: String?
    @Published var loginEnabled = SMAppService.mainApp.status == .enabled
    @Published var bridgeVersion = ""
    @Published var externalPID: Int32?
    @Published var requestedPage: ClientPage?
    @Published var showMenuBar = UserDefaults.standard.object(forKey: "showMenuBar") as? Bool ?? true {
        didSet { UserDefaults.standard.set(showMenuBar, forKey: "showMenuBar") }
    }
    @Published var completionNotifications = UserDefaults.standard.bool(forKey: "completionNotifications")
    @Published var notificationStatus = "尚未请求"
    private var noticeID: String?
    private var firstDashboard = true
    let resourceRoot: URL
    let stateRoot = FileManager.default.homeDirectoryForCurrentUser.appendingPathComponent(".config/hachimodock-s3")
    private var worker: Process?, poller: Task<Void, Never>?, refreshing = false, stopping = false
    private var tick = 0, lastStart = Date.distantPast
    private let session: URLSession = {
        let config = URLSessionConfiguration.ephemeral
        config.timeoutIntervalForRequest = 3; config.timeoutIntervalForResource = 5
        return URLSession(configuration: config)
    }()
    var runtime: URL { resourceRoot.appendingPathComponent("runtime/python/bin/python3.12") }
    var bridgeRoot: URL { resourceRoot.appendingPathComponent("bridge/firmware-s3") }
    var tools: URL { bridgeRoot.appendingPathComponent("tools") }
    var openedAgents: [AgentInfo] { agents.filter { $0.opened == true } }
    var voiceInstalled: Bool { voices.first { $0.id == selectedVoice }?.installed == true }
    var selectedInput: VoiceInfo? { voices.first { $0.id == selectedVoice } }
    var voiceReady: Bool { connected && microphoneReady && keyboardAccess == true && audioLoopback == true && selectedInput?.adapterReady == true && selectedInput?.installed == true && selectedInput?.enabled == true && selectedInput?.microphoneSelected == true && selectedInput?.shortcut != "未提供" }
    var connectionTitle: String { connected ? "设备已连接" : serviceReady ? "等待设备连接" : "正在启动连接服务" }

    init(resources: URL) { resourceRoot = resources }
    deinit { poller?.cancel() }

    func start(takeOver: Bool = false) {
        poller = Task { [weak self] in
            guard let self else { return }
            if takeOver { await self.takeOver() } else { await self.ensureService() }
            while !Task.isCancelled {
                await self.refresh()
                try? await Task.sleep(for: .seconds(2))
            }
        }
    }

    private func controller() throws -> (token: String, pid: Int32) {
        let data = try Data(contentsOf: stateRoot.appendingPathComponent("controller.json"))
        guard let row = try JSONSerialization.jsonObject(with: data) as? [String: Any],
              let raw = row["url"] as? String, let url = URLComponents(string: raw),
              url.scheme == "http", url.host == "127.0.0.1", url.port == 21347,
              let token = url.fragment, !token.isEmpty, let pid = row["pid"] as? Int32 else {
            throw ClientFailure.message("本机连接信息无效，请重新启动客户端。")
        }
        return (token, pid)
    }

    func api(_ path: String, _ body: [String: Any] = [:]) async throws -> [String: Any] {
        let auth = try controller()
        guard path.hasPrefix("/api/"), let url = URL(string: "http://127.0.0.1:21347" + path) else {
            throw ClientFailure.message("不支持的本机操作。")
        }
        var req = URLRequest(url: url); req.httpMethod = "POST"
        req.setValue("application/json", forHTTPHeaderField: "Content-Type")
        req.setValue(auth.token, forHTTPHeaderField: "X-Hachi-Token")
        req.httpBody = try JSONSerialization.data(withJSONObject: body)
        let (data, response) = try await session.data(for: req)
        guard (response as? HTTPURLResponse)?.statusCode == 200,
              let value = try JSONSerialization.jsonObject(with: data) as? [String: Any] else {
            throw ClientFailure.message("本机服务尚未完成操作，请重新检测。")
        }
        return value
    }

    private func environment() -> [String: String] {
        var env = ProcessInfo.processInfo.environment
        env["PATH"] = resourceRoot.appendingPathComponent("runtime/node/bin").path + ":/usr/bin:/bin:/usr/sbin:/sbin:/usr/local/bin:/opt/homebrew/bin"
        env["PYTHONHOME"] = resourceRoot.appendingPathComponent("runtime/python").path
        env["PYTHONNOUSERSITE"] = "1"; env["PYTHONDONTWRITEBYTECODE"] = "1"
        env["PYTHONPATH"] = nil; env["NODE_PATH"] = nil; env["NODE_OPTIONS"] = nil
        env["SSL_CERT_FILE"] = resourceRoot.appendingPathComponent("runtime/python/lib/python3.12/site-packages/certifi/cacert.pem").path
        return env
    }

    func ensureService() async {
        if let status = try? await api("/api/status"), let auth = try? controller() {
            applyStatus(status); externalService = auth.pid != worker?.processIdentifier
            externalPID = externalService ? auth.pid : nil; serviceReady = true
            return
        }
        guard !stopping, worker?.isRunning != true, Date().timeIntervalSince(lastStart) > 5 else { return }
        lastStart = Date()
        do {
            try FileManager.default.createDirectory(at: stateRoot, withIntermediateDirectories: true,
                                                     attributes: [.posixPermissions: 0o700])
            let logURL = stateRoot.appendingPathComponent("client-bridge.log")
            if !FileManager.default.fileExists(atPath: logURL.path) {
                FileManager.default.createFile(atPath: logURL.path, contents: nil, attributes: [.posixPermissions: 0o600])
            }
            let log = try FileHandle(forWritingTo: logURL); try log.seekToEnd()
            let process = Process(); process.executableURL = runtime
            let noDevice = CommandLine.arguments.contains("--no-device")
            process.arguments = [tools.appendingPathComponent("voice_bridge.py").path, "--port", noDevice ? "agent-deck-no-device-test" : "/dev/cu.usbmodem-auto",
                                 "--transport", noDevice ? "usb" : "auto", "--service", "--parent-pid", String(getpid())]
            process.environment = environment(); process.currentDirectoryURL = bridgeRoot
            process.standardInput = FileHandle.nullDevice; process.standardOutput = log; process.standardError = log
            try process.run(); try? log.close(); worker = process
            externalService = false; externalPID = nil; message = "正在连接设备…"; error = nil
        } catch { self.error = "连接服务未能启动：\(error.localizedDescription)" }
    }

    private func applyStatus(_ value: [String: Any]) {
        connected = value["connected"] as? Bool ?? false
        transport = value["transport"] as? String ?? ""
        voiceActive = value["voice"] as? Bool ?? false
        microphoneReady = value["usbMicrophone"] as? Bool ?? false
        bridgeVersion = value["hostBridgeVersion"] as? String ?? value["voiceBridgeVersion"] as? String ?? ""
        let device = value["device"] as? [String: Any] ?? [:]
        firmware = device["fw"] as? String ?? ""; deviceID = device["boardDeviceId"] as? String ?? ""
        if let reason = value["voiceError"] as? String, !reason.isEmpty {
            message = "语音准备未完成，请在语音输入页面检查权限和音频组件。"
        } else { message = voiceActive ? "正在语音输入，结束后请自行确认发送。" : connected ? "时间、Agent 状态与可用额度正在同步。" : "连接 USB；首次蓝牙连接请按系统提示配对。" }
    }

    func refresh(force: Bool = false) async {
        guard !refreshing, !stopping else { return }; refreshing = true
        defer { refreshing = false }
        do {
            applyStatus(try await api("/api/status")); serviceReady = true; lastUpdated = Date()
            tick += 1
            if force || tick % 3 == 1 {
                async let catalog = api("/api/agents")
                async let dashboard = api("/api/dashboard")
                let (a, d) = try await (catalog, dashboard); applyAgents(a, d)
                if let setup = try? await api("/api/setup") {
                    keyboardAccess = setup["keyboardAccess"] as? Bool
                    audioLoopback = setup["audioLoopback"] as? Bool
                    audioDriverOnDisk = setup["audioDriverOnDisk"] as? Bool ?? false
                    helpersReady = setup["helpersReady"] as? Bool ?? false
                }
                if let inputs = try? await api("/api/voice-inputs") { applyVoices(inputs) }
            }
        } catch {
            serviceReady = false; connected = false; microphoneReady = false
            await ensureService()
        }
        loginEnabled = SMAppService.mainApp.status == .enabled
    }

    private func applyAgents(_ catalog: [String: Any], _ dashboard: [String: Any]) {
        let status = catalog["status"] as? [String: Any] ?? [:]
        let statuses = status["agents"] as? [[String: Any]] ?? []
        let desk = dashboard["dashboard"] as? [String: Any] ?? [:]
        let quotas = desk["providers"] as? [[String: Any]] ?? []
        let presence = catalog["presence"] as? [String: Any] ?? [:]
        let opened = presence["agents"] as? [String: Any] ?? [:]
        let installed = presence["installed"] as? [String: Bool] ?? [:]
        let sessions = dashboard["sessions"] as? [[String: Any]] ?? []
        agents = (catalog["agents"] as? [[String: Any]] ?? []).compactMap { row in
            guard let id = row["id"] as? String, let name = row["name"] as? String else { return nil }
            let state = statuses.first { $0["id"] as? String == id } ?? [:]
            let quota = quotas.first { $0["name"] as? String == name } ?? [:]
            let windows = (quota["windows"] as? [Any] ?? []).enumerated().map { index, raw -> QuotaWindow in
                let w = raw as? [String: Any] ?? [:]
                let value = w["remaining"] as? Int
                return QuotaWindow(id: index, remaining: value.flatMap { (0...100).contains($0) ? $0 : nil }, resetAt: w["resetAt"] as? Double, minutes: w["windowDurationMins"] as? Int)
            }
            let tasks = sessions.filter { $0["agent"] as? String == name }.compactMap { task -> AgentTask? in
                guard let id = task["id"] as? String else { return nil }
                return AgentTask(id: id, title: task["title"] as? String ?? name, state: task["state"] as? String ?? "unknown", updated: task["updated"] as? Double)
            }
            return AgentInfo(id: id, name: name, opened: state["appRunning"] as? Bool ?? opened[id] as? Bool,
                installed: installed[id], taskObserved: state["taskObserved"] as? Bool ?? false,
                source: quota["source"] as? String ?? "", observedAt: quota["observedAt"] as? Double,
                windows: windows, manualResets: quota["manualResets"] as? Int, tasks: tasks)
        }.sorted { ($0.opened == true ? 0 : $0.installed == true ? 1 : 2, $0.name.localizedLowercase) < ($1.opened == true ? 0 : $1.installed == true ? 1 : 2, $1.name.localizedLowercase) }
        let next = desk["noticeId"] as? String
        if !firstDashboard, connected, completionNotifications, let next, next != noticeID {
            let content = UNMutableNotificationContent(); content.title = "Agent 任务更新"
            content.body = "任务已完成或需要处理。打开 DeckMate 查看。"
            UNUserNotificationCenter.current().add(UNNotificationRequest(identifier: next, content: content, trigger: nil))
        }
        firstDashboard = false; if let next { noticeID = next }
    }

    private func applyVoices(_ data: [String: Any]) {
        selectedVoice = data["selectedProvider"] as? String ?? "doubao"
        currentInput = (data["current"] as? [String: Any])?["name"] as? String ?? "未提供"
        voices = (data["providers"] as? [[String: Any]] ?? []).compactMap { row in
            guard let id = row["id"] as? String, let name = row["name"] as? String else { return nil }
            let shortcut = row["shortcut"] as? [String: Any] ?? [:]
            return VoiceInfo(id: id, name: name, installed: row["installed"] as? Bool ?? false,
                current: row["current"] as? Bool ?? false, adapterReady: row["adapterReady"] as? Bool ?? false,
                recording: row["recording"] as? Bool ?? false, microphoneSelected: row["microphoneSelected"] as? Bool, shortcut: shortcut["display"] as? String ?? "未提供",
                enabled: row["voiceEnabled"] as? Bool)
        }
    }

    func takeOver() async {
        guard !busy else { return }; busy = true; defer { busy = false }
        do {
            if let status = try? await api("/api/status") {
                guard status["voice"] as? Bool != true, status["dictationState"] as? String != "preparing_input" else {
                    throw ClientFailure.message("请先结束当前语音输入，再切换到客户端。")
                }
                let pid = try controller().pid
                if pid != worker?.processIdentifier {
                    let task = Process(), pipe = Pipe(); task.executableURL = URL(fileURLWithPath: "/bin/ps")
                    task.arguments = ["-p", String(pid), "-o", "uid=,command="]; task.standardOutput = pipe
                    try task.run(); task.waitUntilExit()
                    let command = String(decoding: pipe.fileHandleForReading.readDataToEndOfFile(), as: UTF8.self)
                    let fields = command.split(maxSplits: 1, whereSeparator: { $0.isWhitespace })
                    guard fields.count == 2, fields[0] == String(getuid()), fields[1].contains("/tools/voice_bridge.py") else {
                        throw ClientFailure.message("当前服务无法确认归属，请从原启动入口停止桥接。")
                    }
                    kill(pid, SIGTERM)
                    for _ in 0..<50 { if kill(pid, 0) != 0 { break }; try await Task.sleep(for: .milliseconds(100)) }
                    guard kill(pid, 0) != 0 else { throw ClientFailure.message("原桥接仍在退出，请稍后重新接管。") }
                }
            }
            serviceReady = false; externalService = false; lastStart = .distantPast
            await ensureService(); tick = 0; error = nil
        } catch { self.error = error.localizedDescription }
    }

    func requestKeyboardPermission() { _ = CGRequestPostEventAccess(); open("x-apple.systempreferences:com.apple.preference.security?Privacy_Accessibility") }
    func open(_ raw: String) { if let url = URL(string: raw) { NSWorkspace.shared.open(url) } }
    func advancedSettings() { if let auth = try? controller() { open("http://127.0.0.1:21347/#" + auth.token) } }
    func selectVoice(_ id: String) async {
        busy = true; defer { busy = false }
        do { _ = try await api("/api/voice-input/select", ["provider": id]); error = nil; await refresh(force: true) }
        catch { self.error = error.localizedDescription }
    }
    func setLogin(_ enabled: Bool) {
        do { if enabled { try SMAppService.mainApp.register() } else { try SMAppService.mainApp.unregister() }; loginEnabled = SMAppService.mainApp.status == .enabled }
        catch { self.error = "登录时启动未能更新，请在系统设置的登录项中检查。" }
    }
    func setNotifications(_ enabled: Bool) async {
        if enabled {
            do {
                completionNotifications = try await UNUserNotificationCenter.current().requestAuthorization(options: [.alert, .sound])
                notificationStatus = completionNotifications ? "已允许" : "系统未允许"
            } catch { self.error = "通知授权未完成，请在系统设置中检查。"; completionNotifications = false }
        } else { completionNotifications = false }
        UserDefaults.standard.set(completionNotifications, forKey: "completionNotifications")
    }
    func readNotificationStatus() async {
        let status = await UNUserNotificationCenter.current().notificationSettings()
        notificationStatus = status.authorizationStatus == .authorized ? "已允许" : status.authorizationStatus == .notDetermined ? "尚未请求" : "系统未允许"
    }
    func stopOwned() async {
        stopping = true; poller?.cancel()
        guard let child = worker, child.isRunning else { return }
        child.terminate()
        for _ in 0..<50 { if !child.isRunning { return }; try? await Task.sleep(for: .milliseconds(100)) }
        if child.isRunning { kill(child.processIdentifier, SIGKILL) }
    }
    func exportDiagnostics() {
        let panel = NSSavePanel(); panel.nameFieldStringValue = "Agent-Deck-诊断.json"; panel.allowedContentTypes = [.json]
        guard panel.runModal() == .OK, let url = panel.url else { return }
        let report: [String: Any] = ["appVersion": "0.1.1", "macOS": ProcessInfo.processInfo.operatingSystemVersionString,
            "architecture": "arm64", "connected": connected, "transport": transport, "firmware": firmware,
            "bridgeVersion": bridgeVersion, "microphoneReady": microphoneReady,
            "keyboardAccess": keyboardAccess as Any? ?? NSNull(), "audioLoopback": audioLoopback as Any? ?? NSNull(),
            "openedAgentCount": openedAgents.count, "externalBridge": externalService]
        do { try JSONSerialization.data(withJSONObject: report, options: [.prettyPrinted, .sortedKeys]).write(to: url, options: .atomic) }
        catch { self.error = "诊断文件未能保存。" }
    }
}
