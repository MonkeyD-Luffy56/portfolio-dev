import CoreBluetooth
import Foundation

/// Runs async jobs one after another (one Bluetooth write at a time).
actor SerialQueue {
    private var last: Task<Void, Never>?
    func run<T>(_ op: @escaping () async -> T) async -> T {
        let previous = last
        let task = Task<T, Never> { _ = await previous?.value; return await op() }
        last = Task { _ = await task.value }
        return await task.value
    }
}

/// Talks to the DeskMascot board. Every write waits for the board and gives up after 4 s,
/// so a lost message can never freeze the app.
final class BLE: NSObject, ObservableObject, CBCentralManagerDelegate, CBPeripheralDelegate {
    static let shared = BLE()
    static let svcID  = CBUUID(string: "A5C3F000-7B2A-4D1E-9C3A-2F6D8E1B0001")
    static let cmdID  = CBUUID(string: "A5C3F000-7B2A-4D1E-9C3A-2F6D8E1B0002")
    static let statID = CBUUID(string: "A5C3F000-7B2A-4D1E-9C3A-2F6D8E1B0003")
    static let imgID  = CBUUID(string: "A5C3F000-7B2A-4D1E-9C3A-2F6D8E1B0004")

    @Published var connected = false
    @Published var stateText = "Not connected"
    var onStatus: (String) -> Void = { _ in }

    private var central: CBCentralManager!
    private var peripheral: CBPeripheral?
    private var cmd: CBCharacteristic?
    private var img: CBCharacteristic?
    private var waiting: CheckedContinuation<Bool, Never>?
    private var waitID = 0
    private let queue = SerialQueue()
    private var wantScan = false
    private(set) var chunk = 20
    var hasPictures: Bool { img != nil }

    override init() {
        super.init()
        central = CBCentralManager(delegate: self, queue: nil)
    }

    func connect() {
        if connected { if let p = peripheral { central.cancelPeripheralConnection(p) }; return }
        guard central.state == .poweredOn else { wantScan = true; stateText = "Turn Bluetooth on"; return }
        stateText = "Looking for DeskMascot…"
        central.scanForPeripherals(withServices: [BLE.svcID])
        DispatchQueue.main.asyncAfter(deadline: .now() + 12) { [weak self] in
            guard let self, self.central.isScanning else { return }
            self.central.stopScan(); self.stateText = "DeskMascot not found. Is it on?"
        }
    }

    // MARK: central
    func centralManagerDidUpdateState(_ c: CBCentralManager) {
        if c.state == .poweredOn && wantScan { wantScan = false; connect() }
        if c.state == .unauthorized { stateText = "Allow Bluetooth in Settings › DeskMascot" }
    }
    func centralManager(_ c: CBCentralManager, didDiscover p: CBPeripheral, advertisementData: [String: Any], rssi: NSNumber) {
        c.stopScan()
        peripheral = p; p.delegate = self
        stateText = "Connecting…"
        c.connect(p)
    }
    func centralManager(_ c: CBCentralManager, didConnect p: CBPeripheral) { p.discoverServices([BLE.svcID]) }
    func centralManager(_ c: CBCentralManager, didFailToConnect p: CBPeripheral, error: Error?) { stateText = "Could not connect" }
    func centralManager(_ c: CBCentralManager, didDisconnectPeripheral p: CBPeripheral, error: Error?) {
        connected = false; cmd = nil; img = nil; peripheral = nil
        finish(false)
        stateText = "Disconnected"
    }

    // MARK: peripheral
    func peripheral(_ p: CBPeripheral, didDiscoverServices error: Error?) {
        guard let s = p.services?.first(where: { $0.uuid == BLE.svcID }) else { stateText = "Not a DeskMascot"; return }
        p.discoverCharacteristics([BLE.cmdID, BLE.statID, BLE.imgID], for: s)
    }
    func peripheral(_ p: CBPeripheral, didDiscoverCharacteristicsFor s: CBService, error: Error?) {
        for c in s.characteristics ?? [] {
            switch c.uuid {
            case BLE.cmdID: cmd = c
            case BLE.imgID: img = c
            case BLE.statID: p.setNotifyValue(true, for: c)
            default: break
            }
        }
        chunk = max(20, min(180, p.maximumWriteValueLength(for: .withResponse)))
        connected = true
        stateText = "Connected to \(p.name ?? "DeskMascot")"
    }
    func peripheral(_ p: CBPeripheral, didUpdateValueFor c: CBCharacteristic, error: Error?) {
        if c.uuid == BLE.statID, let d = c.value, let s = String(data: d, encoding: .ascii) { onStatus(s) }
    }
    func peripheral(_ p: CBPeripheral, didWriteValueFor c: CBCharacteristic, error: Error?) { finish(error == nil) }

    private func finish(_ ok: Bool) { let w = waiting; waiting = nil; w?.resume(returning: ok) }

    // MARK: writes
    private func write(_ c: CBCharacteristic?, _ data: Data, response: Bool) async -> Bool {
        await queue.run { [weak self] in
            guard let self else { return false }
            return await withCheckedContinuation { (k: CheckedContinuation<Bool, Never>) in
                DispatchQueue.main.async {
                    guard let p = self.peripheral, let c = c, self.connected else { k.resume(returning: false); return }
                    if !response {
                        guard p.canSendWriteWithoutResponse else { k.resume(returning: false); return }   // link busy: skip
                        p.writeValue(data, for: c, type: .withoutResponse); k.resume(returning: true); return
                    }
                    self.waitID += 1; let id = self.waitID
                    self.waiting = k
                    p.writeValue(data, for: c, type: .withResponse)
                    DispatchQueue.main.asyncAfter(deadline: .now() + 4) {        // no answer in 4 s: give up
                        if self.waitID == id { self.finish(false) }
                    }
                }
            }
        }
    }

    @discardableResult
    func command(_ text: String, response: Bool = false) async -> Bool {
        await write(cmd, Data(text.utf8), response: response)
    }
    func pictureBytes(_ d: Data) async -> Bool { await write(img, d, response: true) }
}
