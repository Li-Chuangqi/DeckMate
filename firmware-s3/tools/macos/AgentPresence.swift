// Application metadata only. No windows, titles, prompts, command arguments or input.
import AppKit
import Foundation
import Darwin

struct Agent: Decodable { let id: String; let category: String; let bundles: [String]; let apps: [String]; let cli: [String] }
guard CommandLine.arguments.count == 2,
      let data = try? Data(contentsOf: URL(fileURLWithPath: CommandLine.arguments[1])), data.count < 131072,
      let catalog = try? JSONDecoder().decode([Agent].self, from: data), catalog.count <= 64 else { exit(1) }
let running = NSWorkspace.shared.runningApplications.filter {
    !$0.isTerminated && $0.activationPolicy == .regular
}
// Give a verified bundle id priority over display-name aliases, so one app
// cannot create duplicate rows after a product rename.
var appAgents = Set<String>()
for app in running {
    let match = catalog.first { $0.bundles.contains(app.bundleIdentifier ?? "") }
        ?? catalog.first { $0.apps.contains { $0.lowercased() == app.localizedName?.lowercased() } }
    if let match { appAgents.insert(match.id) }
}
let process = Process(), output = Pipe()
process.executableURL = URL(fileURLWithPath: "/bin/ps")
process.arguments = ["-axo", "comm="]
process.standardOutput = output; process.standardError = FileHandle.nullDevice
do { try process.run() } catch { exit(1) }
let bytes = output.fileHandleForReading.readDataToEndOfFile()
process.waitUntilExit()
guard process.terminationStatus == 0, bytes.count < 2 * 1024 * 1024,
      let text = String(data: bytes, encoding: .utf8) else { exit(1) }
// Exact executable names exclude helpers and monitor scripts; no argv is read.
let names = Set(text.split(separator: "\n").map {
    URL(fileURLWithPath: $0.trimmingCharacters(in: .whitespaces)).lastPathComponent.lowercased()
})
var states: [String: Any] = [:]
var installed: [String: Bool] = [:]
let searchPaths = (ProcessInfo.processInfo.environment["PATH"] ?? "/usr/bin:/bin").split(separator: ":").map(String.init)
    + ["/opt/homebrew/bin", "/usr/local/bin", NSHomeDirectory() + "/.local/bin", NSHomeDirectory() + "/.cargo/bin"]
for agent in catalog {
    installed[agent.id] = appAgents.contains(agent.id)
        || agent.bundles.contains { NSWorkspace.shared.urlForApplication(withBundleIdentifier: $0) != nil }
        || agent.apps.contains { name in
            ["/Applications", NSHomeDirectory() + "/Applications"].contains {
                FileManager.default.fileExists(atPath: $0 + "/" + name + ".app")
            }
        }
        || agent.cli.contains { name in
            names.contains(name.lowercased()) || searchPaths.contains {
                FileManager.default.isExecutableFile(atPath: $0 + "/" + name)
            }
        }
    let observable = !agent.bundles.isEmpty || !agent.apps.isEmpty || !agent.cli.isEmpty
    if !observable { states[agent.id] = NSNull(); continue }
    let active = appAgents.contains(agent.id)
        || agent.cli.contains { names.contains($0.lowercased()) }
    // CLI absence cannot prove an IDE extension is closed.
    if active { states[agent.id] = true }
    else if agent.category == "extension" || agent.id == "copilot" { states[agent.id] = NSNull() }
    else { states[agent.id] = false }
}
let result = try JSONSerialization.data(withJSONObject: ["known": true, "agents": states, "installed": installed])
FileHandle.standardOutput.write(result); FileHandle.standardOutput.write(Data([10]))
