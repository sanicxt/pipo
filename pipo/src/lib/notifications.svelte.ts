import { bleState, logActivity, sendCommand } from './ble.svelte';
import {
  hasAndroidNotificationBridge,
  isNotificationAccessEnabled,
} from './platform';
import { getStoredValue, setStoredValue } from './store';
import { showToast } from './toast.svelte';

const NOTIF_PREFS_KEY = 'pipo-notif-prefs';

export interface NotificationPrefs {
  enabled: boolean;
  messages: boolean;
  calls: boolean;
  calendar: boolean;
}

export interface IncomingAndroidNotif {
  type: 'msg' | 'call' | 'call_end' | 'cal';
  app: string;
  body: string;
  command: string;
}

const DEFAULT_PREFS: NotificationPrefs = {
  enabled: true,
  messages: true,
  calls: true,
  calendar: true,
};

export const notifState = $state({
  supported: false,
  accessGranted: false,
  enabled: DEFAULT_PREFS.enabled,
  messages: DEFAULT_PREFS.messages,
  calls: DEFAULT_PREFS.calls,
  calendar: DEFAULT_PREFS.calendar,
  lastForwarded: '' as string,
});

let listenerInstalled = false;

export function refreshNotificationAccess() {
  notifState.supported = hasAndroidNotificationBridge();
  notifState.accessGranted = hasAndroidNotificationBridge()
    ? isNotificationAccessEnabled()
    : false;
}

async function persistPrefs() {
  const prefs: NotificationPrefs = {
    enabled: notifState.enabled,
    messages: notifState.messages,
    calls: notifState.calls,
    calendar: notifState.calendar,
  };
  await setStoredValue(NOTIF_PREFS_KEY, prefs);
}

export async function updateNotificationPref<K extends keyof NotificationPrefs>(
  key: K,
  value: NotificationPrefs[K],
) {
  notifState[key] = value;
  await persistPrefs();
}

async function handleIncoming(payload: IncomingAndroidNotif) {
  if (!hasAndroidNotificationBridge() || !payload?.command) return;
  if (!notifState.enabled || !bleState.connected || bleState.otaRunning) return;

  if (payload.type === 'msg' && !notifState.messages) return;
  if ((payload.type === 'call' || payload.type === 'call_end') && !notifState.calls) return;
  if (payload.type === 'cal' && !notifState.calendar) return;

  try {
    await sendCommand(payload.command);
    const label =
      payload.type === 'call'
        ? `Call · ${payload.body}`
        : payload.type === 'call_end'
          ? 'Call ended'
          : `${payload.app}: ${payload.body}`;
    notifState.lastForwarded = label;
    logActivity(label, 'device');
  } catch {
    // Ignore transient BLE disconnect during forwarding
  }
}

export async function initNotificationForwarding() {
  const saved = await getStoredValue<Partial<NotificationPrefs>>(NOTIF_PREFS_KEY, {});
  notifState.enabled = saved.enabled ?? DEFAULT_PREFS.enabled;
  notifState.messages = saved.messages ?? DEFAULT_PREFS.messages;
  notifState.calls = saved.calls ?? DEFAULT_PREFS.calls;
  notifState.calendar = saved.calendar ?? DEFAULT_PREFS.calendar;

  refreshNotificationAccess();

  if (typeof window !== 'undefined' && !listenerInstalled) {
    listenerInstalled = true;
    (
      window as unknown as {
        __pipoOnAndroidNotif?: (payload: IncomingAndroidNotif) => void;
      }
    ).__pipoOnAndroidNotif = (payload) => {
      void handleIncoming(payload);
    };
  }
}

export async function sendTestMessage() {
  if (!hasAndroidNotificationBridge() || !bleState.connected) return;
  await sendCommand('notify:msg:mochi|Hi! Pipo says hello');
  notifState.lastForwarded = 'Test message sent';
  logActivity('Test notification sent', 'device');
  showToast('Test notification sent');
}

export async function sendTestCall() {
  if (!hasAndroidNotificationBridge() || !bleState.connected) return;
  await sendCommand('notify:call:phone|Bestie');
  notifState.lastForwarded = 'Test call · Bestie';
  logActivity('Test call sent', 'device');
  showToast('Test call shown');
}

export async function sendDismissCall() {
  if (!hasAndroidNotificationBridge() || !bleState.connected) return;
  await sendCommand('notify:call:end');
  notifState.lastForwarded = 'Call dismissed';
  logActivity('Call dismissed', 'device');
  showToast('Call dismissed', 'info');
}
