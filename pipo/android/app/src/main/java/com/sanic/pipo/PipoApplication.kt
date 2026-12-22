package com.sanic.pipo

import android.app.Application
import android.graphics.Typeface
import com.facebook.drawee.backends.pipeline.Fresco
import com.lynx.service.http.LynxHttpService
import com.lynx.service.image.LynxImageService
import com.lynx.service.log.LynxLogService
import com.lynx.tasm.LynxEnv
import com.lynx.tasm.behavior.shadow.text.TypefaceCache
import com.lynx.tasm.service.LynxServiceCenter

class PipoApplication : Application() {
  override fun onCreate() {
    super.onCreate()
    instance = this

    // LynxImageService decodes through Fresco, so Fresco must be up first.
    Fresco.initialize(this)
    LynxServiceCenter.inst().registerService(LynxImageService.getInstance())
    LynxServiceCenter.inst().registerService(LynxLogService)
    LynxServiceCenter.inst().registerService(LynxHttpService)

    LynxEnv.inst().init(this, null, null, null)
    LynxEnv.inst().registerModule("PipoBle", PipoBleModule::class.java)
    LynxEnv.inst().registerModule("PipoHost", PipoHostModule::class.java)
    registerFonts()
  }

  // M PLUS Rounded 1c under the names app.css uses. Lynx keeps one typeface
  // per family and style (assets/fonts/<family>.ttf and <family>_bold.ttf)
  // and doesn't pick a file by numeric weight, so each weight the CSS uses
  // (400, 700, 800) is its own family with the same file in both slots.
  private fun registerFonts() {
    for (family in listOf(BODY_FONT, BOLD_FONT, HEAVY_FONT)) {
      for (style in listOf(Typeface.NORMAL, Typeface.BOLD)) {
        TypefaceCache.cacheTypefaceFromAssets(assets, family, style, "fonts")
      }
    }
  }

  companion object {
    const val BODY_FONT = "Pipo Rounded"
    const val BOLD_FONT = "Pipo Rounded Bold"
    const val HEAVY_FONT = "Pipo Rounded Heavy"

    lateinit var instance: PipoApplication
      private set
  }
}
