// Authenticated custom BLE byte transport. Standard audio profiles are not used.
import Foundation
import CoreBluetooth
import Darwin
let serviceID = CBUUID(string: "88DFA100-2C4B-4D42-942B-1AD12E050216")
let rxID = CBUUID(string: "88DFA101-2C4B-4D42-942B-1AD12E050216")
let txID = CBUUID(string: "88DFA102-2C4B-4D42-942B-1AD12E050216")
let infoID = CBUUID(string: "88DFA103-2C4B-4D42-942B-1AD12E050216")
func event(_ name: String, _ extra: [String: String] = [:]) {
    var row = extra; row["event"] = name
    if let data = try? JSONSerialization.data(withJSONObject: row) {
        FileHandle.standardError.write(data); FileHandle.standardError.write(Data([10]))
    }
}
final class BLEPipe: NSObject, CBCentralManagerDelegate, CBPeripheralDelegate {
    var manager: CBCentralManager!
    var peer: CBPeripheral?
    var rx: CBCharacteristic?, tx: CBCharacteristic?, info: CBCharacteristic?
    var secureRead = false, ready = false
    var pending = Data()
    let expected: String
    let expectedPeripheral: UUID?
    var timeout: Timer?
    init(expected: String, peripheral: UUID?) {
        self.expected = expected; self.expectedPeripheral = peripheral; super.init()
        manager = CBCentralManager(delegate: self, queue: .main)
        timeout = Timer.scheduledTimer(withTimeInterval: 90, repeats: false) { _ in self.fail("connection_timeout") }
    }
    func fail(_ reason: String) {
        event(reason)
        if let p = peer { manager.cancelPeripheralConnection(p) }
        exit(1)
    }
    func centralManagerDidUpdateState(_ central: CBCentralManager) {
        switch central.state {
        case .poweredOn:
            if let id = expectedPeripheral, let p = central.retrievePeripherals(withIdentifiers: [id]).first {
                peer = p; p.delegate = self; event("connecting"); central.connect(p, options: nil); return
            }
            event("scanning"); central.scanForPeripherals(withServices: [serviceID], options: [CBCentralManagerScanOptionAllowDuplicatesKey: false])
        case .unauthorized: fail("bluetooth_permission_required")
        case .poweredOff: fail("bluetooth_off")
        case .unsupported: fail("bluetooth_unsupported")
        default: break
        }
    }
    func centralManager(_ central: CBCentralManager, didDiscover peripheral: CBPeripheral, advertisementData: [String: Any], rssi RSSI: NSNumber) {
        guard peer == nil, expectedPeripheral == nil || peripheral.identifier == expectedPeripheral else { return }
        peer = peripheral; peripheral.delegate = self; central.stopScan()
        event("connecting"); central.connect(peripheral, options: nil)
    }
    func centralManager(_ central: CBCentralManager, didConnect peripheral: CBPeripheral) {
        event("discovering"); peripheral.discoverServices([serviceID])
    }
    func centralManager(_ central: CBCentralManager, didFailToConnect peripheral: CBPeripheral, error: Error?) { fail("connect_failed") }
    func centralManager(_ central: CBCentralManager, didDisconnectPeripheral peripheral: CBPeripheral, error: Error?) { fail("disconnected") }
    func peripheral(_ peripheral: CBPeripheral, didDiscoverServices error: Error?) {
        guard error == nil, let service = peripheral.services?.first(where: { $0.uuid == serviceID }) else { fail("service_missing"); return }
        peripheral.discoverCharacteristics([rxID, txID, infoID], for: service)
    }
    func peripheral(_ peripheral: CBPeripheral, didDiscoverCharacteristicsFor service: CBService, error: Error?) {
        guard error == nil else { fail("characteristics_failed"); return }
        for c in service.characteristics ?? [] {
            if c.uuid == rxID { rx = c }; if c.uuid == txID { tx = c }; if c.uuid == infoID { info = c }
        }
        guard let id = info, rx != nil, tx != nil else { fail("characteristics_missing"); return }
        peripheral.readValue(for: id)
    }
    func peripheral(_ peripheral: CBPeripheral, didUpdateValueFor characteristic: CBCharacteristic, error: Error?) {
        if error != nil {
            if characteristic.uuid == txID && !secureRead {
                event("pairing_required")
                DispatchQueue.main.asyncAfter(deadline: .now() + 2) { peripheral.readValue(for: characteristic) }
                return
            }
            fail("read_failed"); return
        }
        guard let data = characteristic.value else { return }
        if characteristic.uuid == infoID {
            guard let row = (try? JSONSerialization.jsonObject(with: data)) as? [String: Any],
                  row["boardDeviceId"] as? String == expected,
                  row["protocol"] as? String == "s3-ble-jsonl-v2" else { fail("unexpected_board"); return }
            event("authenticating"); peripheral.readValue(for: tx!)
        } else if characteristic.uuid == txID {
            if !secureRead {
                guard data == Data([1]) else { fail("authentication_failed"); return }
                secureRead = true; peripheral.setNotifyValue(true, for: characteristic)
            } else {
                // Only firmware JSON bytes go to stdout. Metadata stays on stderr.
                if data.first == 0xa0 {
                    guard (data.count == 172 || data.count == 332), data[11] <= 88 else { fail("read_failed"); return }
                    func u32(_ at: Int) -> UInt32 {
                        (0..<4).reduce(UInt32(0)) { $0 | UInt32(data[at + $1]) << (8 * $1) }
                    }
                    let predictor = Int16(bitPattern: UInt16(data[9]) | UInt16(data[10]) << 8)
                    let row: [String: Any] = ["topic": "audio/chunk", "payload": [
                        "codec": "ima-adpcm", "captureEpoch": u32(1), "seq": u32(5),
                        "predictor": Int(predictor), "stepIndex": Int(data[11]),
                        "data": data.dropFirst(12).base64EncodedString()]]
                    guard var encoded = try? JSONSerialization.data(withJSONObject: row) else { fail("read_failed"); return }
                    encoded.append(10); FileHandle.standardOutput.write(encoded)
                } else {
                    FileHandle.standardOutput.write(data)
                }
            }
        }
    }
    func peripheral(_ peripheral: CBPeripheral, didUpdateNotificationStateFor characteristic: CBCharacteristic, error: Error?) {
        guard error == nil, characteristic.isNotifying else { fail("notification_failed"); return }
        guard peripheral.maximumWriteValueLength(for: .withoutResponse) >= 332 else { fail("mtu_too_small"); return }
        ready = true; timeout?.invalidate()
        event("ready", ["peripheral": peripheral.identifier.uuidString, "boardDeviceId": expected]); drain()
    }
    func enqueue(_ data: Data) {
        if pending.count + data.count > 65536 { fail("write_backpressure"); return }
        pending.append(data); drain()
    }
    func drain() {
        guard ready, let p = peer, let rx = rx else { return }
        while !pending.isEmpty && p.canSendWriteWithoutResponse {
            let n = min(pending.count, min(p.maximumWriteValueLength(for: .withoutResponse), 244))
            let chunk = pending.prefix(n); pending.removeFirst(n)
            p.writeValue(chunk, for: rx, type: .withoutResponse)
        }
    }
    func peripheralIsReady(toSendWriteWithoutResponse peripheral: CBPeripheral) { drain() }
    func peripheral(_ peripheral: CBPeripheral, didWriteValueFor characteristic: CBCharacteristic, error: Error?) {
        if error != nil { fail("write_failed"); return }
    }
    func finish() {
        if let p = peer { manager.cancelPeripheralConnection(p) }
        exit(0)
    }
}
let args = CommandLine.arguments
if args.count == 2 && args[1] == "status" {
    print("{\"authorization\":\(CBManager.authorization.rawValue)}"); exit(0)
}
guard (args.count == 3 || args.count == 5), args[1] == "--board", args[2].range(of: "^s3-[0-9a-f]{12}$", options: .regularExpression) != nil else {
    event("expected_board_required"); exit(2)
}
let pinned = args.count == 5 && args[3] == "--peripheral" ? UUID(uuidString: args[4]) : nil
let pipe = BLEPipe(expected: args[2], peripheral: pinned)
DispatchQueue.global().async {
    while true {
        let data = FileHandle.standardInput.availableData
        if data.isEmpty { DispatchQueue.main.async { pipe.finish() }; return }
        DispatchQueue.main.async { pipe.enqueue(data) }
    }
}
RunLoop.main.run()
