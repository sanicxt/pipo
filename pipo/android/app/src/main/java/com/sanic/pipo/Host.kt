package com.sanic.pipo

import android.os.Handler
import android.os.Looper
import com.lynx.react.bridge.Callback
import com.lynx.react.bridge.JavaOnlyArray
import com.lynx.react.bridge.JavaOnlyMap
import com.lynx.tasm.LynxView
import org.json.JSONObject
import java.lang.ref.WeakReference
import java.util.concurrent.atomic.AtomicBoolean

/** Process-wide link from native code (BLE, notification listener, activity) to the app. */
object Host {
  val main = Handler(Looper.getMainLooper())

  @Volatile
  private var viewRef: WeakReference<LynxView>? = null

  @Volatile
  private var activityRef: WeakReference<MainActivity>? = null

  val activity: MainActivity? get() = activityRef?.get()

  fun attach(activity: MainActivity, view: LynxView) {
    activityRef = WeakReference(activity)
    viewRef = WeakReference(view)
  }

  fun detach(activity: MainActivity) {
    if (activityRef?.get() === activity) {
      activityRef = null
      viewRef = null
    }
  }

  /**
   * Sends a global event whose single argument is a JSON string, as the
   * contract in src/native.d.ts expects. Posted to the main thread so events
   * from binder threads keep their order relative to UI-thread ones.
   */
  fun emit(name: String, payload: JSONObject) {
    val json = payload.toString()
    main.post {
      viewRef?.get()?.sendGlobalEvent(name, JavaOnlyArray().apply { pushString(json) })
    }
  }

  fun runOnMain(block: () -> Unit) {
    if (Looper.myLooper() == Looper.getMainLooper()) block() else main.post(block)
  }
}

/**
 * Wraps a JS callback so it fires exactly once with the result envelope.
 * A JavaOnlyMap arrives in JS as a plain object: {ok: true, value} or
 * {ok: false, error}.
 */
class Reply(private val cb: Callback?) {
  private val sent = AtomicBoolean(false)

  fun ok(value: Any? = null) = send(JavaOnlyMap().apply {
    putBoolean("ok", true)
    put("value", value)
  })

  fun error(message: String) = send(JavaOnlyMap().apply {
    putBoolean("ok", false)
    putString("error", message)
  })

  private fun send(envelope: JavaOnlyMap) {
    if (cb != null && sent.compareAndSet(false, true)) cb.invoke(envelope)
  }
}
