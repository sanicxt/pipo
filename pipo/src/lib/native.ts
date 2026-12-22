// Promise wrappers over the host modules declared in ../native.d.ts, plus the
// host event bus. Call these only from effects and event handlers: they touch
// NativeModules and lynx.getJSModule, which exist on the background thread only.

export function call<T>(fn: (cb: NativeCallback<T>) => void): Promise<T> {
  return new Promise<T>((resolve, reject) => {
    try {
      fn((r) => {
        // Hosts may hand back the envelope as a JSON string.
        const res = (typeof r === 'string' ? JSON.parse(r) : r) as NativeResult<T>;
        if (res && res.ok) resolve(res.value);
        else reject(new Error((res && !res.ok && res.error) || 'Native call failed'));
      });
    } catch (e) {
      reject(e instanceof Error ? e : new Error(String(e)));
    }
  });
}

type Listener = (payload: Record<string, unknown>) => void;
const listeners = new Map<string, Set<Listener>>();
const installed = new Set<string>();

function normalize(args: unknown[]): Record<string, unknown> {
  let v: unknown = args.length === 1 ? args[0] : args;
  if (Array.isArray(v) && v.length === 1) v = v[0];
  if (typeof v === 'string') {
    try {
      v = JSON.parse(v);
    } catch {
      return {};
    }
  }
  return (v ?? {}) as Record<string, unknown>;
}

/** Subscribe to a host event ('pipo:ble', 'pipo:notification', ...). */
export function onHostEvent(name: string, fn: Listener): () => void {
  let set = listeners.get(name);
  if (!set) {
    set = new Set();
    listeners.set(name, set);
  }
  set.add(fn);
  if (!installed.has(name)) {
    installed.add(name);
    lynx.getJSModule('GlobalEventEmitter').addListener(name, (...args: unknown[]) => {
      const payload = normalize(args);
      for (const l of listeners.get(name) ?? []) {
        try {
          l(payload);
        } catch (e) {
          console.error(`[pipo] ${name} listener failed`, e);
        }
      }
    });
  }
  return () => set.delete(fn);
}

export function hasNativeModule(name: 'PipoBle' | 'PipoHost'): boolean {
  try {
    return typeof NativeModules !== 'undefined' && !!(NativeModules as Record<string, unknown>)[name];
  } catch {
    return false;
  }
}

const FALLBACK_INFO: NativeHostInfo = {
  platform: 'web',
  dark: false,
  mock: true,
  notifications: false,
  bluetoothIssue: '',
  viewportWidth: 0,
};

export async function hostInfo(): Promise<NativeHostInfo> {
  // Without a host (Lynx Explorer, rspeedy dev preview) run against the mock device.
  if (!hasNativeModule('PipoHost')) return FALLBACK_INFO;
  try {
    return await call<NativeHostInfo>((cb) => NativeModules.PipoHost.info(cb));
  } catch {
    return FALLBACK_INFO;
  }
}

const memoryStore = new Map<string, string>();

export async function storageGet<T>(key: string, fallback: T): Promise<T> {
  try {
    const raw = hasNativeModule('PipoHost')
      ? await call<string | null>((cb) => NativeModules.PipoHost.storageGet(key, cb))
      : (memoryStore.get(key) ?? null);
    return raw ? (JSON.parse(raw) as T) : fallback;
  } catch {
    return fallback;
  }
}

export async function storageSet<T>(key: string, value: T): Promise<void> {
  const raw = JSON.stringify(value);
  if (!hasNativeModule('PipoHost')) {
    memoryStore.set(key, raw);
    return;
  }
  try {
    await call<null>((cb) => NativeModules.PipoHost.storageSet(key, raw, cb));
  } catch {
    // Settings are a convenience; losing one write isn't worth surfacing.
  }
}

export function haptic(style: HapticStyle = 'light') {
  if (hasNativeModule('PipoHost')) NativeModules.PipoHost.haptic(style);
}

export function keepScreenOn(on: boolean) {
  if (hasNativeModule('PipoHost')) NativeModules.PipoHost.keepScreenOn(on);
}

export function setSystemBarTheme(dark: boolean) {
  if (hasNativeModule('PipoHost')) NativeModules.PipoHost.setSystemBarTheme(dark);
}

export async function notificationAccess(): Promise<boolean> {
  if (!hasNativeModule('PipoHost')) return false;
  try {
    return await call<boolean>((cb) => NativeModules.PipoHost.notificationAccess(cb));
  } catch {
    return false;
  }
}

export function openNotificationSettings() {
  if (hasNativeModule('PipoHost')) NativeModules.PipoHost.openNotificationSettings();
}

export function pickFile(accept: string): Promise<{ name: string; data: string } | null> {
  if (!hasNativeModule('PipoHost')) return Promise.resolve(null);
  return call((cb) => NativeModules.PipoHost.pickFile(accept, cb));
}

export function openUrl(url: string) {
  if (hasNativeModule('PipoHost')) NativeModules.PipoHost.openUrl(url);
}

export async function httpGet(url: string, binary = false): Promise<{ status: number; data: string }> {
  if (!hasNativeModule('PipoHost')) throw new Error('No network on this host');
  return call((cb) => NativeModules.PipoHost.httpGet(url, binary, cb));
}

export function reloadApp() {
  if (hasNativeModule('PipoHost')) NativeModules.PipoHost.reload();
}
