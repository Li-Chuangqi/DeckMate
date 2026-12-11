import AppKit
import Combine
import SwiftUI

@MainActor final class AppDelegate: NSObject, NSApplicationDelegate, NSWindowDelegate {
    private var statusItem: NSStatusItem!, window: NSWindow!, model: ClientModel!
    private var statusObserver: AnyCancellable?
    private var menuObserver: AnyCancellable?
    private var settingsWindow: NSWindow?
    private var shutdownComplete = false
    private var quitting = false
    func applicationDidFinishLaunching(_ notification: Notification) {
        let others = NSRunningApplication.runningApplications(withBundleIdentifier: Bundle.main.bundleIdentifier ?? "")
            .filter { $0.processIdentifier != getpid() }
        if let existing = others.first { existing.activate(options: [.activateAllWindows]); NSApp.terminate(nil); return }
        guard let resources = Bundle.main.resourceURL else { NSApp.terminate(nil); return }
        model = ClientModel(resources: resources)
        statusItem = NSStatusBar.system.statusItem(withLength: NSStatusItem.squareLength)
        statusItem.button?.image = menuMark()
        statusItem.button?.image?.isTemplate = true; statusItem.button?.toolTip = "DeckMate"
        let menu = NSMenu()
        menu.addItem(withTitle: "打开 DeckMate", action: #selector(showWindow), keyEquivalent: "")
        menu.addItem(.separator())
        let status = NSMenuItem(title: "正在连接…", action: nil, keyEquivalent: ""); menu.addItem(status)
        menu.addItem(withTitle: "重新检测", action: #selector(refresh), keyEquivalent: "r")
        menu.addItem(withTitle: "语音输入设置…", action: #selector(showVoice), keyEquivalent: "")
        menu.addItem(withTitle: "设置…", action: #selector(showSettings), keyEquivalent: ",")
        menu.addItem(.separator()); menu.addItem(withTitle: "退出 DeckMate", action: #selector(quit), keyEquivalent: "q")
        for item in menu.items where item.action != nil { item.target = self }
        statusItem.menu = menu
        menuObserver = model.$showMenuBar.sink { [weak self] shown in self?.statusItem.isVisible = shown }
        let mainMenu = NSMenu(), appItem = NSMenuItem(), appMenu = NSMenu(title: "DeckMate")
        appMenu.addItem(withTitle: "关于 DeckMate", action: #selector(NSApplication.orderFrontStandardAboutPanel(_:)), keyEquivalent: "")
        appMenu.addItem(.separator())
        let preferences = appMenu.addItem(withTitle: "设置…", action: #selector(showSettings), keyEquivalent: ","); preferences.target = self
        appMenu.addItem(.separator()); appMenu.addItem(withTitle: "退出 DeckMate", action: #selector(quit), keyEquivalent: "q").target = self
        appItem.submenu = appMenu; mainMenu.addItem(appItem)
        let editItem = NSMenuItem(), editMenu = NSMenu(title: "编辑")
        for (title, action, key) in [("撤销", "undo:", "z"), ("剪切", "cut:", "x"), ("复制", "copy:", "c"), ("粘贴", "paste:", "v"), ("全选", "selectAll:", "a")] {
            editMenu.addItem(withTitle: title, action: Selector(action), keyEquivalent: key)
        }
        editItem.submenu = editMenu; mainMenu.addItem(editItem); NSApp.mainMenu = mainMenu
        statusObserver = model.$connected.combineLatest(model.$transport).sink { connected, transport in
            status.title = connected ? (transport == "Bluetooth LE" ? "蓝牙已连接" : "USB 已连接") : "等待设备连接"
        }
        window = NSWindow(contentRect: NSRect(x: 0, y: 0, width: 1060, height: 710), styleMask: [.titled, .closable, .miniaturizable, .resizable], backing: .buffered, defer: false)
        window.title = "DeckMate"; window.minSize = NSSize(width: 760, height: 560)
        window.contentView = NSHostingView(rootView: ClientView(model: model, openSettings: { [weak self] in self?.showSettings() })); window.delegate = self
        window.setFrameAutosaveName("AgentDeckMainWindow"); window.center()
        model.start(takeOver: CommandLine.arguments.contains("--take-over"))
        if !CommandLine.arguments.contains("--background") { showWindow() }
        if let index = CommandLine.arguments.firstIndex(of: "--capture-window"), index + 1 < CommandLine.arguments.count {
            let destination = CommandLine.arguments[index + 1]
            Task { try? await Task.sleep(for: .seconds(10)); self.capture(destination) }
        }
        if let index = CommandLine.arguments.firstIndex(of: "--capture-pages"), index + 1 < CommandLine.arguments.count {
            let directory = URL(fileURLWithPath: CommandLine.arguments[index + 1])
            Task {
                try? FileManager.default.createDirectory(at: directory, withIntermediateDirectories: true)
                try? await Task.sleep(for: .seconds(6))
                window.setContentSize(NSSize(width: 1060, height: 710))
                captureStatusMark(directory.appendingPathComponent("status-icon.png"))
                await model.refresh(force: true)
                let pages: [(ClientPage, String)] = [(.device,"device"),(.agents,"agents"),(.voice,"voice"),(.firmware,"firmware"),(.diagnostics,"diagnostics")]
                for (page, name) in pages {
                    model.requestedPage = page; try? await Task.sleep(for: .milliseconds(600))
                    capture(directory.appendingPathComponent(name + ".png").path)
                }
                model.requestedPage = .device
                window.appearance = NSAppearance(named: .darkAqua)
                try? await Task.sleep(for: .milliseconds(600)); capture(directory.appendingPathComponent("device-dark.png").path)
                window.appearance = nil
                window.setContentSize(NSSize(width: 760, height: 560))
                try? await Task.sleep(for: .milliseconds(600)); capture(directory.appendingPathComponent("device-compact.png").path)
                window.setContentSize(NSSize(width: 1060, height: 710))
                showSettings(); try? await Task.sleep(for: .milliseconds(600))
                capture(directory.appendingPathComponent("settings.png").path, from: settingsWindow)
                let category = UserDefaults.standard.string(forKey: "settingsCategory") ?? "通用"
                UserDefaults.standard.set("隐私", forKey: "settingsCategory")
                try? await Task.sleep(for: .milliseconds(600)); capture(directory.appendingPathComponent("settings-privacy.png").path, from: settingsWindow)
                UserDefaults.standard.set(category, forKey: "settingsCategory")
                settingsWindow?.orderOut(nil)
                if let agent = model.agents.first {
                    let detail = NSWindow(contentRect: NSRect(x: 0, y: 0, width: 558, height: 638), styleMask: [.titled, .closable], backing: .buffered, defer: false)
                    detail.isReleasedWhenClosed = false
                    detail.contentView = NSHostingView(rootView: AgentDetail(model: model, agentID: agent.id)); detail.makeKeyAndOrderFront(nil)
                    try? await Task.sleep(for: .milliseconds(600)); capture(directory.appendingPathComponent("agent-detail.png").path, from: detail); detail.orderOut(nil)
                }
                let intro = NSWindow(contentRect: NSRect(x: 0, y: 0, width: 584, height: 549), styleMask: [.titled, .closable], backing: .buffered, defer: false)
                intro.isReleasedWhenClosed = false
                intro.contentView = NSHostingView(rootView: OnboardingView(model: model, finish: {})); intro.makeKeyAndOrderFront(nil)
                try? await Task.sleep(for: .milliseconds(600)); capture(directory.appendingPathComponent("onboarding.png").path, from: intro)
                intro.orderOut(nil)
                if CommandLine.arguments.contains("--exit-after-capture") { quit() }
            }
        }
    }
    private func menuMark() -> NSImage {
        let image = NSImage(size: NSSize(width: 20, height: 20), flipped: false) { _ in
            let head = NSBezierPath()
            head.move(to: NSPoint(x: 4, y: 2))
            head.curve(to: NSPoint(x: 2, y: 11), controlPoint1: NSPoint(x: 0.5, y: 4), controlPoint2: NSPoint(x: 1, y: 8))
            head.curve(to: NSPoint(x: 5, y: 15), controlPoint1: NSPoint(x: 2.5, y: 13), controlPoint2: NSPoint(x: 4, y: 14))
            head.curve(to: NSPoint(x: 5.2, y: 11.8), controlPoint1: NSPoint(x: 4.6, y: 14), controlPoint2: NSPoint(x: 4.5, y: 12.5))
            head.curve(to: NSPoint(x: 14.5, y: 19), controlPoint1: NSPoint(x: 7, y: 16), controlPoint2: NSPoint(x: 12, y: 19))
            head.curve(to: NSPoint(x: 13.5, y: 14), controlPoint1: NSPoint(x: 16, y: 19), controlPoint2: NSPoint(x: 12.5, y: 15))
            head.curve(to: NSPoint(x: 17, y: 16), controlPoint1: NSPoint(x: 15.2, y: 13), controlPoint2: NSPoint(x: 16, y: 16))
            head.curve(to: NSPoint(x: 16.5, y: 2.3), controlPoint1: NSPoint(x: 20.5, y: 12), controlPoint2: NSPoint(x: 20, y: 5))
            head.curve(to: NSPoint(x: 4, y: 2), controlPoint1: NSPoint(x: 13.5, y: 0.2), controlPoint2: NSPoint(x: 7, y: 0.2)); head.close()
            NSColor.black.setFill(); head.fill()
            NSGraphicsContext.current?.cgContext.setBlendMode(.clear)
            let left = NSBezierPath(); left.move(to: NSPoint(x: 4.7, y: 9.5)); left.line(to: NSPoint(x: 9, y: 7.5))
            left.curve(to: NSPoint(x: 4.7, y: 9.5), controlPoint1: NSPoint(x: 7.9, y: 4.2), controlPoint2: NSPoint(x: 4.5, y: 5.8)); left.fill()
            let right = NSBezierPath(); right.move(to: NSPoint(x: 11, y: 7.5)); right.line(to: NSPoint(x: 15.6, y: 10))
            right.curve(to: NSPoint(x: 11, y: 7.5), controlPoint1: NSPoint(x: 15.9, y: 5.7), controlPoint2: NSPoint(x: 12.6, y: 4.2)); right.fill()
            NSGraphicsContext.current?.cgContext.setBlendMode(.normal)
            return true
        }
        image.accessibilityDescription = "DeckMate"; image.isTemplate = true; return image
    }
    @objc func showWindow() { window?.makeKeyAndOrderFront(nil); NSApp.activate(ignoringOtherApps: true) }
    @objc func showSettings() {
        if settingsWindow == nil {
            let settings = NSWindow(contentRect: NSRect(x: 0, y: 0, width: 568, height: 418), styleMask: [.titled, .closable], backing: .buffered, defer: false)
            settings.title = "DeckMate 设置"; settings.isReleasedWhenClosed = false
            settings.contentView = NSHostingView(rootView: ClientSettings(model: model)); settings.center(); settings.delegate = self
            settingsWindow = settings
        }
        settingsWindow?.makeKeyAndOrderFront(nil); NSApp.activate(ignoringOtherApps: true)
    }
    @objc func showVoice() { model.requestedPage = .voice; showWindow() }
    @objc func refresh() { Task { await model?.refresh(force: true) } }
    @objc func quit() {
        guard !quitting else { return }; quitting = true
        Task {
            await model?.stopOwned(); shutdownComplete = true
            DispatchQueue.main.async { NSApp.terminate(nil) }
        }
    }
    func applicationShouldHandleReopen(_ sender: NSApplication, hasVisibleWindows flag: Bool) -> Bool { showWindow(); return true }
    func windowShouldClose(_ sender: NSWindow) -> Bool { sender.orderOut(nil); return false }
    func applicationShouldTerminate(_ sender: NSApplication) -> NSApplication.TerminateReply {
        guard !shutdownComplete, let model else { return .terminateNow }
        Task { await model.stopOwned(); NSApp.reply(toApplicationShouldTerminate: true) }
        return .terminateLater
    }
    private func captureStatusMark(_ url: URL) {
        let bitmap = NSBitmapImageRep(bitmapDataPlanes: nil, pixelsWide: 640, pixelsHigh: 240, bitsPerSample: 8, samplesPerPixel: 4, hasAlpha: true, isPlanar: false, colorSpaceName: .deviceRGB, bytesPerRow: 0, bitsPerPixel: 0)!
        NSGraphicsContext.saveGraphicsState(); NSGraphicsContext.current = NSGraphicsContext(bitmapImageRep: bitmap)
        let context = NSGraphicsContext.current!.cgContext
        let mark = menuMark()
        if let glyph = mark.cgImage(forProposedRect: nil, context: nil, hints: nil) {
            for column in 0..<2 {
                let x = CGFloat(column * 320)
                (column == 0 ? NSColor.white : NSColor(calibratedWhite: 0.13, alpha: 1)).setFill()
                NSRect(x: x, y: 0, width: 320, height: 240).fill()
                for (index, size) in [20.0, 32.0, 64.0].enumerated() {
                    let rect = NSRect(x: x + CGFloat([42, 118, 210][index]), y: 105 - size / 2, width: size, height: size)
                    context.saveGState(); context.clip(to: rect, mask: glyph)
                    (column == 0 ? NSColor.black : NSColor.white).setFill(); rect.fill(); context.restoreGState()
                    let label = "\(Int(size)) px"
                    label.draw(at: NSPoint(x: rect.midX - 17, y: 44), withAttributes: [.font: NSFont.systemFont(ofSize: 11), .foregroundColor: column == 0 ? NSColor.darkGray : NSColor.lightGray])
                }
            }
        }
        NSGraphicsContext.restoreGraphicsState()
        try? bitmap.representation(using: .png, properties: [:])?.write(to: url)
    }
    private func capture(_ path: String, from target: NSWindow? = nil) {
        guard let view = (target ?? window).contentView, let bitmap = view.bitmapImageRepForCachingDisplay(in: view.bounds) else { return }
        view.cacheDisplay(in: view.bounds, to: bitmap)
        try? bitmap.representation(using: .png, properties: [:])?.write(to: URL(fileURLWithPath: path))
        try? FileManager.default.setAttributes([.posixPermissions: 0o600], ofItemAtPath: path)
    }
}

@main struct AgentDeckMain {
    @MainActor static func main() {
        let application = NSApplication.shared
        application.setActivationPolicy(.accessory)
        let delegate = AppDelegate(); application.delegate = delegate
        withExtendedLifetime(delegate) { application.run() }
    }
}
