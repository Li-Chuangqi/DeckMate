// Sends 48 kHz stereo signed-16-bit PCM from stdin ONLY to the named loopback.
// No microphone permission, recording file, or default-output changes required.
import Foundation
import CoreAudio
import AudioToolbox

struct AudioFailure: Error { let message: String }
func check(_ status: OSStatus, _ name: String) throws {
    if status != noErr { throw AudioFailure(message: "\(name):\(status)") }
}
func address(_ selector: AudioObjectPropertySelector, _ scope: AudioObjectPropertyScope = kAudioObjectPropertyScopeGlobal) -> AudioObjectPropertyAddress {
    AudioObjectPropertyAddress(mSelector: selector, mScope: scope, mElement: kAudioObjectPropertyElementMain)
}
func stringProperty(_ id: AudioObjectID, _ selector: AudioObjectPropertySelector) throws -> String {
    var a = address(selector); var value: Unmanaged<CFString>?
    var size = UInt32(MemoryLayout<CFString>.size)
    try check(AudioObjectGetPropertyData(id, &a, 0, nil, &size, &value), "string")
    guard let value = value else { throw AudioFailure(message: "missing_string") }
    return value.takeRetainedValue() as String
}
func channels(_ id: AudioObjectID, _ scope: AudioObjectPropertyScope) -> Int {
    var a = address(kAudioDevicePropertyStreamConfiguration, scope); var size: UInt32 = 0
    guard AudioObjectGetPropertyDataSize(id, &a, 0, nil, &size) == noErr else { return 0 }
    let memory = UnsafeMutableRawPointer.allocate(byteCount: Int(size), alignment: MemoryLayout<AudioBufferList>.alignment)
    defer { memory.deallocate() }
    guard AudioObjectGetPropertyData(id, &a, 0, nil, &size, memory) == noErr else { return 0 }
    return UnsafeMutableAudioBufferListPointer(memory.assumingMemoryBound(to: AudioBufferList.self)).reduce(0) { $0 + Int($1.mNumberChannels) }
}
func devices() throws -> [(id: AudioDeviceID, uid: String, name: String)] {
    var a = address(kAudioHardwarePropertyDevices); var size: UInt32 = 0
    try check(AudioObjectGetPropertyDataSize(AudioObjectID(kAudioObjectSystemObject), &a, 0, nil, &size), "deviceSize")
    var ids = [AudioDeviceID](repeating: 0, count: Int(size) / MemoryLayout<AudioDeviceID>.size)
    try check(AudioObjectGetPropertyData(AudioObjectID(kAudioObjectSystemObject), &a, 0, nil, &size, &ids), "devices")
    return try ids.map { ($0, try stringProperty($0, kAudioDevicePropertyDeviceUID), try stringProperty($0, kAudioObjectPropertyName)) }
}
func defaultInput() throws -> AudioDeviceID {
    var a = address(kAudioHardwarePropertyDefaultInputDevice); var value: AudioDeviceID = 0
    var size = UInt32(MemoryLayout<AudioDeviceID>.size)
    try check(AudioObjectGetPropertyData(AudioObjectID(kAudioObjectSystemObject), &a, 0, nil, &size, &value), "defaultInput")
    return value
}
final class PCMBuffer: @unchecked Sendable {
    let lock = NSLock(); var data = Data(); var eof = false
    var overflow = false; var frames: UInt64 = 0
    func append(_ chunk: Data) {
        lock.lock(); defer { lock.unlock() }
        // A stalled consumer fails the session; never accumulate stale speech.
        if data.count + chunk.count > 192000 { overflow = true; eof = true; return }
        data.append(chunk)
    }
    func fill(_ buffer: AudioQueueBufferRef) {
        lock.lock(); defer { lock.unlock() }
        let count = min(data.count, 3840)
        if count > 0 { data.copyBytes(to: buffer.pointee.mAudioData.assumingMemoryBound(to: UInt8.self), count: count); data.removeFirst(count) }
        if count < 3840 { memset(buffer.pointee.mAudioData.advanced(by: count), 0, 3840 - count) }
        frames += UInt64(count / 4); buffer.pointee.mAudioDataByteSize = 3840
    }
}
let callback: AudioQueueOutputCallback = { context, queue, buffer in
    guard let context = context else { return }
    Unmanaged<PCMBuffer>.fromOpaque(context).takeUnretainedValue().fill(buffer)
    AudioQueueEnqueueBuffer(queue, buffer, 0, nil)
}
func main() throws {
    let args = CommandLine.arguments; let list = try devices()
    if args.count == 2 && args[1] == "input-clients" {
        var a = address(kAudioHardwarePropertyProcessObjectList); var size: UInt32 = 0
        try check(AudioObjectGetPropertyDataSize(AudioObjectID(kAudioObjectSystemObject), &a, 0, nil, &size), "processSize")
        var ids = [AudioObjectID](repeating: 0, count: Int(size) / MemoryLayout<AudioObjectID>.size)
        try check(AudioObjectGetPropertyData(AudioObjectID(kAudioObjectSystemObject), &a, 0, nil, &size, &ids), "processes")
        var rows = [[String: Any]]()
        for id in ids {
            var running: UInt32 = 0; var n = UInt32(MemoryLayout<UInt32>.size)
            var p = address(kAudioProcessPropertyIsRunningInput)
            if AudioObjectGetPropertyData(id, &p, 0, nil, &n, &running) != noErr || running == 0 { continue }
            var pid: pid_t = 0; n = UInt32(MemoryLayout<pid_t>.size); p = address(kAudioProcessPropertyPID)
            try check(AudioObjectGetPropertyData(id, &p, 0, nil, &n, &pid), "pid")
            p = address(kAudioProcessPropertyDevices, kAudioObjectPropertyScopeInput); n = 0
            try check(AudioObjectGetPropertyDataSize(id, &p, 0, nil, &n), "inputDeviceSize")
            var inputs = [AudioDeviceID](repeating: 0, count: Int(n) / MemoryLayout<AudioDeviceID>.size)
            try check(AudioObjectGetPropertyData(id, &p, 0, nil, &n, &inputs), "inputDevices")
            let uids = try inputs.map { try stringProperty($0, kAudioDevicePropertyDeviceUID) }
            rows.append(["pid": pid, "bundle": try stringProperty(id, kAudioProcessPropertyBundleID), "inputUIDs": uids])
        }
        print(String(data: try JSONSerialization.data(withJSONObject: rows), encoding: .utf8)!); return
    }
    if args.count == 2 && args[1] == "devices" {
        let current = try defaultInput()
        let rows: [[String: Any]] = list.map { ["id": $0.id, "uid": $0.uid, "name": $0.name, "inputs": channels($0.id, kAudioObjectPropertyScopeInput), "outputs": channels($0.id, kAudioObjectPropertyScopeOutput), "defaultInput": $0.id == current] }
        print(String(data: try JSONSerialization.data(withJSONObject: rows), encoding: .utf8)!); return
    }
    guard args.count == 3, let device = list.first(where: { $0.uid == args[2] }) else { throw AudioFailure(message: "device_not_found") }
    if args[1] == "select-input" {
        guard channels(device.id, kAudioObjectPropertyScopeInput) > 0 else { throw AudioFailure(message: "not_input") }
        var a = address(kAudioHardwarePropertyDefaultInputDevice); var id = device.id
        try check(AudioObjectSetPropertyData(AudioObjectID(kAudioObjectSystemObject), &a, 0, nil, UInt32(MemoryLayout<AudioDeviceID>.size), &id), "selectInput")
        print("{\"ok\":true}"); return
    }
    // Fail closed: never send ESP32 microphone audio to speakers/headphones.
    guard args[1] == "stream", device.name == "BlackHole 2ch", channels(device.id, kAudioObjectPropertyScopeOutput) == 2 else { throw AudioFailure(message: "loopback_required") }
    let ring = PCMBuffer()
    var format = AudioStreamBasicDescription(mSampleRate: 48000, mFormatID: kAudioFormatLinearPCM, mFormatFlags: kLinearPCMFormatFlagIsSignedInteger | kAudioFormatFlagIsPacked, mBytesPerPacket: 4, mFramesPerPacket: 1, mBytesPerFrame: 4, mChannelsPerFrame: 2, mBitsPerChannel: 16, mReserved: 0)
    var optionalQueue: AudioQueueRef?
    try check(AudioQueueNewOutput(&format, callback, Unmanaged.passUnretained(ring).toOpaque(), nil, nil, 0, &optionalQueue), "newOutput")
    guard let queue = optionalQueue else { throw AudioFailure(message: "no_queue") }
    defer { AudioQueueStop(queue, true); AudioQueueDispose(queue, true) }
    let uid = device.uid as CFString
    var uidPointer = Unmanaged.passUnretained(uid).toOpaque()
    try withExtendedLifetime(uid) {
        try check(AudioQueueSetProperty(queue, kAudioQueueProperty_CurrentDevice, &uidPointer, UInt32(MemoryLayout<CFString>.size)), "routeLoopback")
    }
    for _ in 0..<3 {
        var buffer: AudioQueueBufferRef?
        try check(AudioQueueAllocateBuffer(queue, 3840, &buffer), "buffer")
        ring.fill(buffer!); try check(AudioQueueEnqueueBuffer(queue, buffer!, 0, nil), "enqueue")
    }
    try check(AudioQueueStart(queue, nil), "start")
    print("{\"ready\":true}"); fflush(stdout)
    while true {
        let chunk = FileHandle.standardInput.availableData
        if chunk.isEmpty { break }
        ring.append(chunk)
        if ring.overflow { throw AudioFailure(message: "loopback_backpressure") }
    }
}
do { try main() } catch {
    let message = (error as? AudioFailure)?.message ?? "audio_failure"
    FileHandle.standardError.write(Data((message + "\n").utf8)); exit(1)
}
