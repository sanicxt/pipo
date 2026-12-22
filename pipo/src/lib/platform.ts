import { platform } from '@tauri-apps/plugin-os';

export type AppPlatform = 'android' | 'ios' | 'linux' | 'macos' | 'windows' | 'web';

let cachedPlatform: AppPlatform | null = null;

export function isTauriRuntime(): boolean {
  return typeof window !== 'undefined' && '__TAURI_INTERNALS__' in window;
}

export function getAppPlatform(): AppPlatform {
  if (cachedPlatform) return cachedPlatform;
  if (!isTauriRuntime()) {
    cachedPlatform = 'web';
    return cachedPlatform;
  }
  try {
    const p = platform();
    if (p === 'android' || p === 'ios' || p === 'linux' || p === 'macos' || p === 'windows') {
      cachedPlatform = p;
    } else {
      cachedPlatform = 'linux';
    }
  } catch {
    cachedPlatform = 'web';
  }
  return cachedPlatform;
}

export function isMobilePlatform(): boolean {
  const p = getAppPlatform();
  return p === 'android' || p === 'ios';
}

export async function triggerHaptic(style: 'light' | 'medium' | 'selection' = 'light'): Promise<void> {
  if (!isMobilePlatform()) return;
  try {
    const haptics = await import('@tauri-apps/plugin-haptics');
    if (style === 'selection') {
      await haptics.selectionFeedback();
    } else {
      await haptics.impactFeedback(style);
    }
  } catch {
    // Haptics not available on this target
  }
}

let webWakeLock: WakeLockSentinel | null = null;

interface PipoAndroidBridge {
  setKeepScreenOn?: (v: boolean) => void;
  setSystemBarTheme?: (dark: boolean) => void;
  isNotificationAccessEnabled?: () => boolean;
  openNotificationAccessSettings?: () => void;
}

function getAndroidBridge(): PipoAndroidBridge | undefined {
  if (typeof window === 'undefined') return undefined;
  return (window as unknown as { PipoAndroid?: PipoAndroidBridge }).PipoAndroid;
}

export async function setKeepScreenOn(on: boolean): Promise<void> {
  if (typeof window === 'undefined') return;
  const bridge = getAndroidBridge();
  if (bridge?.setKeepScreenOn) {
    bridge.setKeepScreenOn(on);
    return;
  }
  try {
    if (on && 'wakeLock' in navigator) {
      webWakeLock = await navigator.wakeLock.request('screen');
    } else if (!on && webWakeLock) {
      await webWakeLock.release();
      webWakeLock = null;
    }
  } catch {
    // Ignore wake lock errors
  }
}

export function setSystemBarTheme(isDark: boolean): void {
  getAndroidBridge()?.setSystemBarTheme?.(isDark);
}

export function hasAndroidNotificationBridge(): boolean {
  const bridge = getAndroidBridge();
  return Boolean(bridge?.isNotificationAccessEnabled && bridge?.openNotificationAccessSettings);
}

export function isNotificationAccessEnabled(): boolean {
  try {
    return getAndroidBridge()?.isNotificationAccessEnabled?.() ?? false;
  } catch {
    return false;
  }
}

export function openNotificationAccessSettings(): void {
  try {
    getAndroidBridge()?.openNotificationAccessSettings?.();
  } catch {
    // Ignore if unsupported
  }
}
