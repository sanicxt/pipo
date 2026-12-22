package com.sanic.pipo

import android.content.Context
import android.os.Build
import android.os.VibrationEffect
import android.os.Vibrator
import android.os.VibratorManager

/**
 * Named haptic styles for the app. Android 11+ plays composed primitives
 * (crisp ticks, rising "pop"s); older phones fall back to predefined effects
 * or short one-shots. Touch-feedback usage, so the system setting still
 * decides whether any of it plays.
 */
object Haptics {
  private var vibrator: Vibrator? = null

  private fun vibrator(ctx: Context): Vibrator? {
    vibrator?.let { return it }
    val v = if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.S) {
      (ctx.getSystemService(Context.VIBRATOR_MANAGER_SERVICE) as? VibratorManager)?.defaultVibrator
    } else {
      @Suppress("DEPRECATION")
      ctx.getSystemService(Context.VIBRATOR_SERVICE) as? Vibrator
    }
    vibrator = v
    return v
  }

  fun play(ctx: Context, style: String) {
    val v = vibrator(ctx) ?: return
    if (!v.hasVibrator()) return
    val effect = composed(v, style) ?: predefined(style) ?: oneShot(style)
    if (effect != null) {
      v.vibrate(effect)
    } else {
      @Suppress("DEPRECATION")
      v.vibrate(15L)
    }
  }

  private fun composed(v: Vibrator, style: String): VibrationEffect? {
    if (Build.VERSION.SDK_INT < Build.VERSION_CODES.R) return null
    val c = VibrationEffect.startComposition()
    val used = mutableListOf<Int>()
    fun add(prim: Int, scale: Float, delay: Int = 0) {
      used += prim
      c.addPrimitive(prim, scale, delay)
    }
    when (style) {
      "selection" -> add(VibrationEffect.Composition.PRIMITIVE_TICK, 0.6f)
      "light" -> add(VibrationEffect.Composition.PRIMITIVE_CLICK, 0.5f)
      "medium" -> add(VibrationEffect.Composition.PRIMITIVE_CLICK, 0.9f)
      "heavy" -> add(VibrationEffect.Composition.PRIMITIVE_THUD, 1f)
      // A quick swell into a click: picking an expression, Pipo reacting.
      "pop" -> {
        add(VibrationEffect.Composition.PRIMITIVE_QUICK_RISE, 0.5f)
        add(VibrationEffect.Composition.PRIMITIVE_CLICK, 1f, 20)
      }
      "success" -> {
        add(VibrationEffect.Composition.PRIMITIVE_CLICK, 0.5f)
        add(VibrationEffect.Composition.PRIMITIVE_CLICK, 1f, 70)
      }
      "error" -> {
        add(VibrationEffect.Composition.PRIMITIVE_THUD, 0.8f)
        add(VibrationEffect.Composition.PRIMITIVE_THUD, 0.8f, 90)
      }
      // Pipo felt a gesture: a little wobble.
      "wobble" -> {
        add(VibrationEffect.Composition.PRIMITIVE_SPIN, 0.6f)
        add(VibrationEffect.Composition.PRIMITIVE_TICK, 1f, 40)
      }
      else -> add(VibrationEffect.Composition.PRIMITIVE_CLICK, 0.5f)
    }
    return if (v.areAllPrimitivesSupported(*used.toIntArray())) c.compose() else null
  }

  private fun predefined(style: String): VibrationEffect? {
    if (Build.VERSION.SDK_INT < Build.VERSION_CODES.Q) return null
    return VibrationEffect.createPredefined(
      when (style) {
        "selection" -> VibrationEffect.EFFECT_TICK
        "heavy", "pop" -> VibrationEffect.EFFECT_HEAVY_CLICK
        "success", "error", "wobble" -> VibrationEffect.EFFECT_DOUBLE_CLICK
        else -> VibrationEffect.EFFECT_CLICK
      },
    )
  }

  private fun oneShot(style: String): VibrationEffect? {
    if (Build.VERSION.SDK_INT < Build.VERSION_CODES.O) return null
    val ms = when (style) {
      "selection" -> 6L
      "light" -> 10L
      "heavy", "error" -> 30L
      else -> 18L
    }
    return VibrationEffect.createOneShot(ms, VibrationEffect.DEFAULT_AMPLITUDE)
  }
}
