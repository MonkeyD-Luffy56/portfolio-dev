package com.tanmay.deskmascot

import android.annotation.SuppressLint
import android.bluetooth.*
import android.bluetooth.le.ScanCallback
import android.bluetooth.le.ScanFilter
import android.bluetooth.le.ScanResult
import android.bluetooth.le.ScanSettings
import android.content.Context
import android.os.Build
import android.os.Handler
import android.os.Looper
import android.os.ParcelUuid
import kotlinx.coroutines.CompletableDeferred
import kotlinx.coroutines.sync.Mutex
import kotlinx.coroutines.sync.withLock
import kotlinx.coroutines.withTimeoutOrNull
import java.util.UUID

/**
 * Talks to the DeskMascot board over Bluetooth LE.
 * Every write waits for the phone's Bluetooth stack (and, with response, the board) before the
 * next one goes out, and gives up after 4 s instead of hanging - so nothing can freeze the app.
 */
@SuppressLint("MissingPermission")
class Ble(
    private val ctx: Context,
    private val onState: (connected: Boolean, text: String) -> Unit,
    private val onStatus: (String) -> Unit,
) {
    companion object {
        val SVC: UUID = UUID.fromString("a5c3f000-7b2a-4d1e-9c3a-2f6d8e1b0001")
        val CMD: UUID = UUID.fromString("a5c3f000-7b2a-4d1e-9c3a-2f6d8e1b0002")
        val STAT: UUID = UUID.fromString("a5c3f000-7b2a-4d1e-9c3a-2f6d8e1b0003")
        val IMG: UUID = UUID.fromString("a5c3f000-7b2a-4d1e-9c3a-2f6d8e1b0004")
        val CCCD: UUID = UUID.fromString("00002902-0000-1000-8000-00805f9b34fb")
    }

    private val main = Handler(Looper.getMainLooper())
    private val adapter: BluetoothAdapter? =
        (ctx.getSystemService(Context.BLUETOOTH_SERVICE) as BluetoothManager).adapter
    private var gatt: BluetoothGatt? = null
    private var cmd: BluetoothGattCharacteristic? = null
    private var img: BluetoothGattCharacteristic? = null
    private var pendingWrite: CompletableDeferred<Boolean>? = null
    private val writeLock = Mutex()
    private var scanning = false

    var connected = false; private set
    var chunk = 20; private set                 // bytes per picture piece, raised after the MTU exchange
    val hasPictures get() = img != null

    fun bluetoothOn() = adapter?.isEnabled == true

    fun connect() {
        if (connected || scanning) return
        val scanner = adapter?.bluetoothLeScanner ?: run { onState(false, "Bluetooth is off"); return }
        scanning = true
        onState(false, "Looking for DeskMascot…")
        val filter = ScanFilter.Builder().setServiceUuid(ParcelUuid(SVC)).build()
        val settings = ScanSettings.Builder().setScanMode(ScanSettings.SCAN_MODE_LOW_LATENCY).build()
        val cb = object : ScanCallback() {
            override fun onScanResult(type: Int, r: ScanResult) {
                if (!scanning) return
                scanning = false
                scanner.stopScan(this)
                onState(false, "Connecting…")
                gatt = r.device.connectGatt(ctx, false, gattCb, BluetoothDevice.TRANSPORT_LE)
            }
            override fun onScanFailed(errorCode: Int) { scanning = false; onState(false, "Scan failed ($errorCode)") }
        }
        scanner.startScan(listOf(filter), settings, cb)
        main.postDelayed({
            if (scanning) { scanning = false; scanner.stopScan(cb); onState(false, "DeskMascot not found. Is it on?") }
        }, 12000)
    }

    fun disconnect() { gatt?.disconnect() }

    private val gattCb = object : BluetoothGattCallback() {
        override fun onConnectionStateChange(g: BluetoothGatt, status: Int, newState: Int) {
            if (newState == BluetoothProfile.STATE_CONNECTED) {
                g.requestMtu(185)
            } else if (newState == BluetoothProfile.STATE_DISCONNECTED) {
                connected = false; cmd = null; img = null
                pendingWrite?.complete(false)
                g.close(); if (gatt == g) gatt = null
                main.post { onState(false, "Disconnected") }
            }
        }
        override fun onMtuChanged(g: BluetoothGatt, mtu: Int, status: Int) {
            chunk = (mtu - 3).coerceIn(20, 180)
            g.discoverServices()
        }
        override fun onServicesDiscovered(g: BluetoothGatt, status: Int) {
            val svc = g.getService(SVC) ?: run { main.post { onState(false, "Not a DeskMascot") }; g.disconnect(); return }
            cmd = svc.getCharacteristic(CMD)
            img = svc.getCharacteristic(IMG)
            val stat = svc.getCharacteristic(STAT)
            val d = stat?.getDescriptor(CCCD)
            if (stat != null && d != null) {                 // turn on status updates; ready once that's done
                g.setCharacteristicNotification(stat, true)
                if (Build.VERSION.SDK_INT >= 33) g.writeDescriptor(d, BluetoothGattDescriptor.ENABLE_NOTIFICATION_VALUE)
                else { @Suppress("DEPRECATION") run { d.value = BluetoothGattDescriptor.ENABLE_NOTIFICATION_VALUE; g.writeDescriptor(d) } }
            } else ready(g)
        }
        override fun onDescriptorWrite(g: BluetoothGatt, d: BluetoothGattDescriptor, status: Int) { ready(g) }
        private fun ready(g: BluetoothGatt) {
            connected = true
            main.post { onState(true, "Connected to ${g.device.name ?: "DeskMascot"}") }
        }
        override fun onCharacteristicWrite(g: BluetoothGatt, c: BluetoothGattCharacteristic, status: Int) {
            pendingWrite?.complete(status == BluetoothGatt.GATT_SUCCESS)
        }
        override fun onCharacteristicChanged(g: BluetoothGatt, c: BluetoothGattCharacteristic, value: ByteArray) {
            if (c.uuid == STAT) main.post { onStatus(String(value)) }
        }
        @Deprecated("old Android")
        override fun onCharacteristicChanged(g: BluetoothGatt, c: BluetoothGattCharacteristic) {
            @Suppress("DEPRECATION") val v = c.value ?: return
            if (c.uuid == STAT) main.post { onStatus(String(v)) }
        }
    }

    /** One write at a time; false if it failed or got no answer in 4 s. */
    private suspend fun write(c: BluetoothGattCharacteristic?, data: ByteArray, withResponse: Boolean): Boolean {
        val g = gatt ?: return false
        if (c == null || !connected) return false
        return writeLock.withLock {
            val done = CompletableDeferred<Boolean>()
            pendingWrite = done
            val type = if (withResponse) BluetoothGattCharacteristic.WRITE_TYPE_DEFAULT
                       else BluetoothGattCharacteristic.WRITE_TYPE_NO_RESPONSE
            val started = if (Build.VERSION.SDK_INT >= 33) {
                g.writeCharacteristic(c, data, type) == BluetoothStatusCodes.SUCCESS
            } else {
                @Suppress("DEPRECATION") run { c.writeType = type; c.value = data; g.writeCharacteristic(c) }
            }
            val ok = started && (withTimeoutOrNull(4000) { done.await() } ?: false)
            pendingWrite = null
            ok
        }
    }

    suspend fun command(text: String, withResponse: Boolean = false) =
        write(cmd, text.toByteArray(Charsets.US_ASCII), withResponse)

    suspend fun pictureBytes(data: ByteArray) = write(img, data, true)
}
