package com.sanic.pipo

import android.content.res.Configuration
import android.os.Bundle
import android.widget.FrameLayout
import androidx.activity.ComponentActivity
import androidx.activity.enableEdgeToEdge
import androidx.core.view.ViewCompat
import androidx.core.view.WindowInsetsCompat
import com.lynx.tasm.LynxView
import com.lynx.tasm.LynxViewBuilder
import com.lynx.tasm.provider.AbsTemplateProvider
import com.lynx.xelement.XElementBehaviors
import org.json.JSONObject
import java.net.HttpURLConnection
import java.net.URL
import kotlin.concurrent.thread

class MainActivity : ComponentActivity() {
  private lateinit var lynxView: LynxView
  private var rendered = false
  private var resumedOnce = false
  private var lastDark = false
  private var insets: Map<String, Any>? = null

  override fun onCreate(savedInstanceState: Bundle?) {
    enableEdgeToEdge()
    super.onCreate(savedInstanceState)
    lastDark = isDark()

    lynxView = LynxViewBuilder()
      // Only elements whose libraries are packaged (see app/build.gradle.kts);
      // the others would fail to load their UI classes.
      .addBehaviors(XElementBehaviors().create().filter { it.name in XELEMENTS })
      .setTemplateProvider(TemplateProvider())
      .build(this)

    val root = FrameLayout(this)
    root.addView(
      lynxView,
      FrameLayout.LayoutParams(FrameLayout.LayoutParams.MATCH_PARENT, FrameLayout.LayoutParams.MATCH_PARENT),
    )
    setContentView(root)
    Host.attach(this, lynxView)

    // The app draws behind the system bars and pads itself, so it needs the
    // bar sizes before its first render: render waits for the first insets.
    ViewCompat.setOnApplyWindowInsetsListener(root) { _, windowInsets ->
      val bars = windowInsets.getInsets(WindowInsetsCompat.Type.systemBars())
      val density = resources.displayMetrics.density
      val props = mapOf<String, Any>(
        "statusBarHeight" to (bars.top / density).toDouble(),
        "navBarHeight" to (bars.bottom / density).toDouble(),
        // Tablets and landscape get the app's two-column layout.
        "viewportWidth" to resources.configuration.screenWidthDp.toDouble(),
      )
      if (props != insets) {
        insets = props
        if (rendered) lynxView.updateGlobalProps(props) else render(props)
      }
      windowInsets
    }
    root.post {
      if (!rendered) {
        render(
          mapOf(
            "statusBarHeight" to 0.0,
            "navBarHeight" to 0.0,
            "viewportWidth" to resources.configuration.screenWidthDp.toDouble(),
          ),
        )
      }
    }
  }

  private fun render(globalProps: Map<String, Any>) {
    rendered = true
    lynxView.updateGlobalProps(globalProps)
    // Debug builds can load a dev-server bundle:
    // adb shell am start -n com.sanic.pipo/.MainActivity -e url http://host:3000/main.lynx.bundle
    val devUrl = if (BuildConfig.DEBUG) intent?.getStringExtra("url") else null
    lynxView.renderTemplateUrl(devUrl ?: BUNDLE_ASSET, "")
  }

  override fun onResume() {
    super.onResume()
    lynxView.onEnterForeground()
    if (resumedOnce) Host.emit("pipo:resume", JSONObject())
    resumedOnce = true
  }

  override fun onPause() {
    lynxView.onEnterBackground()
    super.onPause()
  }

  override fun onConfigurationChanged(newConfig: Configuration) {
    super.onConfigurationChanged(newConfig)
    Host.emit("pipo:viewport", JSONObject().put("width", newConfig.screenWidthDp))
    val dark = isDark()
    if (dark != lastDark) {
      lastDark = dark
      Host.emit("pipo:theme", JSONObject().put("dark", dark))
    }
  }

  override fun onDestroy() {
    // Leaving the app (not a config change) should free Pipo for other phones.
    if (isFinishing) PipoBle.shutdown()
    Host.detach(this)
    lynxView.destroy()
    super.onDestroy()
  }

  fun isDark(): Boolean =
    (resources.configuration.uiMode and Configuration.UI_MODE_NIGHT_MASK) == Configuration.UI_MODE_NIGHT_YES

  private inner class TemplateProvider : AbsTemplateProvider() {
    override fun loadTemplate(uri: String, callback: AbsTemplateProvider.Callback) {
      thread(name = "pipo-template") {
        try {
          val bytes = if (uri.startsWith("http://") || uri.startsWith("https://")) {
            val conn = URL(uri).openConnection() as HttpURLConnection
            conn.connectTimeout = 5000
            conn.readTimeout = 15000
            try {
              conn.inputStream.use { it.readBytes() }
            } finally {
              conn.disconnect()
            }
          } else {
            assets.open(uri).use { it.readBytes() }
          }
          callback.onSuccess(bytes)
        } catch (e: Exception) {
          callback.onFailed("Couldn't load $uri: ${e.message}")
        }
      }
    }
  }

  companion object {
    private const val BUNDLE_ASSET = "main.lynx.bundle"
    private val XELEMENTS = setOf("svg", "x-svg", "input", "textarea", "overlay")
  }
}
