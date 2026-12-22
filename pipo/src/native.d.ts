// Contract between the Lynx app and its hosts. Both hosts implement it:
// the Android app (Kotlin LynxModules in android/) and the web page
// (web/, Web Bluetooth). Keep the three in sync.
//
// Every callback receives one result envelope so both hosts look the same
// to the app. Byte payloads are base64 strings: Lynx has no TextEncoder and
// base64 crosses both bridges without per-element boxing.
//
// Host -> app events arrive through GlobalEventEmitter with a single
// argument that is a JSON string:
//   'pipo:ble'           {type:'scan', devices: ScannedDevice[]}
//                        {type:'notify', service, char, data: base64}
//                        {type:'disconnect'}
//   'pipo:notification'  {type:'msg'|'call'|'call_end'|'cal', app, body, command}  (Android only)
//   'pipo:resume'        {}   app returned to the foreground
//   'pipo:theme'         {dark: boolean}   system theme changed
//   'pipo:viewport'      {width: number}   viewport width (dp / CSS px) changed

/** selection/light/medium/heavy for taps; pop, success, error and wobble for moments. */
type HapticStyle = 'selection' | 'light' | 'medium' | 'heavy' | 'pop' | 'success' | 'error' | 'wobble';

type NativeResult<T> = { ok: true; value: T } | { ok: false; error: string };
type NativeCallback<T> = (result: NativeResult<T>) => void;

interface NativeScannedDevice {
  address: string;
  name: string;
  rssi: number;
  services: string[];
}

interface NativeHostInfo {
  platform: 'android' | 'web';
  dark: boolean;
  /** Web only: the page was opened with ?mock=1. */
  mock: boolean;
  /** Notification forwarding exists on this host (Android). */
  notifications: boolean;
  /** Web only: why Bluetooth is unavailable, or '' when it is. */
  bluetoothIssue: string;
  /** Current viewport width in dp / CSS px; 'pipo:viewport' reports changes. */
  viewportWidth: number;
}

declare let NativeModules: {
  PipoBle: {
    /** Permissions (asked when ask=true on Android 12+: SCAN + CONNECT) and adapter state. */
    check(
      ask: boolean,
      cb: NativeCallback<{ adapterState: 'Unknown' | 'On' | 'Off'; permissionsGranted: boolean }>,
    ): void;
    /** Ask the user to turn Bluetooth on. */
    enable(cb: NativeCallback<null>): void;
    /**
     * Android: scan filtered to the Pipo service UUID, emitting 'scan' events with the
     * full sorted list on each change; stops by itself after timeoutMs.
     * Web: opens the browser device chooser and emits one 'scan' event with the pick.
     * The callback fires once the scan has started (Android) or the pick is done (web).
     */
    startScan(timeoutMs: number, cb: NativeCallback<null>): void;
    stopScan(cb: NativeCallback<null>): void;
    /** Connect, discover services and request a 512-byte payload MTU. Fails after ~10 s. */
    connect(address: string, cb: NativeCallback<null>): void;
    disconnect(cb: NativeCallback<null>): void;
    write(service: string, char: string, data: string, withResponse: boolean, cb: NativeCallback<null>): void;
    subscribe(service: string, char: string, cb: NativeCallback<null>): void;
    unsubscribe(service: string, char: string, cb: NativeCallback<null>): void;
    mtu(cb: NativeCallback<number>): void;
    hasService(service: string, cb: NativeCallback<boolean>): void;
  };
  PipoHost: {
    info(cb: NativeCallback<NativeHostInfo>): void;
    storageGet(key: string, cb: NativeCallback<string | null>): void;
    storageSet(key: string, value: string, cb: NativeCallback<null>): void;
    haptic(style: HapticStyle): void;
    keepScreenOn(on: boolean): void;
    setSystemBarTheme(dark: boolean): void;
    notificationAccess(cb: NativeCallback<boolean>): void;
    openNotificationSettings(): void;
    /** Let the user pick a file; value is null when cancelled. */
    pickFile(accept: string, cb: NativeCallback<{ name: string; data: string } | null>): void;
    openUrl(url: string): void;
    /**
     * GET over HTTPS, following redirects; the host makes the request, so the
     * web host is subject to CORS and resolves relative URLs against the page.
     * data is the body as text, or base64 when binary is true.
     */
    httpGet(url: string, binary: boolean, cb: NativeCallback<{ status: number; data: string }>): void;
    /** Web: reload the page (picks up a new deploy). Android: no-op. */
    reload(): void;
  };
};
