// Device state and every command the app sends to Pipo. Ported from the
// Svelte app's ble.svelte.ts; the logic is unchanged, only the plumbing
// (transport, storage, reactivity) moved to the Lynx host bridge.
import { BLE_CONFIG } from './ble-config';
import { utf8Decode, utf8Encode } from './bytes';
import { haptic, keepScreenOn, storageGet, storageSet } from './native';
import { createReactiveStore } from './store';
import {
  getBleTransport,
  type AdapterStatus,
  type BleTransport,
  type ScannedDevice,
} from './transport';

export const LAST_DEVICE_KEY = 'pipo-last-device';

export interface SavedDevice {
  address: string;
  name: string;
}

export type ActivityCategory = 'face' | 'moves' | 'clock' | 'device';
export type ActivityEntry = {
  id: number;
  ts: number;
  text: string;
  category: ActivityCategory;
};
export interface HardwareProps {
  board: string;
  panel: string;
  addr: string;
  w: number;
  h: number;
  sda: number;
  scl: number;
  imu: string;
  touch_mode: 'off' | 'fixed' | 'detect';
  touch_pin: number;
  power_rail_pin: number;
  buzzer_pin: number;
  status_led_pin: number;
  battery_adc_pin: number;
  battery: 0 | 1;
  battery_divider_ratio: number;
}

export type GestureMapping = { name: string; action: string };

// Every gesture Pipo recognises, in firmware index order (`ga=<index>:…`).
// `calTip` marks the ones with a tunable threshold and guided calibration.
export const GESTURES: {
  name: string;
  label: string;
  description: string;
  needs: 'gyro' | 'touch' | 'both';
  calTip?: string;
  /** No longer detected; kept so the indices after it stay right. */
  retired?: true;
}[] = [
  { name: 'pat', label: 'Pat', description: 'Tap the head', needs: 'touch', calTip: 'Rest a finger on the touch sensor, then tap the top repeatedly.' },
  { name: 'shake', label: 'Shake', description: 'Shake side to side', needs: 'gyro', calTip: 'Hold Pipo still, then shake side to side.' },
  { name: 'swipe', label: 'Swipe', description: 'Horizontal nudge', needs: 'both', calTip: 'Rest a finger on the touch sensor, then nudge horizontally.' },
  { name: 'pickup', label: 'Pick up', description: 'Lift or tilt upward', needs: 'gyro', calTip: 'Leave Pipo on the desk, then lift and tilt it upward.' },
  { name: 'double', label: 'Double tap', description: 'Two quick taps', needs: 'touch' },
  { name: 'knock', label: 'Knock', description: 'Knock on Pipo or the desk', needs: 'gyro' },
  { name: 'spin', label: 'Spin', description: 'Turn it on the desk', needs: 'gyro', retired: true },
  { name: 'flip', label: 'Flip', description: 'Turn it upside down', needs: 'gyro' },
  { name: 'toss', label: 'Toss', description: 'Toss it up and catch it', needs: 'gyro', retired: true },
  { name: 'rock', label: 'Rock', description: 'Hold head, rock gently', needs: 'both', retired: true },
  { name: 'hug', label: 'Hug', description: 'Lift it holding the head', needs: 'both' },
];

export function gestureLabel(name: string): string {
  return GESTURES.find((g) => g.name === name)?.label ?? capWord(name);
}

const EXPRESSION_COMMANDS = new Set([
  'happy',
  'sad',
  'angry',
  'love',
  'surprised',
  'confused',
  'sleepy',
  'curious',
  'nervous',
  'knocked',
  'glee',
  'worried',
  'focused',
  'annoyed',
  'skeptic',
  'frustrated',
  'unimpressed',
  'suspicious',
  'squint',
  'furious',
  'scared',
  'awe',
  'joy',
  'serene',
  'squeeze',
  'blank',
  'sparkle',
  'uwu',
  'xd',
  'neutral',
  'idle',
]);

const MOUTH_COMMANDS = new Set([
  'smile',
  'frown',
  'open',
  'ooo',
  'flat',
  'uwum',
  'xdm',
  'smirk',
  'zigzag',
  'bigo',
]);

const ACTION_COMMANDS = new Set([
  'blink',
  'wink',
  'winkr',
  'laugh',
  'cry',
  'talk',
  'chew',
  'wobble',
]);

const LOOK_COORDS: Record<string, { x: number; y: number }> = {
  nw: { x: -1, y: -1 },
  n: { x: 0, y: -1 },
  ne: { x: 1, y: -1 },
  w: { x: -1, y: 0 },
  center: { x: 0, y: 0 },
  e: { x: 1, y: 0 },
  sw: { x: -1, y: 1 },
  s: { x: 0, y: 1 },
  se: { x: 1, y: 1 },
};

export const pipoStore = createReactiveStore({
  connected: false,
  connecting: false,
  wokeAt: 0,
  connectError: '',
  otaRunning: false,
  otaAvailable: false,
  /** Pipo's firmware version from its sync JSON ('' = too old to say). */
  firmwareVersion: '',
  lastStatus: '',
  lastGesture: '',
  lastGestureTs: 0,
  /** Live gesture readout (firmware `gdbg`): newest first. */
  gestureDebugOn: false,
  gestureDebug: [] as string[],
  adapterState: 'Unknown' as AdapterStatus,
  permissionDenied: false,
  scanning: false,
  scanResults: [] as ScannedDevice[],
  connectedDevice: null as SavedDevice | null,
  lastSavedDevice: null as SavedDevice | null,
  currentExpression: 'neutral',
  currentMouth: 'smile',
  currentLook: { x: 0, y: 0 },
  lastActionTrigger: null as { cmd: string; ts: number } | null,
  recentExpressions: ['happy', 'sleepy', 'curious', 'love', 'glee', 'surprised'] as string[],
  activityLog: [] as ActivityEntry[],

  shuffleEnabled: true,
  shuffleExprMin: 2,
  shuffleExprMax: 5,
  shuffleNeutralMin: 2,
  shuffleNeutralMax: 5,
  breathingEnabled: true,
  breathingIntensity: 0.08,
  breathingSpeed: 0.3,
  settings: {
    ew: 36,
    eh: 36,
    es: 10,
    er: 8,
    mw: 20,
    lt: 1000,
    vt: 2000,
    bi: 3,
    gs: 6,
    os: 12,
    ss: 10,
    td: 3000,
    tr: 0,
    dp: 60,
    ee: 1,
    ct: 127,
    nd: 5000,
    st: 0,
    so: 0,
    wifiMode: 0,
  },
  display: {
    type: 'sh1106',
    addr: '0x3c',
  },
  gestureMatching: false,
  gestureInverted: false,
  gestureReactionTime: 1500,
  gestureConfidence: 70,
  gestureCooldown: 2000,
  gestureShakeThreshold: 200.0,
  gesturePatThreshold: 0.32,
  gestureSwipeThreshold: 0.45,
  gestureTouchThreshold: 0.05,
  gesturePickupTiltDeg: 30.0,
  gestureMappings: [] as GestureMapping[],
  bleDeviceName: '',
  bleWindowMs: 60000,
  clockEnabled: false,
  clockTimezoneOffset: 0,
  clockSeconds: 0,
  /** When clockSeconds was read (Date.now()); Pipo's clock runs on from there. */
  clockSecondsAt: 0,
  clock24Hour: true,
  hardware: {
    display: -1,
    gyro: -1,
    buzzer: -1,
    touch: -1,
    power: -1,
    battery: -1,
    // Why Pipo last restarted (esp_reset_reason): 'brownout', 'crash', …
    reset: '',
    props: null as HardwareProps | null,
  },
  // bars: 0-4, -1 unknown. Bars rather than a percentage, since the ADC
  // reading behind a resistor divider is only good to 100-200 mV.
  battery: { on: false, mv: 0, bars: -1 },
  wifi: { ssid: '', status: '', pass: '' },
  wifiAps: [] as { ssid: string; rssi: number; auth: number }[],
  calPhase: 'idle' as 'idle' | 'wait' | 'capturing' | 'complete' | 'timeout',
  calGesture: '',
  calPeak: 0,
  calNewThreshold: 0,
  calOldThreshold: 0,
  calCaptureMs: 0,
  calSamples: 0,
});
export const bleState = pipoStore.state;

const ACTION_LOG_LABELS: Record<string, string> = {
  blink: 'Blink',
  wink: 'Wink left',
  winkr: 'Wink right',
  laugh: 'Laugh',
  cry: 'Cry',
  talk: 'Talk',
  chew: 'Chew',
  wobble: 'Wobble',
};

let nextActivityId = 1;

export function logActivity(text: string, category: ActivityCategory) {
  bleState.activityLog = [
    { id: nextActivityId++, ts: Date.now(), text, category },
    ...bleState.activityLog,
  ].slice(0, 40);
}

const BATTERY_LABELS = ['Empty', 'Low', 'Half', 'Good', 'Full'];

/** Word for a 0-4 bar level, '' when unknown. */
export function batteryLabel(bars: number): string {
  return BATTERY_LABELS[bars] ?? '';
}

/** Older firmware reports a percentage; map it onto the 0-4 bars. */
function barsFromPct(pct: number): number {
  return pct < 0 ? -1 : Math.min(4, Math.round(pct / 25));
}

function capWord(s: string): string {
  return s ? s.charAt(0).toUpperCase() + s.slice(1) : s;
}

let transport: BleTransport;
let hostInfo: NativeHostInfo | null = null;

/** Pick the transport for this host. Call once, from the background thread. */
export function initDevice(info: NativeHostInfo) {
  hostInfo = info;
  transport = getBleTransport(info);
}

export function getHostInfo(): NativeHostInfo | null {
  return hostInfo;
}

export function usesDeviceChooser(): boolean {
  return transport?.usesChooser ?? false;
}

let statusBuffer: number[] = [];
let statusBufferAt = 0;
let unlistenDisconnect: (() => void) | null = null;
let statusHandlerRef: ((bytes: Uint8Array) => void) | null = null;

export function isMockTransport(): boolean {
  return transport?.isMock ?? false;
}

// ==================== Getters ====================
export function getConnected() { return bleState.connected; }
export function getConnecting() { return bleState.connecting; }
export function getConnectError() { return bleState.connectError; }
export function getOtaRunning() { return bleState.otaRunning; }
export function getLastStatus() { return bleState.lastStatus; }
export function getLastGesture() { return bleState.lastGesture; }
export function getShuffleEnabled() { return bleState.shuffleEnabled; }
export function getShuffleExprMin() { return bleState.shuffleExprMin; }
export function getShuffleExprMax() { return bleState.shuffleExprMax; }
export function getShuffleNeutralMin() { return bleState.shuffleNeutralMin; }
export function getShuffleNeutralMax() { return bleState.shuffleNeutralMax; }
export function getBreathingEnabled() { return bleState.breathingEnabled; }
export function getBreathingIntensity() { return bleState.breathingIntensity; }
export function getBreathingSpeed() { return bleState.breathingSpeed; }

export function getSettingsEw() { return bleState.settings.ew; }
export function getSettingsEh() { return bleState.settings.eh; }
export function getSettingsEs() { return bleState.settings.es; }
export function getSettingsEr() { return bleState.settings.er; }
export function getSettingsMw() { return bleState.settings.mw; }
export function getSettingsLt() { return bleState.settings.lt; }
export function getSettingsVt() { return bleState.settings.vt; }
export function getSettingsBi() { return bleState.settings.bi; }
export function getSettingsGs() { return bleState.settings.gs; }
export function getSettingsOs() { return bleState.settings.os; }
export function getSettingsSs() { return bleState.settings.ss; }
export function getSettingsTd() { return bleState.settings.td; }
export function getSettingsTr() { return bleState.settings.tr; }
export function getSettingsDp() { return bleState.settings.dp; }
export function getSettingsEe() { return bleState.settings.ee; }
export function getSettingsCt() { return bleState.settings.ct; }
export function getSettingsNd() { return bleState.settings.nd; }
export function getSettingsSt() { return bleState.settings.st; }
export function getBattery() { return bleState.battery; }

export function getGestureMatching() { return bleState.gestureMatching; }
export function getGestureInverted() { return bleState.gestureInverted; }
export function getGestureReactionTime() { return bleState.gestureReactionTime; }
export function getGestureConfidence() { return bleState.gestureConfidence; }
export function getGestureCooldown() { return bleState.gestureCooldown; }
export function getGestureShakeThreshold() { return bleState.gestureShakeThreshold; }
export function getGesturePatThreshold() { return bleState.gesturePatThreshold; }
export function getGestureSwipeThreshold() { return bleState.gestureSwipeThreshold; }
export function getGestureTouchThreshold() { return bleState.gestureTouchThreshold; }
export function getGesturePickupTiltDeg() { return bleState.gesturePickupTiltDeg; }

export function getGestureMappings() { return bleState.gestureMappings; }
export function getBleWindowMs() { return bleState.bleWindowMs; }
export function getClockEnabled() { return bleState.clockEnabled; }
export function getClockSeconds() { return bleState.clockSeconds; }
export function getClockTimezoneOffset() { return bleState.clockTimezoneOffset; }
export function getClock24Hour() { return bleState.clock24Hour; }
export function getHardware() { return bleState.hardware; }

// ==================== Gesture hardware requirements ====================

function gestureNeeds(name: string) {
  return GESTURES.find((g) => g.name === name)?.needs ?? 'touch';
}

export function gestureRequiresGyro(name: string): boolean {
  const needs = gestureNeeds(name);
  return needs === 'gyro' || needs === 'both';
}

export function gestureRequiresTouch(name: string): boolean {
  const needs = gestureNeeds(name);
  return needs === 'touch' || needs === 'both';
}

export function gestureSupported(name: string): boolean {
  if (!bleState.connected || bleState.hardware.gyro === -1) return true;
  const needsGyro = gestureRequiresGyro(name);
  const needsTouch = gestureRequiresTouch(name);
  if (needsGyro && bleState.hardware.gyro !== 0) return false;
  if (needsTouch && bleState.hardware.touch !== 0) return false;
  return true;
}

export function gestureBadge(name: string): string {
  if (!bleState.connected || bleState.hardware.gyro === -1) return '';
  const supported = gestureSupported(name);
  const needsGyro = gestureRequiresGyro(name);
  const needsTouch = gestureRequiresTouch(name);
  if (!supported && needsGyro && bleState.hardware.gyro !== 0) return 'Needs gyro';
  if (!supported && needsTouch) return 'Needs touch';
  if (name === 'pat' && bleState.hardware.gyro !== 0 && bleState.hardware.touch === 0) return 'Touch only';
  return '';
}

export function getWifiSsid() { return bleState.wifi.ssid; }
export function getWifiStatus() { return bleState.wifi.status; }
export function getWifiPass() { return bleState.wifi.pass; }
export function getWifiMode() { return bleState.settings.wifiMode; }
export function getWifiAps() { return bleState.wifiAps; }

// ==================== Setters ====================
export function setShuffleEnabled(val: boolean) { bleState.shuffleEnabled = val; }
export function setShuffleExprMin(val: number) { bleState.shuffleExprMin = val; }
export function setShuffleExprMax(val: number) { bleState.shuffleExprMax = val; }
export function setShuffleNeutralMin(val: number) { bleState.shuffleNeutralMin = val; }
export function setShuffleNeutralMax(val: number) { bleState.shuffleNeutralMax = val; }
export function setBreathingEnabled(val: boolean) { bleState.breathingEnabled = val; }
export function setBreathingIntensity(val: number) { bleState.breathingIntensity = val; }
export function setBreathingSpeed(val: number) { bleState.breathingSpeed = val; }

export function setSettingsEw(val: number) { bleState.settings.ew = val; }
export function setSettingsEh(val: number) { bleState.settings.eh = val; }
export function setSettingsEs(val: number) { bleState.settings.es = val; }
export function setSettingsEr(val: number) { bleState.settings.er = val; }
export function setSettingsMw(val: number) { bleState.settings.mw = val; }
export function setSettingsLt(val: number) { bleState.settings.lt = val; }
export function setSettingsVt(val: number) { bleState.settings.vt = val; }
export function setSettingsBi(val: number) { bleState.settings.bi = val; }
export function setSettingsGs(val: number) { bleState.settings.gs = val; }
export function setSettingsOs(val: number) { bleState.settings.os = val; }
export function setSettingsSs(val: number) { bleState.settings.ss = val; }
export function setSettingsTd(val: number) { bleState.settings.td = val; }
export function setSettingsTr(val: number) { bleState.settings.tr = val; }
export function setSettingsDp(val: number) { bleState.settings.dp = val; }
export function setSettingsEe(val: number) { bleState.settings.ee = val; }
export function setSettingsCt(val: number) { bleState.settings.ct = val; }
export function setSettingsNd(val: number) { bleState.settings.nd = val; }
export function setSettingsSt(val: number) { bleState.settings.st = val; }
export function setSettingsSo(val: number) { bleState.settings.so = val; }

export async function saveWifiCredentials(ssid: string, pass: string): Promise<boolean> {
  // An empty box for the network already stored means "unchanged": the app
  // never shows the stored password unless asked.
  const keepPass = !pass && ssid === bleState.wifi.ssid;
  if (!(await sendCommand(`wifi:ssid=${ssid}`))) return false;
  if (!keepPass && !(await sendCommand(`wifi:pass=${pass}`))) return false;
  bleState.wifi.ssid = ssid;
  return true;
}

export async function sendWifiSync() {
  await sendCommand('wifi:sync');
}

export function setWifiMode(mode: number) {
  bleState.settings.wifiMode = mode;
  void sendCommand(`set:wm=${mode}`);
}

let wifiPassWaiter: ((pass: string) => void) | null = null;

/** The password stored on Pipo, or null if it doesn't answer. */
export async function fetchWifiPassword(): Promise<string | null> {
  const reply = new Promise<string | null>((resolve) => {
    const done = (pass: string | null) => {
      clearTimeout(timer);
      if (wifiPassWaiter === done) wifiPassWaiter = null;
      resolve(pass);
    };
    const timer = setTimeout(() => done(null), 4000);
    wifiPassWaiter = done;
  });
  await sendCommand('wifi:get');
  return reply;
}

export async function sendWifiScan() {
  await sendCommand('wifi:scan');
}

export function setGestureMatching(val: boolean) { bleState.gestureMatching = val; }
export function setGestureInverted(val: boolean) { bleState.gestureInverted = val; }
export function setGestureReactionTime(val: number) { bleState.gestureReactionTime = val; }
export function setGestureConfidence(val: number) { bleState.gestureConfidence = val; }
export function setGestureCooldown(val: number) { bleState.gestureCooldown = val; }
export function setGestureShakeThreshold(val: number) { bleState.gestureShakeThreshold = val; }
export function setGesturePatThreshold(val: number) { bleState.gesturePatThreshold = val; }
export function setGestureSwipeThreshold(val: number) { bleState.gestureSwipeThreshold = val; }
export function setGestureTouchThreshold(val: number) { bleState.gestureTouchThreshold = val; }
export function setGesturePickupTiltDeg(val: number) { bleState.gesturePickupTiltDeg = val; }

export function setBleWindowMs(val: number) { bleState.bleWindowMs = val; }
export function setClockEnabled(val: boolean) { bleState.clockEnabled = val; }
export function setClockSeconds(val: number) {
  bleState.clockSeconds = val;
  bleState.clockSecondsAt = Date.now();
}
export function setClockTimezoneOffset(val: number) { bleState.clockTimezoneOffset = val; }
export function setClock24Hour(val: boolean) { bleState.clock24Hour = val; }

// ==================== Adapter, Permissions, Scan, Connect ====================

function setTransientError(msg: string) {
  bleState.connectError = msg;
  setTimeout(() => {
    if (bleState.connectError === msg) bleState.connectError = '';
  }, 10000);
}

export async function refreshAdapterState(askPermissions = false): Promise<boolean> {
  const avail = await transport.checkAvailability(askPermissions);
  bleState.adapterState = avail.adapterState;
  bleState.permissionDenied = !avail.permissionsGranted;
  if (!avail.ok && avail.message) {
    bleState.connectError = avail.message;
  } else if (avail.ok) {
    bleState.connectError = '';
  }
  return avail.ok;
}

export async function requestBlePermissions(): Promise<boolean> {
  const ok = await transport.requestPermissions();
  bleState.permissionDenied = !ok;
  if (ok) {
    await refreshAdapterState(false);
  }
  return ok;
}

export async function enableBluetoothAdapter(): Promise<void> {
  await transport.enableBluetooth();
  await new Promise((r) => setTimeout(r, 600));
  await refreshAdapterState(false);
}

let scanTimer: ReturnType<typeof setTimeout> | null = null;

function clearScanTimer() {
  if (scanTimer) clearTimeout(scanTimer);
  scanTimer = null;
}

export async function startScanning(timeoutMs = 8000): Promise<void> {
  bleState.connectError = '';
  const ready = await refreshAdapterState(true);
  if (!ready) return;

  bleState.scanning = true;
  bleState.scanResults = [];
  try {
    await transport.scan((devices) => {
      bleState.scanResults = devices;
    }, timeoutMs);
  } catch (err: unknown) {
    const msg = err instanceof Error ? err.message : 'Scan failed';
    setTransientError(msg);
    bleState.scanning = false;
    return;
  }
  clearScanTimer();
  // A browser chooser is already closed by now, so nothing is still scanning.
  if (transport.usesChooser) {
    bleState.scanning = false;
    return;
  }
  scanTimer = setTimeout(() => {
    bleState.scanning = false;
  }, timeoutMs);
}

export async function stopScanning(): Promise<void> {
  clearScanTimer();
  bleState.scanning = false;
  await transport?.stopScan();
}

export async function connectToDevice(address: string, name = 'Pipo'): Promise<boolean> {
  if (bleState.connecting || bleState.otaRunning) return false;
  bleState.connecting = true;
  bleState.connectError = '';
  await stopScanning();

  try {
    await transport.connect(address);
    await setupConnection({ address, name });
    await storageSet(LAST_DEVICE_KEY, { address, name });
    bleState.lastSavedDevice = { address, name };
    return true;
  } catch (error: unknown) {
    console.error('BLE connection failed:', error);
    bleState.connecting = false;
    const msg =
      error instanceof Error
        ? error.message
        : "Couldn't find Pipo. Tap Pipo's head to wake its Bluetooth, then try again.";
    setTransientError(msg);
    return false;
  }
}

export async function connect(): Promise<boolean> {
  bleState.connectError = '';
  const ready = await refreshAdapterState(true);
  if (!ready) return false;

  if (bleState.scanResults.length === 1) {
    const dev = bleState.scanResults[0];
    return connectToDevice(dev.address, dev.name);
  }

  bleState.connecting = true;
  try {
    let found: ScannedDevice[] = [];
    await new Promise<void>((resolve, reject) => {
      const timer = setTimeout(() => resolve(), 2500);
      transport
        .scan((devices) => {
          found = devices;
          bleState.scanResults = devices;
          if (devices.length > 0) {
            clearTimeout(timer);
            resolve();
          }
        }, 2500)
        .catch((err) => {
          clearTimeout(timer);
          reject(err);
        });
    });
    await transport.stopScan();
    if (found.length === 0) {
      throw new Error("Couldn't find Pipo. Tap Pipo's head to wake its Bluetooth, then try again.");
    }
    return await connectToDevice(found[0].address, found[0].name);
  } catch (error: unknown) {
    bleState.connecting = false;
    const msg =
      error instanceof Error
        ? error.message
        : "Couldn't find Pipo. Tap Pipo's head to wake its Bluetooth, then try again.";
    setTransientError(msg);
    return false;
  }
}

export async function reconnect(): Promise<boolean> {
  if (bleState.connecting || bleState.otaRunning) return false;
  bleState.connecting = true;
  bleState.connectError = '';
  try {
    const saved = await storageGet<SavedDevice | null>(LAST_DEVICE_KEY, null);
    if (!saved) {
      throw new Error('No Pipo found nearby');
    }
    bleState.lastSavedDevice = saved;
    const ready = await refreshAdapterState(false);
    if (!ready) {
      bleState.connecting = false;
      return false;
    }
    await transport.connect(saved.address);
    await setupConnection(saved);
    return true;
  } catch (error: unknown) {
    bleState.connecting = false;
    const msg = error instanceof Error ? error.message : 'No Pipo found nearby';
    setTransientError(msg);
    return false;
  }
}

export async function autoReconnect(): Promise<boolean> {
  if (transport.usesChooser) {
    await refreshAdapterState(false);
    return false;
  }
  const saved = await storageGet<SavedDevice | null>(LAST_DEVICE_KEY, null);
  bleState.lastSavedDevice = saved;
  if (!saved) {
    await refreshAdapterState(false);
    return false;
  }
  const ready = await refreshAdapterState(false);
  if (!ready) return false;
  return connectToDevice(saved.address, saved.name);
}

export async function resyncOnResume(): Promise<void> {
  if (!transport) return; // resumed before start-up finished
  if (bleState.connected && !bleState.otaRunning) {
    await sendCommand('s:'); // a dead link is dropped by the failed write
  } else if (!bleState.connecting && bleState.lastSavedDevice) {
    await autoReconnect();
  }
}

function applyStatusJson(data: any) {
  if (data.type === 'sync') {
    bleState.firmwareVersion = typeof data.fw === 'string' ? data.fw : '';
    if (typeof data.face === 'string') applyDeviceFace(data.face);
    if (data.settings) {
      Object.keys(data.settings).forEach((key) => {
        if (key in bleState.settings) {
          (bleState.settings as Record<string, unknown>)[key] = data.settings[key];
        }
      });
      if ('wm' in data.settings) bleState.settings.wifiMode = data.settings.wm;
    }
    if (data.display) {
      if (data.display.type) bleState.display.type = data.display.type;
      if (data.display.addr) bleState.display.addr = data.display.addr;
    }
    if (data.state) {
      if ('shuf' in data.state) bleState.shuffleEnabled = data.state.shuf === 1;
    }
    if (data.shuffle) {
      if ('emin' in data.shuffle) bleState.shuffleExprMin = data.shuffle.emin;
      if ('emax' in data.shuffle) bleState.shuffleExprMax = data.shuffle.emax;
      if ('nmin' in data.shuffle) bleState.shuffleNeutralMin = data.shuffle.nmin;
      if ('nmax' in data.shuffle) bleState.shuffleNeutralMax = data.shuffle.nmax;
    }
    if (data.breathing) {
      if ('on' in data.breathing) bleState.breathingEnabled = data.breathing.on === 1;
      if ('i' in data.breathing) bleState.breathingIntensity = parseFloat(data.breathing.i);
      if ('s' in data.breathing) bleState.breathingSpeed = parseFloat(data.breathing.s);
    }
    if (data.ble) {
      if ('win' in data.ble) bleState.bleWindowMs = data.ble.win;
    }
    if (data.gesture) {
      if ('gm' in data.gesture) bleState.gestureMatching = data.gesture.gm === 1;
      if ('gi' in data.gesture) bleState.gestureInverted = data.gesture.gi === 1;
      if ('rt' in data.gesture) bleState.gestureReactionTime = data.gesture.rt;
      if ('cf' in data.gesture) bleState.gestureConfidence = data.gesture.cf;
      if ('cd' in data.gesture) bleState.gestureCooldown = data.gesture.cd;
      if ('gst' in data.gesture) bleState.gestureShakeThreshold = data.gesture.gst;
      if ('gpt' in data.gesture) bleState.gesturePatThreshold = data.gesture.gpt;
      if ('gvt' in data.gesture) bleState.gestureSwipeThreshold = data.gesture.gvt;
      if ('gtt' in data.gesture) bleState.gestureTouchThreshold = data.gesture.gtt;
      if ('gtd' in data.gesture) bleState.gesturePickupTiltDeg = data.gesture.gtd;
      if (data.gesture.map && Array.isArray(data.gesture.map)) {
        bleState.gestureMappings = data.gesture.map.map((m: { n: string; a: string }) => ({
          name: m.n,
          action: m.a,
        }));
      }
    }
    if (data.clock) {
      if ('on' in data.clock) bleState.clockEnabled = data.clock.on === 1;
      if ('tz' in data.clock) bleState.clockTimezoneOffset = data.clock.tz;
      if ('sec' in data.clock) setClockSeconds(data.clock.sec);
      if ('fmt' in data.clock) bleState.clock24Hour = data.clock.fmt === 24;
    }
    if (data.battery) {
      if ('on' in data.battery) bleState.battery.on = data.battery.on === 1;
      if ('mv' in data.battery) bleState.battery.mv = data.battery.mv;
      if ('bars' in data.battery) bleState.battery.bars = data.battery.bars;
      else if ('pct' in data.battery) bleState.battery.bars = barsFromPct(data.battery.pct);
    }
    if (data.hardware) {
      if ('display' in data.hardware) bleState.hardware.display = data.hardware.display;
      if ('gyro' in data.hardware) bleState.hardware.gyro = data.hardware.gyro;
      if ('buzzer' in data.hardware) bleState.hardware.buzzer = data.hardware.buzzer;
      if ('touch' in data.hardware) bleState.hardware.touch = data.hardware.touch;
      if ('power' in data.hardware) bleState.hardware.power = data.hardware.power;
      if ('battery' in data.hardware) bleState.hardware.battery = data.hardware.battery;
      if (typeof data.hardware.reset === 'string') bleState.hardware.reset = data.hardware.reset;
      if (data.hardware.props) bleState.hardware.props = data.hardware.props;
    }
    if (data.wifi) {
      if ('ssid' in data.wifi) bleState.wifi.ssid = data.wifi.ssid;
      if ('status' in data.wifi) bleState.wifi.status = data.wifi.status;
    }
  }

  if (data.type === 'cal') {
    bleState.calPhase = data.phase || 'idle';
    if (data.gesture) bleState.calGesture = data.gesture;
    bleState.calPeak = parseFloat(data.peak) || 0;
    bleState.calNewThreshold = parseFloat(data.new) || 0;
    bleState.calOldThreshold = parseFloat(data.old) || 0;
    bleState.calCaptureMs = data.capture_ms || 0;
    bleState.calSamples = data.samples || 0;
  }

  if (data.type === 'hw') {
    if ('display' in data) bleState.hardware.display = data.display;
    if ('gyro' in data) bleState.hardware.gyro = data.gyro;
    if ('buzzer' in data) bleState.hardware.buzzer = data.buzzer;
    if ('touch' in data) bleState.hardware.touch = data.touch;
    if ('power' in data) bleState.hardware.power = data.power;
    if ('battery' in data) bleState.hardware.battery = data.battery;
    if (typeof data.reset === 'string') bleState.hardware.reset = data.reset;
    if (data.props) bleState.hardware.props = data.props;
  }

  if (data.type === 'wifi') {
    if ('ssid' in data) bleState.wifi.ssid = data.ssid;
    if ('pass' in data) {
      bleState.wifi.pass = data.pass;
      wifiPassWaiter?.(data.pass);
    }
  }

  if (data.type === 'wifi_scan') {
    if ('aps' in data && Array.isArray(data.aps)) {
      bleState.wifiAps = data.aps;
    }
  }

  bleState.lastStatus = 'Sync complete';
}

function applyDeviceFace(raw: string) {
  const face = raw.trim().toLowerCase();
  if (EXPRESSION_COMMANDS.has(face)) bleState.currentExpression = face;
}

function handleStatusBytes(bytes: Uint8Array) {
  let chunk = utf8Decode(bytes);
  const now = Date.now();

  // Long JSON replies arrive split across notifications a few ms apart. A
  // new message always opens with '{"type"', and a buffer that has sat for a
  // second lost a chunk, so either one starts over instead of jamming.
  // Pipo's own short lines never continue one either.
  const ownLine = /^(face=|gdbg:|bat:)/.test(chunk);
  if (chunk.startsWith('{"type"') || ownLine || now - statusBufferAt > 1000) statusBuffer = [];
  statusBufferAt = now;

  if (chunk.startsWith('{') || statusBuffer.length > 0) {
    // Joined as bytes: a split can fall inside a multi-byte character.
    for (const b of bytes) statusBuffer.push(b);
    chunk = utf8Decode(new Uint8Array(statusBuffer));

    let data;
    try {
      data = JSON.parse(chunk);
    } catch {
      // Incomplete (a chunk can end in '}' mid-object); wait for more.
      if (statusBuffer.length > 16384) statusBuffer = [];
      return;
    }
    statusBuffer = [];
    applyStatusJson(data);
    return;
  }

  if (chunk.startsWith('[{"n":')) {
    try {
      const mappings = JSON.parse(chunk);
      bleState.gestureMappings = mappings.map((m: { n: string; a: string }) => ({
        name: m.n,
        action: m.a,
      }));
      return;
    } catch (err) {
      console.error('Failed to parse gesture mappings:', err);
    }
  }

  const value = chunk;
  bleState.lastStatus = value;

  // bat:cal replies carry a raw mV, not a level; leave the level alone.
  if (value.startsWith('bat:') && !value.startsWith('bat:cal')) {
    const body = value.substring(4);
    bleState.battery.on = !body.startsWith('off');
    const mv = body.match(/mv=(\d+)/);
    bleState.battery.mv = mv ? parseInt(mv[1], 10) : 0;
    const bars = body.match(/^(\d)\/4/);
    const pct = body.match(/^(\d+)%/); // firmware from before bars
    bleState.battery.bars = bars ? parseInt(bars[1], 10) : pct ? barsFromPct(parseInt(pct[1], 10)) : -1;
    return;
  }

  if (value === 'gdbg:on' || value === 'gdbg:off') {
    bleState.gestureDebugOn = value === 'gdbg:on';
    return;
  }
  if (value.startsWith('gdbg:')) {
    bleState.gestureDebugOn = true;
    bleState.gestureDebug = [value.substring(5), ...bleState.gestureDebug].slice(0, 6);
    return;
  }

  // Pipo picked a face on its own (shuffle, gesture reaction).
  if (value.startsWith('face=')) {
    applyDeviceFace(value.substring(5));
    return;
  }

  if (value.startsWith('ver=')) {
    bleState.firmwareVersion = value.substring(4).trim();
    return;
  }

  if (value.startsWith('ble:name=')) {
    bleState.bleDeviceName = value.substring(9).replace(/ saved\. Reconnect now.*$/, '');
    return;
  }

  const params = ['ew', 'eh', 'es', 'er', 'mw', 'lt', 'vt', 'bi', 'gs', 'os', 'ss', 'td', 'tr', 'dp', 'ee', 'rt', 'cf', 'cd', 'gm', 'gtd'];
  if (value.includes('=') || value.includes('gs:')) {
    params.forEach((param) => {
      const match = value.match(new RegExp(`${param}=(\\d+(\\.\\d+)?)`));
      if (match) {
        const val = parseFloat(match[1]);
        if (['ew', 'eh', 'es', 'er', 'mw', 'lt', 'vt', 'bi', 'gs', 'os', 'ss', 'td', 'tr', 'dp', 'ee'].includes(param)) {
          (bleState.settings as Record<string, number>)[param] = val;
        } else if (param === 'rt') {
          bleState.gestureReactionTime = val;
        } else if (param === 'cf') {
          bleState.gestureConfidence = val;
        } else if (param === 'cd') {
          bleState.gestureCooldown = val;
        } else if (param === 'gm') {
          bleState.gestureMatching = val === 1;
        } else if (param === 'gtd') {
          bleState.gesturePickupTiltDeg = val;
        }
      }
    });
  }

  const bleWinMatch = value.match(/ble:win=(\d+)/);
  if (bleWinMatch) {
    bleState.bleWindowMs = parseInt(bleWinMatch[1]);
  }

  const shuffleMatch = value.match(/shuffle:\s*(on|off)/i);
  if (shuffleMatch) {
    bleState.shuffleEnabled = shuffleMatch[1].toUpperCase() === 'ON';
  }

  const exprMatch = value.match(/expr=(\d+)-(\d+)/);
  if (exprMatch) {
    bleState.shuffleExprMin = parseInt(exprMatch[1]);
    bleState.shuffleExprMax = parseInt(exprMatch[2]);
  }

  const neuMatch = value.match(/neutral=(\d+)-(\d+)/);
  if (neuMatch) {
    bleState.shuffleNeutralMin = parseInt(neuMatch[1]);
    bleState.shuffleNeutralMax = parseInt(neuMatch[2]);
  }

  const breathMatch = value.match(/br:(on|off)\s+i=([\d.]+)\s+s=([\d.]+)/);
  if (breathMatch) {
    bleState.breathingEnabled = breathMatch[1] === 'on';
    bleState.breathingIntensity = parseFloat(breathMatch[2]);
    bleState.breathingSpeed = parseFloat(breathMatch[3]);
  }

  const clockMatch = value.match(/clock:(on|off)\s+(\d{1,2}):(\d{2}):(\d{2})(?:\s+tz=(-?\d+))?(?:\s+fmt=(12|24))?/);
  if (clockMatch) {
    bleState.clockEnabled = clockMatch[1] === 'on';
    setClockSeconds(parseInt(clockMatch[2]) * 3600 + parseInt(clockMatch[3]) * 60 + parseInt(clockMatch[4]));
    if (clockMatch[5] !== undefined) {
      bleState.clockTimezoneOffset = parseInt(clockMatch[5]);
    }
    if (clockMatch[6] !== undefined) {
      bleState.clock24Hour = clockMatch[6] === '24';
    }
  }

  const clockFmtMatch = value.match(/clock:fmt=(12|24)/);
  if (clockFmtMatch) {
    bleState.clock24Hour = clockFmtMatch[1] === '24';
  }
}

async function setupConnection(deviceInfo: SavedDevice): Promise<void> {
  try {
    statusBuffer = [];
    statusHandlerRef = handleStatusBytes;

    // First, so a link that drops during the steps below isn't missed.
    let dropped = false;
    unlistenDisconnect?.();
    unlistenDisconnect = transport.onDisconnect(() => {
      dropped = true;
      cleanup();
    });

    await transport.subscribe(BLE_CONFIG.SERVICE_UUID, BLE_CONFIG.STATUS_CHAR_UUID, (bytes) => {
      statusHandlerRef?.(bytes);
    });

    await transport.subscribe(BLE_CONFIG.SERVICE_UUID, BLE_CONFIG.GESTURE_CHAR_UUID, (bytes) => {
      const value = utf8Decode(bytes);
      haptic('wobble');
      bleState.lastGesture = value;
      bleState.lastGestureTs = Date.now();
      const clean = value.trim().toLowerCase();
      const mapping = bleState.gestureMappings.find((m) => m.name.toLowerCase() === clean);
      const label = gestureLabel(clean);
      logActivity(
        mapping?.action ? `${label} → ${capWord(mapping.action)}` : label,
        'moves',
      );
    });

    bleState.otaAvailable = await transport.hasService(BLE_CONFIG.OTA_SERVICE_UUID);

    if (dropped) throw new Error('Pipo disconnected. Try again.');

    bleState.connected = true;
    bleState.connecting = false;
    bleState.wokeAt = Date.now();
    bleState.connectedDevice = deviceInfo;
    logActivity(`Connected to ${deviceInfo.name}`, 'device');
    haptic('success');

    setTimeout(async () => {
      if (!bleState.connected) return;
      try {
        await sendCommand('s:');
        await new Promise((r) => setTimeout(r, 120));
        await sendCommand(`clock:sync=${Date.now()},${new Date().getTimezoneOffset()}`);
      } catch {
        // ignore initial sync failure if disconnected
      }
    }, 300);
  } catch (error) {
    await dropLink();
    throw error;
  }
}

function cleanup() {
  const wasConnected = bleState.connected;
  unlistenDisconnect?.();
  unlistenDisconnect = null;
  statusHandlerRef = null;
  statusBuffer = [];
  void transport.unsubscribe(BLE_CONFIG.SERVICE_UUID, BLE_CONFIG.STATUS_CHAR_UUID);
  void transport.unsubscribe(BLE_CONFIG.SERVICE_UUID, BLE_CONFIG.GESTURE_CHAR_UUID);
  bleState.connected = false;
  bleState.connecting = false;
  bleState.wokeAt = 0;
  bleState.otaAvailable = false;
  bleState.firmwareVersion = '';
  bleState.connectedDevice = null;
  bleState.hardware = {
    display: -1,
    gyro: -1,
    buzzer: -1,
    touch: -1,
    power: -1,
    battery: -1,
    reset: '',
    props: null,
  };
  bleState.battery = { on: false, mv: 0, bars: -1 };
  if (wasConnected) {
    haptic('heavy');
    logActivity('Disconnected', 'device');
  }
}

/** After a failure: also closes the radio link, or Pipo stays connected and
 *  can't be found again. */
async function dropLink(): Promise<void> {
  cleanup();
  await transport.disconnect();
}

export async function disconnect(): Promise<void> {
  await transport.disconnect();
  cleanup();
}

let writeQueue: Promise<boolean> = Promise.resolve(true);

function updateLocalMirrorFromCommand(cmd: string) {
  const lower = cmd.trim().toLowerCase();
  const base = lower.split(/\s+/)[0];

  if (EXPRESSION_COMMANDS.has(base)) {
    bleState.currentExpression = base;
    bleState.recentExpressions = [
      base,
      ...bleState.recentExpressions.filter((e) => e !== base),
    ].slice(0, 10);
    logActivity(`Expression · ${capWord(base)}`, 'face');
  } else if (MOUTH_COMMANDS.has(base)) {
    bleState.currentMouth = base;
  } else if (base in LOOK_COORDS) {
    bleState.currentLook = LOOK_COORDS[base];
  } else if (ACTION_COMMANDS.has(base)) {
    bleState.lastActionTrigger = { cmd: base, ts: Date.now() };
    logActivity(ACTION_LOG_LABELS[base] ?? capWord(base), 'face');
  } else if (lower.startsWith('clock:sync=')) {
    logActivity('Clock synced', 'clock');
  } else if (lower.startsWith('g:map=')) {
    const body = lower.slice(6);
    const [g, a] = body.split(',');
    if (g) {
      const gLabel = gestureLabel(g);
      logActivity(`${gLabel} → ${a ? capWord(a) : 'None'}`, 'moves');
    }
  }
}

/** Sends a command, in order. Resolves to false if it didn't reach Pipo (the
 *  link is then dropped and the error shown). */
export function sendCommand(cmd: string): Promise<boolean> {
  if (!bleState.connected) return Promise.reject(new Error('Not connected'));
  updateLocalMirrorFromCommand(cmd);
  const task = writeQueue.then(async () => {
    if (!bleState.connected) return false;
    try {
      await transport.write(BLE_CONFIG.SERVICE_UUID, BLE_CONFIG.COMMAND_CHAR_UUID, utf8Encode(cmd), true);
      return true;
    } catch (e) {
      setTransientError(e instanceof Error ? e.message : 'Connection lost');
      await dropLink();
      return false;
    }
  });
  writeQueue = task.catch(() => false);
  return task;
}

// ==================== Gesture Calibration ====================

export function resetCalibrationState() {
  bleState.calPhase = 'idle';
  bleState.calGesture = '';
  bleState.calPeak = 0;
  bleState.calNewThreshold = 0;
  bleState.calOldThreshold = 0;
  bleState.calCaptureMs = 0;
  bleState.calSamples = 0;
}

const CAL_GESTURE_NAMES: Record<string, string> = {
  pat: 'gcal:pat',
  shake: 'gcal:shake',
  swipe: 'gcal:swipe',
  pickup: 'gcal:pickup',
};

export async function startCalibration(gesture: string) {
  const cmd = CAL_GESTURE_NAMES[gesture];
  if (!cmd) return;
  resetCalibrationState();
  bleState.calGesture = gesture;
  bleState.calPhase = 'wait';
  await sendCommand(cmd);
}

export async function abortCalibration() {
  await sendCommand('gcal:stop');
  resetCalibrationState();
}

export async function pollCalibrationStatus() {
  await sendCommand('gcal:status');
}

// ==================== OTA firmware update ====================

const OTA_CTRL_REQUEST = new Uint8Array([0x01]);
const OTA_CTRL_DONE = new Uint8Array([0x04]);
const OTA_CTRL_REQUEST_ACK = 0x02;
const OTA_CTRL_DONE_ACK = 0x05;
const OTA_CTRL_DONE_NAK = 0x06;
const OTA_CTRL_CREDIT = 0x07;

export async function sendOTA(
  firmware: ArrayBuffer,
  onProgress: (percent: number, status: string) => void,
): Promise<boolean> {
  if (!bleState.connected) {
    onProgress(0, 'Connect to Pipo first.');
    return false;
  }
  if (!bleState.otaAvailable) {
    onProgress(0, 'OTA service not available — flash firmware over USB first.');
    return false;
  }

  bleState.otaRunning = true;
  keepScreenOn(true);

  let aborted = false;
  let rejectPending: ((e: Error) => void) | null = null;

  const unsubDisconnect = transport.onDisconnect(() => {
    aborted = true;
    rejectPending?.(new Error('Bluetooth disconnected during update'));
    clearAck();
    wakeStream?.();
  });

  let resolveAck: ((val: Uint8Array) => void) | null = null;

  // Streaming state: credits report how many packets Pipo has written to
  // flash; a done-nak mid-stream means it gave up.
  let credited = 0;
  let streamError = '';
  let wakeStream: (() => void) | null = null;

  let ackTimer: ReturnType<typeof setTimeout> | undefined;
  const clearAck = () => {
    clearTimeout(ackTimer);
    resolveAck = null;
    rejectPending = null;
  };

  const waitAck = (timeoutMs: number): Promise<Uint8Array> => {
    const ack = new Promise<Uint8Array>((res, rej) => {
      if (aborted) return rej(new Error('disconnected'));
      resolveAck = res;
      rejectPending = rej;
      ackTimer = setTimeout(() => {
        clearAck();
        rej(new Error('Timed out waiting for Pipo'));
      }, timeoutMs);
    });
    ack.catch(() => {}); // the write before the await may fail first
    return ack;
  };

  const otaCleanup = async () => {
    clearAck();
    wakeStream?.(); // clears its timer
    unsubDisconnect();
    await transport.unsubscribe(BLE_CONFIG.OTA_SERVICE_UUID, BLE_CONFIG.OTA_CONTROL_UUID);
    keepScreenOn(false);
  };

  try {
    const packetSize = Math.max(20, Math.min(509, (await transport.mtu()) - 3));
    await transport.subscribe(BLE_CONFIG.OTA_SERVICE_UUID, BLE_CONFIG.OTA_CONTROL_UUID, (bytes) => {
      if (bytes.length === 0) return;
      const code = bytes[0];
      // Credits never answer a request; older firmware sends them as one byte.
      if (code === OTA_CTRL_CREDIT) {
        if (bytes.length >= 5) {
          credited = Math.max(credited, (bytes[1] | (bytes[2] << 8) | (bytes[3] << 16) | (bytes[4] << 24)) >>> 0);
        }
        wakeStream?.();
        return;
      }
      if (resolveAck) {
        const r = resolveAck;
        clearAck();
        r(bytes);
      } else if (code === OTA_CTRL_DONE_NAK) {
        streamError = 'Pipo rejected a firmware chunk';
        wakeStream?.();
      }
    });

    onProgress(0, 'Starting…');
    await transport.write(
      BLE_CONFIG.OTA_SERVICE_UUID,
      BLE_CONFIG.OTA_DATA_UUID,
      new Uint8Array([packetSize & 0xff, (packetSize >> 8) & 0xff]),
      true,
    );

    const total = firmware.byteLength;
    await transport.write(
      BLE_CONFIG.OTA_SERVICE_UUID,
      BLE_CONFIG.OTA_DATA_UUID,
      new Uint8Array([
        0x4c,
        0x52,
        packetSize & 0xff,
        (packetSize >> 8) & 0xff,
        total & 0xff,
        (total >> 8) & 0xff,
        (total >> 16) & 0xff,
        (total >> 24) & 0xff,
      ]),
      true,
    );

    onProgress(1, 'Requesting update…');
    const reqAckPromise = waitAck(10_000);
    await transport.write(
      BLE_CONFIG.OTA_SERVICE_UUID,
      BLE_CONFIG.OTA_CONTROL_UUID,
      OTA_CTRL_REQUEST,
      true,
    );
    const reqAckBytes = await reqAckPromise;
    const reqAck = reqAckBytes[0];

    if (reqAck !== OTA_CTRL_REQUEST_ACK) {
      onProgress(0, `Update rejected (code ${reqAck}).`);
      await otaCleanup();
      bleState.otaRunning = false;
      return false;
    }

    onProgress(2, 'Sending firmware…');
    const data = new Uint8Array(firmware);
    const totalPackets = Math.ceil(total / packetSize);
    let offset = 0;
    let packet = 0;

    // Firmware that acks with protocol 2 takes writes without response,
    // paced by credits; older firmware needs a response for every packet.
    const streaming = reqAckBytes.length >= 4 && reqAckBytes[1] >= 2;
    const window = streaming ? Math.max(1, reqAckBytes[3]) : 0;

    const waitForCredit = () =>
      new Promise<void>((res, rej) => {
        const timer = setTimeout(() => {
          wakeStream = null;
          rej(new Error('Pipo stopped taking firmware'));
        }, 10_000);
        wakeStream = () => {
          clearTimeout(timer);
          wakeStream = null;
          res();
        };
      });

    while (offset < total) {
      if (aborted) throw new Error('Bluetooth disconnected during update');
      if (streamError) throw new Error(streamError);
      if (streaming && packet - credited >= window) {
        await waitForCredit();
        continue;
      }
      const slice = data.slice(offset, offset + packetSize);
      await transport.write(BLE_CONFIG.OTA_SERVICE_UUID, BLE_CONFIG.OTA_DATA_UUID, slice, !streaming);
      offset += slice.byteLength;
      packet++;

      const pct = 2 + Math.floor((offset / total) * 93);
      if (packet % 8 === 0 || offset >= total) {
        const kbDone = (offset / 1024).toFixed(1);
        const kbTotal = (total / 1024).toFixed(1);
        onProgress(pct, `${kbDone} / ${kbTotal} KB (${packet}/${totalPackets})`);
      }
    }

    await new Promise((r) => setTimeout(r, 300));
    onProgress(96, 'Validating firmware…');
    const doneAckPromise = waitAck(30_000);
    try {
      await transport.write(
        BLE_CONFIG.OTA_SERVICE_UUID,
        BLE_CONFIG.OTA_CONTROL_UUID,
        OTA_CTRL_DONE,
        true,
      );
    } catch {
      // Device may reboot before ATT write response arrives
    }
    const doneAck = (await doneAckPromise)[0];
    await otaCleanup();

    if (doneAck === OTA_CTRL_DONE_ACK) {
      onProgress(100, 'Firmware updated');
      bleState.otaRunning = false;
      return true;
    } else {
      onProgress(96, `Validation failed (code ${doneAck}).`);
      bleState.otaRunning = false;
      return false;
    }
  } catch (err: unknown) {
    await otaCleanup();
    onProgress(0, `Update failed: ${err instanceof Error ? err.message : String(err)}`);
    bleState.otaRunning = false;
    return false;
  }
}
