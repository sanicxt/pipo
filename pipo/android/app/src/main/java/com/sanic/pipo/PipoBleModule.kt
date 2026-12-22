package com.sanic.pipo

import android.content.Context
import com.lynx.jsbridge.LynxMethod
import com.lynx.jsbridge.LynxModule
import com.lynx.react.bridge.Callback

/**
 * JS face of [PipoBle]. Lynx may create a module instance per LynxView, so the
 * connection itself lives in the process-wide [PipoBle] object.
 */
class PipoBleModule(context: Context) : LynxModule(context) {
  @LynxMethod
  fun check(ask: Boolean, cb: Callback) = PipoBle.check(ask, Reply(cb))

  @LynxMethod
  fun enable(cb: Callback) = PipoBle.enable(Reply(cb))

  @LynxMethod
  fun startScan(timeoutMs: Double, cb: Callback) = PipoBle.startScan(timeoutMs.toLong(), Reply(cb))

  @LynxMethod
  fun stopScan(cb: Callback) = PipoBle.stopScan(Reply(cb))

  @LynxMethod
  fun connect(address: String, cb: Callback) = PipoBle.connect(address, Reply(cb))

  @LynxMethod
  fun disconnect(cb: Callback) = PipoBle.disconnect(Reply(cb))

  @LynxMethod
  fun write(service: String, char: String, data: String, withResponse: Boolean, cb: Callback) =
    PipoBle.write(service, char, data, withResponse, Reply(cb))

  @LynxMethod
  fun subscribe(service: String, char: String, cb: Callback) = PipoBle.setNotify(service, char, true, Reply(cb))

  @LynxMethod
  fun unsubscribe(service: String, char: String, cb: Callback) = PipoBle.setNotify(service, char, false, Reply(cb))

  @LynxMethod
  fun mtu(cb: Callback) = PipoBle.mtu(Reply(cb))

  @LynxMethod
  fun hasService(service: String, cb: Callback) = PipoBle.hasService(service, Reply(cb))
}
