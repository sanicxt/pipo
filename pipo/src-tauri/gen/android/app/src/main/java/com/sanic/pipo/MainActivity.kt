package com.sanic.pipo

import android.content.ComponentName
import android.content.Intent
import android.os.Bundle
import android.provider.Settings
import android.view.WindowManager
import android.webkit.JavascriptInterface
import android.webkit.WebView
import androidx.activity.enableEdgeToEdge
import androidx.core.view.WindowInsetsControllerCompat
import org.json.JSONObject
import java.lang.ref.WeakReference

class MainActivity : TauriActivity() {
  override fun onCreate(savedInstanceState: Bundle?) {
    enableEdgeToEdge()
    super.onCreate(savedInstanceState)
  }

  override fun onWebViewCreate(webView: WebView) {
    super.onWebViewCreate(webView)
    webViewRef = WeakReference(webView)
    webView.addJavascriptInterface(PipoBridge(), "PipoAndroid")
  }

  override fun onDestroy() {
    webViewRef = null
    super.onDestroy()
  }

  inner class PipoBridge {
    @JavascriptInterface
    fun setKeepScreenOn(on: Boolean) {
      runOnUiThread {
        if (on) {
          window.addFlags(WindowManager.LayoutParams.FLAG_KEEP_SCREEN_ON)
        } else {
          window.clearFlags(WindowManager.LayoutParams.FLAG_KEEP_SCREEN_ON)
        }
      }
    }

    @JavascriptInterface
    fun setSystemBarTheme(isDark: Boolean) {
      runOnUiThread {
        val controller = WindowInsetsControllerCompat(window, window.decorView)
        controller.isAppearanceLightStatusBars = !isDark
        controller.isAppearanceLightNavigationBars = !isDark
      }
    }

    @JavascriptInterface
    fun isNotificationAccessEnabled(): Boolean {
      val flat = Settings.Secure.getString(contentResolver, "enabled_notification_listeners")
        ?: return false
      val target = ComponentName(this@MainActivity, PipoNotificationListenerService::class.java)
        .flattenToString()
      return flat.split(':').any { it.equals(target, ignoreCase = true) }
    }

    @JavascriptInterface
    fun openNotificationAccessSettings() {
      runOnUiThread {
        try {
          val intent = Intent(Settings.ACTION_NOTIFICATION_LISTENER_SETTINGS)
          intent.addFlags(Intent.FLAG_ACTIVITY_NEW_TASK)
          startActivity(intent)
        } catch (_: Throwable) {
          // Ignore if device lacks notification listener settings activity
        }
      }
    }
  }

  companion object {
    @Volatile
    private var webViewRef: WeakReference<WebView>? = null

    fun dispatchNotification(type: String, app: String, body: String, command: String) {
      val wv = webViewRef?.get() ?: return
      val payload = JSONObject().apply {
        put("type", type)
        put("app", app)
        put("body", body)
        put("command", command)
      }.toString()

      wv.post {
        wv.evaluateJavascript(
          "window.__pipoOnAndroidNotif && window.__pipoOnAndroidNotif($payload);",
          null,
        )
      }
    }
  }
}
