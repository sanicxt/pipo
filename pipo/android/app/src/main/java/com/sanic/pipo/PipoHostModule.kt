package com.sanic.pipo

import android.content.ComponentName
import android.content.Context
import android.content.Intent
import android.content.res.Configuration
import android.net.Uri
import android.provider.OpenableColumns
import android.provider.Settings
import android.util.Base64
import android.view.WindowManager
import androidx.activity.result.ActivityResultLauncher
import androidx.activity.result.contract.ActivityResultContracts
import androidx.core.content.edit
import androidx.core.net.toUri
import androidx.core.view.WindowInsetsControllerCompat
import com.lynx.jsbridge.LynxMethod
import com.lynx.jsbridge.LynxModule
import com.lynx.react.bridge.Callback
import com.lynx.react.bridge.JavaOnlyMap
import java.net.HttpURLConnection
import java.net.URL
import java.util.concurrent.atomic.AtomicInteger
import kotlin.concurrent.thread

class PipoHostModule(context: Context) : LynxModule(context) {
  private val app get() = PipoApplication.instance
  private val prefs get() = app.getSharedPreferences("pipo", Context.MODE_PRIVATE)

  @LynxMethod
  fun info(cb: Callback) {
    val config = Host.activity?.resources?.configuration ?: app.resources.configuration
    val dark = (config.uiMode and Configuration.UI_MODE_NIGHT_MASK) == Configuration.UI_MODE_NIGHT_YES
    Reply(cb).ok(JavaOnlyMap().apply {
      putString("platform", "android")
      putBoolean("dark", dark)
      putBoolean("mock", false)
      putBoolean("notifications", true)
      putString("bluetoothIssue", "")
      putDouble("viewportWidth", config.screenWidthDp.toDouble())
    })
  }

  @LynxMethod
  fun storageGet(key: String, cb: Callback) {
    Reply(cb).ok(prefs.getString(key, null))
  }

  @LynxMethod
  fun storageSet(key: String, value: String, cb: Callback) {
    prefs.edit { putString(key, value) }
    Reply(cb).ok()
  }

  @LynxMethod
  fun haptic(style: String) {
    Host.runOnMain { Haptics.play(app, style) }
  }

  @LynxMethod
  fun keepScreenOn(on: Boolean) {
    Host.runOnMain {
      val window = Host.activity?.window ?: return@runOnMain
      if (on) {
        window.addFlags(WindowManager.LayoutParams.FLAG_KEEP_SCREEN_ON)
      } else {
        window.clearFlags(WindowManager.LayoutParams.FLAG_KEEP_SCREEN_ON)
      }
    }
  }

  @LynxMethod
  fun setSystemBarTheme(dark: Boolean) {
    Host.runOnMain {
      val window = Host.activity?.window ?: return@runOnMain
      val controller = WindowInsetsControllerCompat(window, window.decorView)
      controller.isAppearanceLightStatusBars = !dark
      controller.isAppearanceLightNavigationBars = !dark
    }
  }

  @LynxMethod
  fun notificationAccess(cb: Callback) {
    val flat = Settings.Secure.getString(app.contentResolver, "enabled_notification_listeners")
    val target = ComponentName(app, PipoNotificationListenerService::class.java).flattenToString()
    Reply(cb).ok(flat?.split(':')?.any { it.equals(target, ignoreCase = true) } ?: false)
  }

  @LynxMethod
  fun openNotificationSettings() {
    Host.runOnMain {
      try {
        val intent = Intent(Settings.ACTION_NOTIFICATION_LISTENER_SETTINGS)
        val activity = Host.activity
        if (activity != null) {
          activity.startActivity(intent)
        } else {
          app.startActivity(intent.addFlags(Intent.FLAG_ACTIVITY_NEW_TASK))
        }
      } catch (_: Throwable) {
        // Some devices have no notification-listener settings screen.
      }
    }
  }

  @LynxMethod
  fun pickFile(accept: String, cb: Callback) {
    val reply = Reply(cb)
    // OpenDocument filters by MIME type; extensions such as ".bin" have no
    // reliable MIME type, so anything that isn't one means "any file".
    val mime = accept.split(',').map { it.trim() }.filter { '/' in it }.ifEmpty { listOf("*/*") }
    Host.runOnMain {
      val activity = Host.activity ?: return@runOnMain reply.error("Pipo isn't in the foreground.")
      // Registered ad hoc (not in onCreate) because the request comes from JS
      // at any time; the launcher unregisters itself once it has a result.
      lateinit var launcher: ActivityResultLauncher<Array<String>>
      launcher = activity.activityResultRegistry.register(
        "pipo-pick-${requestCounter.incrementAndGet()}",
        ActivityResultContracts.OpenDocument(),
      ) { uri: Uri? ->
        launcher.unregister()
        if (uri == null) return@register reply.ok(null)
        thread(name = "pipo-pick") {
          try {
            val bytes = app.contentResolver.openInputStream(uri)?.use { it.readBytes() }
              ?: return@thread reply.error("Couldn't read that file.")
            reply.ok(JavaOnlyMap().apply {
              putString("name", displayName(uri))
              putString("data", Base64.encodeToString(bytes, Base64.NO_WRAP))
            })
          } catch (e: Exception) {
            reply.error("Couldn't read that file: ${e.message}")
          }
        }
      }
      try {
        launcher.launch(mime.toTypedArray())
      } catch (e: Exception) {
        launcher.unregister()
        reply.error("Couldn't open the file picker: ${e.message}")
      }
    }
  }

  @LynxMethod
  fun openUrl(url: String) {
    Host.runOnMain {
      try {
        val intent = Intent(Intent.ACTION_VIEW, url.toUri())
        val activity = Host.activity
        if (activity != null) {
          activity.startActivity(intent)
        } else {
          app.startActivity(intent.addFlags(Intent.FLAG_ACTIVITY_NEW_TASK))
        }
      } catch (_: Throwable) {
        // No app can open it; nothing useful to report back.
      }
    }
  }

  @LynxMethod
  fun httpGet(url: String, binary: Boolean, cb: Callback) {
    val reply = Reply(cb)
    thread(name = "pipo-http") {
      try {
        val conn = (URL(url).openConnection() as HttpURLConnection).apply {
          connectTimeout = 15_000
          readTimeout = 30_000
          instanceFollowRedirects = true
          // GitHub's API rejects requests without a User-Agent.
          setRequestProperty("User-Agent", "Pipo-App")
          setRequestProperty("Accept", if (binary) "application/octet-stream" else "application/json, */*")
        }
        try {
          val status = conn.responseCode
          val body = (if (status >= 400) conn.errorStream else conn.inputStream)?.use { it.readBytes() } ?: ByteArray(0)
          val data = if (binary) Base64.encodeToString(body, Base64.NO_WRAP) else String(body, Charsets.UTF_8)
          reply.ok(JavaOnlyMap().apply {
            putInt("status", status)
            putString("data", data)
          })
        } finally {
          conn.disconnect()
        }
      } catch (e: Throwable) {
        reply.error(e.message ?: "Network request failed")
      }
    }
  }

  @LynxMethod
  fun reload() {
    // The bundle ships inside the APK; an app update comes as a new APK.
  }

  private fun displayName(uri: Uri): String {
    app.contentResolver.query(uri, arrayOf(OpenableColumns.DISPLAY_NAME), null, null, null)?.use { c ->
      if (c.moveToFirst()) {
        val name = c.getString(0)
        if (!name.isNullOrBlank()) return name
      }
    }
    return uri.lastPathSegment ?: "file"
  }

  companion object {
    private val requestCounter = AtomicInteger()
  }
}
