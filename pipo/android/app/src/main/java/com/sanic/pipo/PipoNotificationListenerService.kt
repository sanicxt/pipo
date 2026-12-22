package com.sanic.pipo

import android.app.Notification
import android.content.pm.PackageManager
import android.os.Build
import android.service.notification.NotificationListenerService
import android.service.notification.StatusBarNotification
import org.json.JSONObject
import java.util.concurrent.ConcurrentHashMap

class PipoNotificationListenerService : NotificationListenerService() {
  private val activeCallKeys = ConcurrentHashMap.newKeySet<String>()
  private val recentFingerprints = ConcurrentHashMap<String, Long>()

  override fun onNotificationPosted(sbn: StatusBarNotification?) {
    if (sbn == null) return
    val pkg = sbn.packageName ?: return
    if (pkg == packageName) return

    val notification = sbn.notification ?: return
    val extras = notification.extras ?: return

    val isCall = notification.category == Notification.CATEGORY_CALL
    val isEvent = notification.category == Notification.CATEGORY_EVENT
    val isOngoing = (notification.flags and Notification.FLAG_ONGOING_EVENT) != 0
    val isGroupSummary = (notification.flags and Notification.FLAG_GROUP_SUMMARY) != 0

    if (isGroupSummary) return
    if (isOngoing && !isCall) return

    val title = extras.getCharSequence(Notification.EXTRA_TITLE)?.toString().orEmpty()
    val text = extras.getCharSequence(Notification.EXTRA_TEXT)?.toString().orEmpty()
    val bigText = extras.getCharSequence(Notification.EXTRA_BIG_TEXT)?.toString().orEmpty()
    val bodyRaw = if (bigText.isNotBlank() && text.isBlank()) bigText else text

    val cleanTitle = sanitize(title, 30)
    val cleanBody = sanitize(bodyRaw, 96)
    val iconName = resolveAppIcon(pkg, isCall, isEvent)

    if (isCall) {
      // Answering usually updates the ringing notification in place (same
      // key) rather than removing it, so treat an in-progress call as the end
      // of the ring and stop Pipo's call screen.
      if (isCallInProgress(notification)) {
        if (activeCallKeys.remove(sbn.key)) endCall(pkg, "Call answered")
        return
      }
      val caller = cleanTitle.ifBlank { cleanBody.ifBlank { "Incoming call" } }
      activeCallKeys.add(sbn.key)
      val cmd = "notify:call:$iconName|$caller"
      if (shouldEmit("call:${sbn.key}:$caller")) {
        dispatch(
          type = "call",
          app = resolveAppLabel(pkg),
          body = caller,
          command = cmd,
        )
      }
      return
    }

    if (isEvent) {
      val eventTitle = cleanTitle.ifBlank { resolveAppLabel(pkg) }
      val eventInfo = cleanBody.ifBlank { "Upcoming event" }
      // icon|title|when; firmware before 0.2 read icon|when| and ignores the rest.
      val cmd = "notify:cal:$iconName|$eventTitle|$eventInfo"
      if (shouldEmit("cal:${sbn.key}:$eventTitle:$eventInfo")) {
        dispatch(
          type = "cal",
          app = eventTitle,
          body = eventInfo,
          command = cmd,
        )
      }
      return
    }

    val message = when {
      cleanTitle.isNotBlank() && cleanBody.isNotBlank() -> "$cleanTitle: $cleanBody"
      cleanBody.isNotBlank() -> cleanBody
      cleanTitle.isNotBlank() -> cleanTitle
      else -> return
    }

    if (!shouldEmit("msg:$pkg:$message")) return

    val cmd = "notify:msg:$iconName|${sanitize(message, 110)}"
    dispatch(
      type = "msg",
      app = resolveAppLabel(pkg),
      body = message,
      command = cmd,
    )
  }

  override fun onNotificationRemoved(sbn: StatusBarNotification?) {
    if (sbn == null) return
    if (activeCallKeys.remove(sbn.key)) endCall(sbn.packageName ?: "", "Call ended")
  }

  private fun endCall(pkg: String, body: String) {
    dispatch(type = "call_end", app = resolveAppLabel(pkg), body = body, command = "notify:call:end")
  }

  /**
   * Ringing vs answered. CallStyle notifications (Android 12+, the stock
   * dialer and most VoIP apps) say so in EXTRA_CALL_TYPE; older ones show a
   * running call timer once answered, and drop the full-screen ring intent.
   */
  private fun isCallInProgress(n: Notification): Boolean {
    val extras = n.extras
    val callType = extras.getInt(EXTRA_CALL_TYPE, CALL_TYPE_UNKNOWN)
    if (callType == CALL_TYPE_ONGOING) return true
    if (callType == CALL_TYPE_INCOMING || callType == CALL_TYPE_SCREENING) return false
    val timer = extras.getBoolean(Notification.EXTRA_SHOW_CHRONOMETER, false)
    return timer && n.fullScreenIntent == null
  }

  private companion object {
    // Notification.EXTRA_CALL_TYPE and CallStyle.CALL_TYPE_* (API 31).
    const val EXTRA_CALL_TYPE = "android.callType"
    const val CALL_TYPE_UNKNOWN = 0
    const val CALL_TYPE_INCOMING = 1
    const val CALL_TYPE_ONGOING = 2
    const val CALL_TYPE_SCREENING = 3
  }

  private fun dispatch(type: String, app: String, body: String, command: String) {
    Host.emit(
      "pipo:notification",
      JSONObject()
        .put("type", type)
        .put("app", app)
        .put("body", body)
        .put("command", command),
    )
  }

  private fun shouldEmit(fingerprint: String): Boolean {
    val now = System.currentTimeMillis()
    val prev = recentFingerprints.put(fingerprint, now)
    if (recentFingerprints.size > 64) {
      val cutoff = now - 5_000L
      recentFingerprints.entries.removeIf { it.value < cutoff }
    }
    return prev == null || (now - prev) > 1_500L
  }

  private fun sanitize(input: String, maxLen: Int): String {
    val flat = input
      .replace("|", " ")
      .replace("\r", " ")
      .replace("\n", " ")
      .replace(Regex("\\s+"), " ")
      .trim()
    return if (flat.length > maxLen) flat.take(maxLen - 1).trimEnd() + "…" else flat
  }

  private fun resolveAppIcon(pkg: String, isCall: Boolean, isEvent: Boolean): String {
    if (isCall) return "phone"
    if (isEvent) return "calendar"

    val lower = pkg.lowercase()
    return when {
      "whatsapp" in lower -> "whatsapp"
      "discord" in lower -> "discord"
      "telegram" in lower -> "telegram"
      "instagram" in lower -> "instagram"
      "facebook.orca" in lower || "messenger" in lower -> "messenger"
      "facebook.katana" in lower -> "facebook"
      "spotify" in lower -> "spotify"
      "github" in lower -> "github"
      "linkedin" in lower -> "linkedin"
      "youtube" in lower -> "youtube"
      "zhiliaoapp" in lower || "tiktok" in lower -> "tiktok"
      "twitter" in lower -> "twitter"
      "reddit" in lower -> "reddit"
      "notion" in lower -> "notion"
      "deskclock" in lower || "alarm" in lower -> "clock"
      "calendar" in lower -> "calendar"
      "google.android.gm" in lower || "mail" in lower || "outlook" in lower -> "email"
      "dialer" in lower || "telecom" in lower || "incallui" in lower -> "phone"
      "settings" in lower -> "settings"
      else -> resolveAppLabel(pkg).lowercase().replace(Regex("[^a-z0-9]"), "").ifBlank { "notification" }
    }
  }

  private fun resolveAppLabel(pkg: String): String {
    if (pkg.isBlank()) return "Notification"
    return try {
      val info = if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.TIRAMISU) {
        packageManager.getApplicationInfo(pkg, PackageManager.ApplicationInfoFlags.of(0))
      } else {
        @Suppress("DEPRECATION")
        packageManager.getApplicationInfo(pkg, 0)
      }
      packageManager.getApplicationLabel(info).toString().ifBlank { "Notification" }
    } catch (_: Throwable) {
      "Notification"
    }
  }
}
