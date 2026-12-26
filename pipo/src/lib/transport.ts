import { BLE_CONFIG } from './ble-config';
import { fromBase64, toBase64, utf8Decode, utf8Encode } from './bytes';
import { call, hasNativeModule, onHostEvent } from './native';

export interface ScannedDevice {
  address: string;
  name: string;
  rssi: number;
  services: string[];
}

export type AdapterStatus = 'Unknown' | 'On' | 'Off';

export interface BleAvailability {
  ok: boolean;
  adapterState: AdapterStatus;
  permissionsGranted: boolean;
  reason?: 'bluetooth-off' | 'permission-denied' | 'unsupported';
  message?: string;
}

export interface BleTransport {
  readonly isMock: boolean;
  /** The host picks the device in its own chooser (Web Bluetooth). */
  readonly usesChooser: boolean;
  checkAvailability(askPermissions?: boolean): Promise<BleAvailability>;
  requestPermissions(): Promise<boolean>;
  enableBluetooth(): Promise<void>;
  scan(onDevices: (devices: ScannedDevice[]) => void, timeoutMs?: number): Promise<void>;
  stopScan(): Promise<void>;
  connect(addr: string): Promise<void>;
  disconnect(): Promise<void>;
  write(serviceUuid: string, charUuid: string, bytes: Uint8Array, withResponse: boolean): Promise<void>;
  subscribe(serviceUuid: string, charUuid: string, cb: (bytes: Uint8Array) => void): Promise<void>;
  unsubscribe(serviceUuid: string, charUuid: string): Promise<void>;
  onDisconnect(cb: () => void): () => void;
  mtu(): Promise<number>;
  hasService(serviceUuid: string): Promise<boolean>;
}

/** Talks to the host's PipoBle module: Kotlin GATT on Android, Web Bluetooth on the web page. */
export class NativeBleTransport implements BleTransport {
  readonly isMock = false;
  private disconnectListeners = new Set<() => void>();
  private notifyHandlers = new Map<string, (bytes: Uint8Array) => void>();
  private scanCb: ((devices: ScannedDevice[]) => void) | null = null;

  constructor(
    readonly usesChooser: boolean,
    private readonly unavailableReason: string,
  ) {
    onHostEvent('pipo:ble', (ev) => {
      if (ev.type === 'notify') {
        const key = `${String(ev.service).toLowerCase()}:${String(ev.char).toLowerCase()}`;
        this.notifyHandlers.get(key)?.(fromBase64(String(ev.data ?? '')));
      } else if (ev.type === 'scan') {
        this.scanCb?.((ev.devices as ScannedDevice[]) ?? []);
      } else if (ev.type === 'disconnect') {
        this.notifyHandlers.clear();
        for (const cb of this.disconnectListeners) {
          try {
            cb();
          } catch {
            // one bad listener must not stop the others
          }
        }
      }
    });
  }

  async checkAvailability(askPermissions = false): Promise<BleAvailability> {
    if (this.unavailableReason) {
      return {
        ok: false,
        adapterState: 'Unknown',
        permissionsGranted: true,
        reason: 'unsupported',
        message: this.unavailableReason,
      };
    }
    try {
      const r = await call<{ adapterState: AdapterStatus; permissionsGranted: boolean }>((cb) =>
        NativeModules.PipoBle.check(askPermissions, cb),
      );
      if (!r.permissionsGranted) {
        return {
          ok: false,
          adapterState: r.adapterState,
          permissionsGranted: false,
          reason: 'permission-denied',
          message: 'Bluetooth permission is needed to find Pipo.',
        };
      }
      if (r.adapterState === 'Off') {
        return {
          ok: false,
          adapterState: 'Off',
          permissionsGranted: true,
          reason: 'bluetooth-off',
          message: 'Bluetooth is off. Turn it on to find Pipo.',
        };
      }
      return { ok: true, adapterState: r.adapterState, permissionsGranted: true };
    } catch (err) {
      return {
        ok: false,
        adapterState: 'Unknown',
        permissionsGranted: false,
        reason: 'unsupported',
        message: err instanceof Error ? err.message : 'Bluetooth unavailable',
      };
    }
  }

  async requestPermissions(): Promise<boolean> {
    return (await this.checkAvailability(true)).permissionsGranted;
  }

  async enableBluetooth(): Promise<void> {
    await call<null>((cb) => NativeModules.PipoBle.enable(cb));
  }

  async scan(onDevices: (devices: ScannedDevice[]) => void, timeoutMs = 8000): Promise<void> {
    this.scanCb = onDevices;
    await call<null>((cb) => NativeModules.PipoBle.startScan(timeoutMs, cb));
  }

  async stopScan(): Promise<void> {
    this.scanCb = null;
    try {
      await call<null>((cb) => NativeModules.PipoBle.stopScan(cb));
    } catch {
      // already stopped
    }
  }

  async connect(addr: string): Promise<void> {
    await call<null>((cb) => NativeModules.PipoBle.connect(addr, cb));
  }

  async disconnect(): Promise<void> {
    try {
      await call<null>((cb) => NativeModules.PipoBle.disconnect(cb));
    } catch {
      // already gone
    }
  }

  async write(serviceUuid: string, charUuid: string, bytes: Uint8Array, withResponse: boolean): Promise<void> {
    await call<null>((cb) =>
      NativeModules.PipoBle.write(serviceUuid, charUuid, toBase64(bytes), withResponse, cb),
    );
  }

  async subscribe(serviceUuid: string, charUuid: string, cb: (bytes: Uint8Array) => void): Promise<void> {
    this.notifyHandlers.set(`${serviceUuid.toLowerCase()}:${charUuid.toLowerCase()}`, cb);
    await call<null>((done) => NativeModules.PipoBle.subscribe(serviceUuid, charUuid, done));
  }

  async unsubscribe(serviceUuid: string, charUuid: string): Promise<void> {
    this.notifyHandlers.delete(`${serviceUuid.toLowerCase()}:${charUuid.toLowerCase()}`);
    try {
      await call<null>((cb) => NativeModules.PipoBle.unsubscribe(serviceUuid, charUuid, cb));
    } catch {
      // ignore during cleanup
    }
  }

  onDisconnect(cb: () => void): () => void {
    this.disconnectListeners.add(cb);
    return () => this.disconnectListeners.delete(cb);
  }

  async mtu(): Promise<number> {
    try {
      const m = await call<number>((cb) => NativeModules.PipoBle.mtu(cb));
      return m > 20 ? m : 23;
    } catch {
      return 23;
    }
  }

  async hasService(serviceUuid: string): Promise<boolean> {
    try {
      return await call<boolean>((cb) => NativeModules.PipoBle.hasService(serviceUuid, cb));
    } catch {
      return false;
    }
  }
}

/** Fake Pipo for development and the web demo (?mock=1). */
export class MockBleTransport implements BleTransport {
  readonly isMock = true;
  readonly usesChooser = false;
  private connected = false;
  private disconnectListeners = new Set<() => void>();
  private subscribers = new Map<string, (bytes: Uint8Array) => void>();
  private scanTimer: ReturnType<typeof setTimeout> | null = null;
  private calTimer: ReturnType<typeof setTimeout> | null = null;
  private otaPacketsSeen = 0;
  private mockState = {
    name: 'Pipo-Desk',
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
    wm: 0,
    shuf: 1,
    emin: 2,
    emax: 5,
    nmin: 2,
    nmax: 5,
    brOn: 1,
    brI: 0.08,
    brS: 0.3,
    bleWin: 60000,
    clockOn: false,
    clockTz: -330,
    clockFmt: 24,
    gm: true,
    gi: false,
    rt: 1500,
    cf: 70,
    cd: 2000,
    gst: 200,
    gpt: 0.32,
    gvt: 0.45,
    gtt: 0.05,
    gtd: 30,
    wifiSsid: 'Home-WiFi',
    wifiStatus: 'Synced',
    wifiPass: 'pipo1234',
    mappings: [
      { n: 'pat', a: 'happy' },
      { n: 'shake', a: 'angry' },
      { n: 'swipe', a: 'curious' },
      { n: 'pickup', a: 'surprised' },
      { n: 'double', a: 'joy' },
      { n: 'knock', a: 'surprised' },
      { n: 'spin', a: 'confused' },
      { n: 'flip', a: 'scared' },
      { n: 'toss', a: 'glee' },
      { n: 'rock', a: 'serene' },
      { n: 'hug', a: 'love' },
    ],
  };

  async checkAvailability(): Promise<BleAvailability> {
    return {
      ok: true,
      adapterState: 'On',
      permissionsGranted: true,
    };
  }

  async requestPermissions(): Promise<boolean> {
    return true;
  }

  async enableBluetooth(): Promise<void> {}

  async scan(onDevices: (devices: ScannedDevice[]) => void, timeoutMs = 8000): Promise<void> {
    await this.stopScan();
    const devices: ScannedDevice[] = [
      {
        address: 'AA:BB:CC:DD:EE:01',
        name: this.mockState.name,
        rssi: -52,
        services: [BLE_CONFIG.SERVICE_UUID],
      },
      {
        address: 'AA:BB:CC:DD:EE:02',
        name: 'Pipo-Mini',
        rssi: -71,
        services: [BLE_CONFIG.SERVICE_UUID],
      },
    ];
    this.scanTimer = setTimeout(() => {
      onDevices(devices);
    }, 250);
    if (timeoutMs > 0) {
      setTimeout(() => {
        void this.stopScan();
      }, timeoutMs);
    }
  }

  async stopScan(): Promise<void> {
    if (this.scanTimer) {
      clearTimeout(this.scanTimer);
      this.scanTimer = null;
    }
  }

  async connect(_addr: string): Promise<void> {
    await new Promise((r) => setTimeout(r, 250));
    this.connected = true;
  }

  async disconnect(): Promise<void> {
    if (!this.connected) return;
    this.connected = false;
    this.subscribers.clear();
    for (const cb of this.disconnectListeners) {
      cb();
    }
  }

  private emitText(charUuid: string, text: string) {
    const cb = this.subscribers.get(charUuid.toLowerCase());
    if (!cb) return;
    cb(utf8Encode(text));
  }

  private emitBytes(charUuid: string, bytes: number[]) {
    const cb = this.subscribers.get(charUuid.toLowerCase());
    if (!cb) return;
    cb(new Uint8Array(bytes));
  }

  async write(_serviceUuid: string, charUuid: string, bytes: Uint8Array, _withResponse: boolean): Promise<void> {
    if (!this.connected) throw new Error('Not connected');
    const id = charUuid.toLowerCase();

    if (id === BLE_CONFIG.OTA_CONTROL_UUID.toLowerCase()) {
      const code = bytes[0];
      if (code === 0x01) {
        this.otaPacketsSeen = 0;
        // Streaming ack, as current firmware: protocol 2, credit every 8, window 16.
        setTimeout(() => this.emitBytes(BLE_CONFIG.OTA_CONTROL_UUID, [0x02, 2, 8, 16]), 40);
      } else if (code === 0x04) {
        setTimeout(() => this.emitBytes(BLE_CONFIG.OTA_CONTROL_UUID, [0x05]), 120);
      }
      return;
    }

    if (id === BLE_CONFIG.OTA_DATA_UUID.toLowerCase()) {
      const isMeta = bytes.length === 8 && bytes[0] === 0x4c && bytes[1] === 0x52;
      if (!isMeta && bytes.length > 2) {
        this.otaPacketsSeen++;
        const n = this.otaPacketsSeen;
        if (n % 8 === 0) {
          const credit = [0x07, n & 0xff, (n >> 8) & 0xff, (n >> 16) & 0xff, (n >>> 24) & 0xff];
          setTimeout(() => this.emitBytes(BLE_CONFIG.OTA_CONTROL_UUID, credit), 15);
        }
      }
      return;
    }

    if (id === BLE_CONFIG.COMMAND_CHAR_UUID.toLowerCase()) {
      const cmd = utf8Decode(bytes);
      this.handleMockCommand(cmd);
    }
  }

  private handleMockCommand(cmd: string) {
    if (cmd === 's:') {
      const now = new Date();
      const clockSeconds = now.getHours() * 3600 + now.getMinutes() * 60 + now.getSeconds();
      const sync = {
        type: 'sync',
        fw: '0.1.2',
        face: 'neutral',
        settings: {
          ew: this.mockState.ew,
          eh: this.mockState.eh,
          es: this.mockState.es,
          er: this.mockState.er,
          mw: this.mockState.mw,
          lt: this.mockState.lt,
          vt: this.mockState.vt,
          bi: this.mockState.bi,
          gs: this.mockState.gs,
          os: this.mockState.os,
          ss: this.mockState.ss,
          td: this.mockState.td,
          tr: this.mockState.tr,
          dp: this.mockState.dp,
          ee: this.mockState.ee,
          ct: this.mockState.ct,
          nd: this.mockState.nd,
          st: this.mockState.st,
          so: this.mockState.so,
          wm: this.mockState.wm,
        },
        display: { type: 'sh1106', addr: '0x3C' },
        state: { shuf: this.mockState.shuf },
        shuffle: {
          emin: this.mockState.emin,
          emax: this.mockState.emax,
          nmin: this.mockState.nmin,
          nmax: this.mockState.nmax,
        },
        breathing: {
          on: this.mockState.brOn,
          i: this.mockState.brI,
          s: this.mockState.brS,
        },
        ble: { win: this.mockState.bleWin },
        gesture: {
          gm: this.mockState.gm ? 1 : 0,
          gi: this.mockState.gi ? 1 : 0,
          rt: this.mockState.rt,
          cf: this.mockState.cf,
          cd: this.mockState.cd,
          gst: this.mockState.gst,
          gpt: this.mockState.gpt,
          gvt: this.mockState.gvt,
          gtt: this.mockState.gtt,
          gtd: this.mockState.gtd,
          map: this.mockState.mappings,
        },
        clock: {
          on: this.mockState.clockOn ? 1 : 0,
          tz: this.mockState.clockTz,
          sec: clockSeconds,
          fmt: this.mockState.clockFmt,
        },
        battery: { on: 1, mv: 3990, bars: 4, pct: 100 },
        hardware: {
          display: 0,
          gyro: 0,
          buzzer: 0,
          touch: 0,
          power: 0,
          battery: 0,
          reset: 'power-on',
          props: {
            board: 'pipo-v1',
            panel: 'sh1106',
            addr: '0x3C',
            w: 128,
            h: 64,
            sda: 10,
            scl: 7,
            imu: 'MPU-6500',
            touch_mode: 'fixed',
            touch_pin: 3,
            power_rail_pin: 0,
            buzzer_pin: 4,
            status_led_pin: -1,
            battery_adc_pin: 1,
            battery: 1,
            battery_divider_ratio: 2.0,
          },
        },
        wifi: { ssid: this.mockState.wifiSsid, status: this.mockState.wifiStatus },
      };
      setTimeout(() => this.emitText(BLE_CONFIG.STATUS_CHAR_UUID, JSON.stringify(sync)), 50);
      return;
    }

    if (cmd === 'ble:name') {
      setTimeout(() => this.emitText(BLE_CONFIG.STATUS_CHAR_UUID, `ble:name=${this.mockState.name}`), 30);
      return;
    }

    if (cmd.startsWith('ble:name=')) {
      this.mockState.name = cmd.slice(9).trim() || 'Pipo';
      return;
    }

    if (cmd === 'wifi:scan') {
      setTimeout(() => {
        this.emitText(
          BLE_CONFIG.STATUS_CHAR_UUID,
          JSON.stringify({
            type: 'wifi_scan',
            aps: [
              { ssid: 'Home-WiFi', rssi: -48, auth: 3 },
              { ssid: 'Pipo-Lab', rssi: -64, auth: 3 },
              { ssid: 'Guest', rssi: -79, auth: 0 },
            ],
          }),
        );
      }, 300);
      return;
    }

    if (cmd === 'wifi:get') {
      setTimeout(() => {
        this.emitText(
          BLE_CONFIG.STATUS_CHAR_UUID,
          JSON.stringify({
            type: 'wifi',
            ssid: this.mockState.wifiSsid,
            pass: this.mockState.wifiPass,
          }),
        );
      }, 50);
      return;
    }

    if (cmd.startsWith('gcal:')) {
      const action = cmd.slice(5);
      if (action === 'stop') {
        if (this.calTimer) clearTimeout(this.calTimer);
        return;
      }
      if (action === 'status') return;
      if (this.calTimer) clearTimeout(this.calTimer);
      setTimeout(() => {
        this.emitText(
          BLE_CONFIG.STATUS_CHAR_UUID,
          JSON.stringify({ type: 'cal', phase: 'capturing', gesture: action, capture_ms: 900, samples: 45 }),
        );
      }, 600);
      this.calTimer = setTimeout(() => {
        this.emitText(
          BLE_CONFIG.STATUS_CHAR_UUID,
          JSON.stringify({
            type: 'cal',
            phase: 'complete',
            gesture: action,
            peak: 0.54,
            old: 0.32,
            new: 0.38,
            capture_ms: 3000,
            samples: 142,
          }),
        );
      }, 2200);
      return;
    }

    if (cmd.startsWith('ga=')) {
      const rest = cmd.slice(3);
      const colon = rest.indexOf(':');
      if (colon !== -1) {
        const idx = parseInt(rest.slice(0, colon), 10);
        const action = rest.slice(colon + 1).trim();
        const names = ['pat', 'shake', 'swipe', 'pickup', 'double', 'knock', 'spin', 'flip', 'toss', 'rock', 'hug'];
        const name = names[idx];
        if (name) {
          const existing = this.mockState.mappings.findIndex((m) => m.n === name);
          if (existing >= 0) {
            this.mockState.mappings[existing] = { n: name, a: action };
          } else {
            this.mockState.mappings.push({ n: name, a: action });
          }
        }
      }
      return;
    }

    if (cmd.startsWith('set:nd=')) {
      const val = parseInt(cmd.slice(7), 10);
      if (!Number.isNaN(val)) this.mockState.nd = val;
      return;
    }

    if (cmd.startsWith('set:tr=')) {
      const val = parseInt(cmd.slice(7), 10);
      if (!Number.isNaN(val)) this.mockState.tr = val;
      return;
    }

    if (cmd.startsWith('set:dp=')) {
      const val = parseInt(cmd.slice(7), 10);
      if (!Number.isNaN(val)) this.mockState.dp = val;
      return;
    }

    if (cmd.startsWith('set:ee=')) {
      const val = parseInt(cmd.slice(7), 10);
      if (!Number.isNaN(val)) this.mockState.ee = val;
      return;
    }

    if (cmd.startsWith('set:td=')) {
      const val = parseInt(cmd.slice(7), 10);
      if (!Number.isNaN(val)) this.mockState.td = val;
      return;
    }

    if (cmd.startsWith('set:st=')) {
      const val = parseInt(cmd.slice(7), 10);
      if (!Number.isNaN(val)) this.mockState.st = Math.max(0, Math.min(120, val));
      return;
    }

    if (cmd.startsWith('set:so=')) {
      const val = parseInt(cmd.slice(7), 10);
      if (!Number.isNaN(val)) this.mockState.so = Math.max(0, Math.min(60, val));
      return;
    }

    if (cmd.startsWith('sleep:timer=')) {
      const val = parseInt(cmd.slice(12), 10);
      if (!Number.isNaN(val)) this.mockState.st = Math.max(0, Math.min(120, val));
      return;
    }

    if (cmd === 'sleep' || cmd === 'sleep:now') {
      setTimeout(() => {
        this.emitText(BLE_CONFIG.STATUS_CHAR_UUID, 'sleep:ok');
        setTimeout(() => {
          void this.disconnect();
        }, 180);
      }, 40);
      return;
    }

    if (cmd.startsWith('set:wm=')) {
      const val = parseInt(cmd.slice(7), 10);
      if (val === 0 || val === 1) this.mockState.wm = val;
      return;
    }

    if (cmd.startsWith('display:contrast=')) {
      const val = parseInt(cmd.slice(17), 10);
      if (!Number.isNaN(val)) this.mockState.ct = val;
      return;
    }

    if (cmd === 'display:test') {
      setTimeout(
        () => this.emitText(BLE_CONFIG.STATUS_CHAR_UUID, 'display:test complete'),
        30,
      );
      return;
    }

    if (cmd === 'gdbg:on' || cmd === 'gdbg:off') {
      setTimeout(() => this.emitText(BLE_CONFIG.STATUS_CHAR_UUID, cmd), 30);
      if (cmd === 'gdbg:on') {
        setTimeout(
          () =>
            this.emitText(
              BLE_CONFIG.STATUS_CHAR_UUID,
              'gdbg:knock c100 w260 g40 z0.62 xy0.21 t3 y2 tp0 st45 r1/0 k0 | shak0.20 pick0.10 knoc1.94',
            ),
          600,
        );
      }
      return;
    }

    if (cmd === 'bat') {
      setTimeout(
        () => this.emitText(BLE_CONFIG.STATUS_CHAR_UUID, 'bat:4/4 mv=3990 pin=1'),
        30,
      );
      return;
    }

    if (cmd.startsWith('notify:')) {
      setTimeout(
        () => this.emitText(BLE_CONFIG.STATUS_CHAR_UUID, 'Notification shown'),
        30,
      );
      return;
    }

    if (cmd === 'clock:on') this.mockState.clockOn = true;
    if (cmd === 'clock:off') this.mockState.clockOn = false;
    if (cmd === 'clock:fmt=12') this.mockState.clockFmt = 12;
    if (cmd === 'clock:fmt=24') this.mockState.clockFmt = 24;
    if (cmd === 'gm=1') this.mockState.gm = true;
    if (cmd === 'gm=0') this.mockState.gm = false;
    if (cmd === 'ginv=1') this.mockState.gi = true;
    if (cmd === 'ginv=0') this.mockState.gi = false;
    if (cmd.startsWith('gcf=')) {
      const val = parseInt(cmd.slice(4), 10);
      if (!Number.isNaN(val)) this.mockState.cf = val;
    }
    if (cmd.startsWith('grt=')) {
      const val = parseInt(cmd.slice(4), 10);
      if (!Number.isNaN(val)) this.mockState.rt = val;
    }
    if (cmd.startsWith('gcd=')) {
      const val = parseInt(cmd.slice(4), 10);
      if (!Number.isNaN(val)) this.mockState.cd = val;
    }
    if (cmd.startsWith('gst=')) {
      const val = parseFloat(cmd.slice(4));
      if (!Number.isNaN(val)) this.mockState.gst = val;
    }
    if (cmd.startsWith('gpt=')) {
      const val = parseFloat(cmd.slice(4));
      if (!Number.isNaN(val)) this.mockState.gpt = val;
    }
    if (cmd.startsWith('gvt=')) {
      const val = parseFloat(cmd.slice(4));
      if (!Number.isNaN(val)) this.mockState.gvt = val;
    }
    if (cmd.startsWith('gtt=')) {
      const val = parseFloat(cmd.slice(4));
      if (!Number.isNaN(val)) this.mockState.gtt = val;
    }
    if (cmd.startsWith('gtd=')) {
      const val = parseFloat(cmd.slice(4));
      if (!Number.isNaN(val)) this.mockState.gtd = val;
    }
    if (cmd === 'br=1') this.mockState.brOn = 1;
    if (cmd === 'br=0') this.mockState.brOn = 0;
    if (cmd.startsWith('bri=')) {
      const val = parseFloat(cmd.slice(4));
      if (!Number.isNaN(val)) this.mockState.brI = val;
    }
    if (cmd.startsWith('brs=')) {
      const val = parseFloat(cmd.slice(4));
      if (!Number.isNaN(val)) this.mockState.brS = val;
    }
    if (cmd === 'shuffle:on') this.mockState.shuf = 1;
    if (cmd === 'shuffle:off') this.mockState.shuf = 0;
  }

  async subscribe(_serviceUuid: string, charUuid: string, cb: (bytes: Uint8Array) => void): Promise<void> {
    this.subscribers.set(charUuid.toLowerCase(), cb);
  }

  async unsubscribe(_serviceUuid: string, charUuid: string): Promise<void> {
    this.subscribers.delete(charUuid.toLowerCase());
  }

  onDisconnect(cb: () => void): () => void {
    this.disconnectListeners.add(cb);
    return () => this.disconnectListeners.delete(cb);
  }

  async mtu(): Promise<number> {
    return 512;
  }

  async hasService(serviceUuid: string): Promise<boolean> {
    const id = serviceUuid.toLowerCase();
    return (
      id === BLE_CONFIG.SERVICE_UUID.toLowerCase() ||
      id === BLE_CONFIG.OTA_SERVICE_UUID.toLowerCase()
    );
  }
}

let instance: BleTransport | null = null;

export function getBleTransport(info: NativeHostInfo): BleTransport {
  if (instance) return instance;
  instance =
    info.mock || !hasNativeModule('PipoBle')
      ? new MockBleTransport()
      : new NativeBleTransport(info.platform === 'web', info.bluetoothIssue);
  return instance;
}
