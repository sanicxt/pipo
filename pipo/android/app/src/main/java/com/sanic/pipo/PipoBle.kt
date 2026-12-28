package com.sanic.pipo

import android.Manifest
import android.annotation.SuppressLint
import android.app.Activity
import android.bluetooth.BluetoothAdapter
import android.bluetooth.BluetoothDevice
import android.bluetooth.BluetoothGatt
import android.bluetooth.BluetoothGattCallback
import android.bluetooth.BluetoothGattCharacteristic
import android.bluetooth.BluetoothGattDescriptor
import android.bluetooth.BluetoothManager
import android.bluetooth.BluetoothProfile
import android.bluetooth.BluetoothStatusCodes
import android.bluetooth.le.ScanCallback
import android.bluetooth.le.ScanFilter
import android.bluetooth.le.ScanResult
import android.bluetooth.le.ScanSettings
import android.content.Context
import android.content.Intent
import android.content.pm.ApplicationInfo
import android.content.pm.PackageManager
import android.os.Build
import android.util.Log
import android.os.ParcelUuid
import android.util.Base64
import androidx.activity.result.ActivityResultLauncher
import androidx.activity.result.contract.ActivityResultContracts
import androidx.core.content.ContextCompat
import com.lynx.react.bridge.JavaOnlyMap
import org.json.JSONArray
import org.json.JSONObject
import java.util.UUID
import java.util.concurrent.atomic.AtomicInteger

/**
 * BLE central for Pipo.
 *
 * BluetoothGatt runs one operation at a time and silently drops a second one
 * started before the first completes, so every GATT operation goes through a
 * serial queue and only completes from its GattCallback (or a timeout). All
 * state is confined to the main thread; GATT callbacks arrive on binder
 * threads and are posted over.
 */
@SuppressLint("MissingPermission") // every entry point checks permissions or catches SecurityException
object PipoBle {
  private val PIPO_SERVICE: UUID = UUID.fromString("4fafc201-1fb5-459e-8fcc-c5c9c331914b")
  private val CCCD: UUID = UUID.fromString("00002902-0000-1000-8000-00805f9b34fb")

  private const val CONNECT_TIMEOUT_MS = 10_000L
  private const val OP_TIMEOUT_MS = 5_000L
  private const val DISCONNECT_TIMEOUT_MS = 2_000L
  // 512-byte payloads: Android discards notifications over GATT_MAX_ATTR_LEN
  // (512). Android 14+ negotiates 517 whatever is asked, so the firmware also
  // caps its chunks at 512.
  private const val REQUEST_MTU = 515
  private const val DEFAULT_MTU = 23
  private const val BUSY_RETRIES = 50
  private const val BUSY_RETRY_MS = 10L

  private const val CONNECT_ERROR = "Couldn't reach Pipo. Tap Pipo's head to wake its Bluetooth, then try again."
  private const val NOT_CONNECTED = "Not connected to Pipo."
  private const val PERMISSION_ERROR = "Bluetooth permission is needed to talk to Pipo."

  private val main = Host.main
  private val app: Context get() = PipoApplication.instance
  private val adapter: BluetoothAdapter?
    get() = (app.getSystemService(Context.BLUETOOTH_SERVICE) as BluetoothManager?)?.adapter
  private val requestCounter = AtomicInteger()

  // Read from binder threads (notifications), written on main.
  @Volatile
  private var gatt: BluetoothGatt? = null

  @Volatile
  private var mtu = DEFAULT_MTU

  /** Services discovered: the link is usable and a drop is worth reporting. */
  private var ready = false

  // ---- Operation queue -------------------------------------------------------

  private enum class Kind { CONNECT, DISCONNECT, WRITE, DESCRIPTOR }

  private class Op(
    val kind: Kind,
    val timeoutMs: Long,
    val timeoutError: String,
    val reply: Reply,
    val start: (Op) -> Unit,
  )

  private val queue = ArrayDeque<Op>()
  private var current: Op? = null

  private val timeoutRunnable = Runnable {
    val op = current ?: return@Runnable
    when (op.kind) {
      Kind.CONNECT -> {
        closeGatt()
        finish(op, CONNECT_ERROR)
      }
      // The stack never confirmed; closing still frees the connection.
      Kind.DISCONNECT -> {
        closeGatt()
        finish(op, null)
      }
      // Its callback could still arrive and complete the next operation in
      // its place, so the link can't be trusted any more.
      Kind.WRITE, Kind.DESCRIPTOR -> {
        val wasReady = ready
        closeGatt()
        finish(op, op.timeoutError)
        failLinkOps("Pipo disconnected.")
        if (wasReady) Host.emit("pipo:ble", JSONObject().put("type", "disconnect"))
      }
    }
  }

  private fun enqueue(op: Op) {
    queue.addLast(op)
    pump()
  }

  private fun pump() {
    if (current != null) return
    val op = queue.removeFirstOrNull() ?: return
    current = op
    main.postDelayed(timeoutRunnable, op.timeoutMs)
    try {
      op.start(op)
    } catch (_: SecurityException) {
      if (op.kind == Kind.CONNECT) closeGatt()
      finish(op, PERMISSION_ERROR)
    } catch (e: Exception) {
      if (op.kind == Kind.CONNECT) closeGatt()
      finish(op, e.message ?: "Bluetooth error.")
    }
  }

  /** Completes [op] if it is still the running one; error == null means success. */
  private fun finish(op: Op, error: String?, value: Any? = null) {
    if (current !== op) return
    main.removeCallbacks(timeoutRunnable)
    current = null
    if (error == null) op.reply.ok(value) else op.reply.error(error)
    // Posted so the stack has returned from the callback before the next op starts.
    main.post { pump() }
  }

  /** Fails the running and queued operations that need a live link. */
  private fun failLinkOps(error: String) {
    current?.takeIf { it.kind == Kind.WRITE || it.kind == Kind.DESCRIPTOR }?.let { finish(it, error) }
    val dropped = queue.filter { it.kind == Kind.WRITE || it.kind == Kind.DESCRIPTOR }
    queue.removeAll(dropped)
    dropped.forEach { it.reply.error(error) }
  }

  private fun closeGatt() {
    val g = gatt ?: return
    gatt = null
    ready = false
    mtu = DEFAULT_MTU
    try {
      g.disconnect()
    } catch (_: SecurityException) {
    }
    g.close()
  }

  private fun requireGatt(op: Op): BluetoothGatt? {
    val g = gatt
    if (g == null || !ready) finish(op, NOT_CONNECTED)
    return g?.takeIf { ready }
  }

  private fun characteristic(op: Op, g: BluetoothGatt, service: String, char: String): BluetoothGattCharacteristic? {
    val c = g.getService(UUID.fromString(service))?.getCharacteristic(UUID.fromString(char))
    if (c == null) finish(op, "Pipo has no characteristic $char.")
    return c
  }

  // ---- GATT callback ---------------------------------------------------------

  private val gattCallback = object : BluetoothGattCallback() {
    override fun onConnectionStateChange(g: BluetoothGatt, status: Int, newState: Int) {
      main.post { onConnectionState(g, newState) }
    }

    override fun onServicesDiscovered(g: BluetoothGatt, status: Int) {
      main.post {
        val op = current
        if (g !== gatt || op?.kind != Kind.CONNECT) return@post
        if (status != BluetoothGatt.GATT_SUCCESS) {
          closeGatt()
          finish(op, CONNECT_ERROR)
          return@post
        }
        ready = true
        // A larger MTU is an optimisation; if the request can't even start,
        // carry on with the default.
        if (!g.requestMtu(REQUEST_MTU)) finish(op, null)
      }
    }

    override fun onMtuChanged(g: BluetoothGatt, newMtu: Int, status: Int) {
      main.post {
        if (g !== gatt) return@post
        if (status == BluetoothGatt.GATT_SUCCESS) mtu = newMtu
        current?.takeIf { it.kind == Kind.CONNECT }?.let { finish(it, null) }
      }
    }

    override fun onCharacteristicWrite(g: BluetoothGatt, c: BluetoothGattCharacteristic, status: Int) {
      main.post {
        if (g !== gatt) return@post
        current?.takeIf { it.kind == Kind.WRITE }?.let {
          finish(it, if (status == BluetoothGatt.GATT_SUCCESS) null else "Write to Pipo failed (status $status).")
        }
      }
    }

    override fun onDescriptorWrite(g: BluetoothGatt, d: BluetoothGattDescriptor, status: Int) {
      main.post {
        if (g !== gatt) return@post
        current?.takeIf { it.kind == Kind.DESCRIPTOR }?.let {
          finish(it, if (status == BluetoothGatt.GATT_SUCCESS) null else "Pipo refused the subscription (status $status).")
        }
      }
    }

    override fun onCharacteristicChanged(g: BluetoothGatt, c: BluetoothGattCharacteristic, value: ByteArray) {
      if (g === gatt) emitNotify(c, value)
    }

    // Android 12L and older only call this overload; 13+ calls the one above.
    @Deprecated("Replaced by the ByteArray overload on API 33")
    @Suppress("DEPRECATION")
    override fun onCharacteristicChanged(g: BluetoothGatt, c: BluetoothGattCharacteristic) {
      if (Build.VERSION.SDK_INT < Build.VERSION_CODES.TIRAMISU && g === gatt) emitNotify(c, c.value ?: return)
    }
  }

  private fun onConnectionState(g: BluetoothGatt, newState: Int) {
    if (g !== gatt) {
      // A superseded connection reporting late; it was already closed.
      return
    }
    val op = current
    if (newState == BluetoothProfile.STATE_CONNECTED) {
      if (op?.kind == Kind.CONNECT && !g.discoverServices()) {
        closeGatt()
        finish(op, CONNECT_ERROR)
      }
      return
    }
    if (newState != BluetoothProfile.STATE_DISCONNECTED) return

    val wasReady = ready
    closeGatt()
    when (op?.kind) {
      Kind.CONNECT -> finish(op, CONNECT_ERROR)
      Kind.DISCONNECT -> finish(op, null)
      else -> {
        failLinkOps("Pipo disconnected.")
        if (wasReady) Host.emit("pipo:ble", JSONObject().put("type", "disconnect"))
      }
    }
  }

  // Debug APKs only (`bun run android`); CI ships assembleRelease.
  private val debuggable: Boolean by lazy {
    val app = Host.activity?.applicationInfo ?: return@lazy false
    (app.flags and ApplicationInfo.FLAG_DEBUGGABLE) != 0
  }

  private fun emitNotify(c: BluetoothGattCharacteristic, value: ByteArray) {
    // Gesture tuning lines (firmware `gdbg`), readable with `adb logcat -s PipoGest`.
    if (debuggable && value.size > 5 && value[0] == 'g'.code.toByte() && String(value, 0, 5, Charsets.UTF_8) == "gdbg:") {
      Log.i("PipoGest", String(value, Charsets.UTF_8))
    }
    Host.emit(
      "pipo:ble",
      JSONObject()
        .put("type", "notify")
        .put("service", c.service.uuid.toString())
        .put("char", c.uuid.toString())
        .put("data", Base64.encodeToString(value, Base64.NO_WRAP)),
    )
  }

  // ---- Permissions and adapter -----------------------------------------------

  private fun requiredPermissions(): List<String> =
    if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.S) {
      listOf(Manifest.permission.BLUETOOTH_SCAN, Manifest.permission.BLUETOOTH_CONNECT)
    } else {
      listOf(Manifest.permission.ACCESS_FINE_LOCATION)
    }

  private fun permissionsGranted(): Boolean = requiredPermissions().all {
    ContextCompat.checkSelfPermission(app, it) == PackageManager.PERMISSION_GRANTED
  }

  private fun status(): JavaOnlyMap {
    val a = adapter
    return JavaOnlyMap().apply {
      putString("adapterState", if (a == null) "Unknown" else if (a.isEnabled) "On" else "Off")
      putBoolean("permissionsGranted", permissionsGranted())
    }
  }

  /**
   * Registers an Activity Result launcher on demand: requests come from JS at
   * any time, after the activity could have registered in onCreate. Each
   * launcher unregisters itself on its result.
   */
  private fun <I, O> launch(
    contract: androidx.activity.result.contract.ActivityResultContract<I, O>,
    input: I,
    reply: Reply,
    onResult: (O) -> Unit,
  ) {
    val activity = Host.activity ?: return reply.error("Pipo isn't in the foreground.")
    lateinit var launcher: ActivityResultLauncher<I>
    launcher = activity.activityResultRegistry.register("pipo-ble-${requestCounter.incrementAndGet()}", contract) {
      launcher.unregister()
      onResult(it)
    }
    try {
      launcher.launch(input)
    } catch (e: Exception) {
      launcher.unregister()
      reply.error(e.message ?: "Couldn't ask Android.")
    }
  }

  fun check(ask: Boolean, reply: Reply) = Host.runOnMain {
    if (!ask || permissionsGranted()) return@runOnMain reply.ok(status())
    launch(ActivityResultContracts.RequestMultiplePermissions(), requiredPermissions().toTypedArray(), reply) {
      reply.ok(status())
    }
  }

  fun enable(reply: Reply) = Host.runOnMain {
    val a = adapter ?: return@runOnMain reply.error("This phone has no Bluetooth.")
    if (a.isEnabled) return@runOnMain reply.ok()
    if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.S && !permissionsGranted()) {
      return@runOnMain reply.error(PERMISSION_ERROR)
    }
    launch(ActivityResultContracts.StartActivityForResult(), Intent(BluetoothAdapter.ACTION_REQUEST_ENABLE), reply) {
      if (a.isEnabled || it.resultCode == Activity.RESULT_OK) reply.ok() else reply.error("Bluetooth is still off.")
    }
  }

  // ---- Scanning --------------------------------------------------------------

  private var scanCallback: ScanCallback? = null
  private val found = HashMap<String, JSONObject>()
  private val stopScanRunnable = Runnable { stopScanning() }

  private fun stopScanning() {
    main.removeCallbacks(stopScanRunnable)
    val cb = scanCallback ?: return
    scanCallback = null
    try {
      adapter?.bluetoothLeScanner?.stopScan(cb)
    } catch (_: Exception) {
      // Adapter turned off or permission revoked: the scan is gone either way.
    }
  }

  private fun onScanResult(result: ScanResult) {
    val device = result.device
    val name = result.scanRecord?.deviceName?.trim().takeUnless { it.isNullOrEmpty() }
      ?: try {
        device.name?.trim()
      } catch (_: SecurityException) {
        null
      }.takeUnless { it.isNullOrEmpty() }
      ?: "Pipo"
    val services = JSONArray()
    result.scanRecord?.serviceUuids?.forEach { services.put(it.uuid.toString()) }
    val entry = JSONObject()
      .put("address", device.address)
      .put("name", name)
      .put("rssi", result.rssi)
      .put("services", services)
    val prev = found[device.address]
    if (prev != null && prev.toString() == entry.toString()) return
    found[device.address] = entry

    val devices = JSONArray()
    found.values.sortedByDescending { it.optInt("rssi", -127) }.forEach { devices.put(it) }
    Host.emit("pipo:ble", JSONObject().put("type", "scan").put("devices", devices))
  }

  fun startScan(timeoutMs: Long, reply: Reply) = Host.runOnMain {
    val a = adapter ?: return@runOnMain reply.error("This phone has no Bluetooth.")
    if (!a.isEnabled) return@runOnMain reply.error("Bluetooth is off.")
    if (!permissionsGranted()) return@runOnMain reply.error(PERMISSION_ERROR)
    val scanner = a.bluetoothLeScanner ?: return@runOnMain reply.error("Bluetooth is off.")
    stopScanning()
    found.clear()
    val cb = object : ScanCallback() {
      override fun onScanResult(callbackType: Int, result: ScanResult) {
        Host.runOnMain { if (scanCallback === this) onScanResult(result) }
      }

      override fun onBatchScanResults(results: MutableList<ScanResult>) {
        Host.runOnMain { if (scanCallback === this) results.forEach { onScanResult(it) } }
      }

      override fun onScanFailed(errorCode: Int) {
        Host.runOnMain { if (scanCallback === this) stopScanning() }
      }
    }
    try {
      scanner.startScan(
        listOf(ScanFilter.Builder().setServiceUuid(ParcelUuid(PIPO_SERVICE)).build()),
        ScanSettings.Builder().setScanMode(ScanSettings.SCAN_MODE_LOW_LATENCY).build(),
        cb,
      )
    } catch (_: SecurityException) {
      return@runOnMain reply.error(PERMISSION_ERROR)
    } catch (e: Exception) {
      return@runOnMain reply.error(e.message ?: "Couldn't start scanning.")
    }
    scanCallback = cb
    main.postDelayed(stopScanRunnable, timeoutMs.coerceIn(1_000L, 120_000L))
    reply.ok()
  }

  fun stopScan(reply: Reply) = Host.runOnMain {
    stopScanning()
    reply.ok()
  }

  // ---- Connection ------------------------------------------------------------

  fun connect(address: String, reply: Reply) = Host.runOnMain {
    enqueue(Op(Kind.CONNECT, CONNECT_TIMEOUT_MS, CONNECT_ERROR, reply) { op ->
      stopScanning()
      // One Pipo at a time: drop any previous link without reporting it as lost.
      failLinkOps("Pipo disconnected.")
      closeGatt()
      val a = adapter
      when {
        a == null -> finish(op, "This phone has no Bluetooth.")
        !a.isEnabled -> finish(op, "Bluetooth is off.")
        !BluetoothAdapter.checkBluetoothAddress(address) -> finish(op, "Invalid Bluetooth address $address.")
        !permissionsGranted() -> finish(op, PERMISSION_ERROR)
        else -> {
          val device: BluetoothDevice = a.getRemoteDevice(address)
          gatt = device.connectGatt(app, false, gattCallback, BluetoothDevice.TRANSPORT_LE)
          if (gatt == null) finish(op, CONNECT_ERROR)
        }
      }
    })
  }

  fun disconnect(reply: Reply) = Host.runOnMain {
    failLinkOps("Disconnected.")
    // Cancels a connection attempt in progress instead of waiting it out.
    current?.takeIf { it.kind == Kind.CONNECT }?.let {
      closeGatt()
      finish(it, "Connection cancelled.")
    }
    enqueue(Op(Kind.DISCONNECT, DISCONNECT_TIMEOUT_MS, "", reply) { op ->
      val g = gatt
      if (g == null) {
        finish(op, null)
      } else {
        ready = false
        g.disconnect()
      }
    })
  }

  /** Drops everything when the app goes away for good. */
  fun shutdown() = Host.runOnMain {
    stopScanning()
    failLinkOps("Pipo closed.")
    current?.let { finish(it, "Pipo closed.") }
    queue.toList().also { queue.clear() }.forEach { it.reply.error("Pipo closed.") }
    closeGatt()
  }

  // ---- Data ------------------------------------------------------------------

  fun write(service: String, char: String, data: String, withResponse: Boolean, reply: Reply) = Host.runOnMain {
    enqueue(Op(Kind.WRITE, OP_TIMEOUT_MS, "Write to Pipo timed out.", reply) { op ->
      val g = requireGatt(op) ?: return@Op
      val c = characteristic(op, g, service, char) ?: return@Op
      val bytes = Base64.decode(data, Base64.DEFAULT)
      val type = if (withResponse) {
        BluetoothGattCharacteristic.WRITE_TYPE_DEFAULT
      } else {
        BluetoothGattCharacteristic.WRITE_TYPE_NO_RESPONSE
      }
      writeCharacteristic(op, g, c, bytes, type, 0)
    })
  }

  // Write-without-response can report "busy" while the controller's buffers
  // are full; that clears within milliseconds, so retry briefly.
  @Suppress("DEPRECATION") // pre-33 fallback
  private fun writeCharacteristic(op: Op, g: BluetoothGatt, c: BluetoothGattCharacteristic, bytes: ByteArray, type: Int, attempt: Int) {
    if (current !== op) return
    val started: Boolean
    val code: Int
    if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.TIRAMISU) {
      code = g.writeCharacteristic(c, bytes, type)
      started = code == BluetoothStatusCodes.SUCCESS
    } else {
      c.writeType = type
      c.value = bytes
      started = g.writeCharacteristic(c)
      code = -1
    }
    if (started) return
    if (attempt < BUSY_RETRIES) {
      main.postDelayed({
        // Outside pump()'s try: the link may have died while waiting.
        try {
          writeCharacteristic(op, g, c, bytes, type, attempt + 1)
        } catch (e: Exception) {
          finish(op, if (e is SecurityException) PERMISSION_ERROR else "Write to Pipo failed.")
        }
      }, BUSY_RETRY_MS)
    } else {
      finish(op, "Write to Pipo failed${if (code >= 0) " (code $code)" else ""}.")
    }
  }

  @Suppress("DEPRECATION") // pre-33 fallback
  fun setNotify(service: String, char: String, enable: Boolean, reply: Reply) = Host.runOnMain {
    enqueue(Op(Kind.DESCRIPTOR, OP_TIMEOUT_MS, "Pipo didn't answer the subscription.", reply) { op ->
      val g = gatt
      if (!enable && (g == null || !ready)) {
        // Nothing to undo on a dead link.
        finish(op, null)
        return@Op
      }
      if (g == null || !ready) return@Op finish(op, NOT_CONNECTED)
      val c = characteristic(op, g, service, char) ?: return@Op
      if (!g.setCharacteristicNotification(c, enable)) return@Op finish(op, "Couldn't subscribe to $char.")
      val d = c.getDescriptor(CCCD) ?: return@Op finish(op, "$char doesn't support notifications.")
      val value = when {
        !enable -> BluetoothGattDescriptor.DISABLE_NOTIFICATION_VALUE
        c.properties and BluetoothGattCharacteristic.PROPERTY_NOTIFY != 0 -> BluetoothGattDescriptor.ENABLE_NOTIFICATION_VALUE
        else -> BluetoothGattDescriptor.ENABLE_INDICATION_VALUE
      }
      val started = if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.TIRAMISU) {
        g.writeDescriptor(d, value) == BluetoothStatusCodes.SUCCESS
      } else {
        d.value = value
        g.writeDescriptor(d)
      }
      if (!started) finish(op, "Couldn't subscribe to $char.")
    })
  }

  fun mtu(reply: Reply) = reply.ok(mtu)

  fun hasService(service: String, reply: Reply) = Host.runOnMain {
    try {
      reply.ok(gatt?.takeIf { ready }?.getService(UUID.fromString(service)) != null)
    } catch (e: IllegalArgumentException) {
      reply.error(e.message ?: "Invalid UUID.")
    }
  }
}
