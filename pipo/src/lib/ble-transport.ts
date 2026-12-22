import * as blec from '@mnlphlp/plugin-blec';
import { BLE_CONFIG } from './ble-config';
import { isTauriRuntime } from './platform';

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

class BlecTransport implements BleTransport {
  readonly isMock = false;
  private connectedAddress: string | null = null;
  private disconnectListeners = new Set<() => void>();
  private connection: blec.BleConnection | null = null;

  private notifyDisconnect() {
    this.connectedAddress = null;
    this.connection = null;
    for (const cb of this.disconnectListeners) {
      try {
        cb();
      } catch {
        // ignore listener error
      }
    }
  }

  async checkAvailability(askPermissions = false): Promise<BleAvailability> {
    try {
      const permissionsGranted = await blec.checkPermissions(askPermissions);
      if (!permissionsGranted) {
        return {
          ok: false,
          adapterState: 'Unknown',
          permissionsGranted: false,
          reason: 'permission-denied',
          message: 'Bluetooth permission is needed to find Pipo.',
        };
      }
      const adapterState = await blec.getAdapterState();
      if (adapterState === 'Off') {
        return {
          ok: false,
          adapterState,
          permissionsGranted: true,
          reason: 'bluetooth-off',
          message: 'Bluetooth is off. Turn it on to find Pipo.',
        };
      }
      return {
        ok: true,
        adapterState,
        permissionsGranted: true,
      };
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
    try {
      return await blec.checkPermissions(true);
    } catch {
      return false;
    }
  }

  async enableBluetooth(): Promise<void> {
    await blec.enableBluetooth();
  }

  async scan(onDevices: (devices: ScannedDevice[]) => void, timeoutMs = 8000): Promise<void> {
    const targetUuid = BLE_CONFIG.SERVICE_UUID.toLowerCase();
    await blec.startScan((devices) => {
      const seen = new Map<string, ScannedDevice>();
      for (const d of devices) {
        const services = d.services ?? [];
        if (!services.some((s) => s.toLowerCase() === targetUuid)) continue;
        seen.set(d.address, {
          address: d.address,
          name: d.name?.trim() || 'Pipo',
          rssi: d.rssi ?? -99,
          services,
        });
      }
      const sorted = Array.from(seen.values()).sort((a, b) => b.rssi - a.rssi);
      onDevices(sorted);
    }, timeoutMs);
  }

  async stopScan(): Promise<void> {
    try {
      await blec.stopScan();
    } catch {
      // ignore if scan already stopped
    }
  }

  async connect(addr: string): Promise<void> {
    try {
      await blec.disconnectAll();
    } catch {
      // ignore
    }
    this.connectedAddress = addr;
    this.connection = await blec.connect(addr, () => {
      this.notifyDisconnect();
    });
  }

  async disconnect(): Promise<void> {
    const addr = this.connectedAddress;
    this.connectedAddress = null;
    this.connection = null;
    try {
      if (addr) {
        await blec.disconnect(addr);
      } else {
        await blec.disconnectAll();
      }
    } catch {
      // ignore
    }
  }

  async write(serviceUuid: string, charUuid: string, bytes: Uint8Array, withResponse: boolean): Promise<void> {
    const writeType: blec.WriteType = withResponse ? 'withResponse' : 'withoutResponse';
    if (this.connection) {
      await this.connection.send(charUuid, Array.from(bytes), writeType, serviceUuid);
    } else {
      await blec.send(charUuid, Array.from(bytes), writeType, serviceUuid);
    }
  }

  async subscribe(serviceUuid: string, charUuid: string, cb: (bytes: Uint8Array) => void): Promise<void> {
    if (this.connection) {
      await this.connection.subscribe(charUuid, serviceUuid, (data) => cb(new Uint8Array(data)));
    } else {
      await blec.subscribe(charUuid, serviceUuid, (data) => cb(new Uint8Array(data)));
    }
  }

  async unsubscribe(serviceUuid: string, charUuid: string): Promise<void> {
    try {
      if (this.connection) {
        await this.connection.unsubscribe(charUuid, serviceUuid);
      } else {
        await blec.unsubscribe(charUuid, serviceUuid);
      }
    } catch {
      // ignore unsubscribe failures during cleanup
    }
  }

  onDisconnect(cb: () => void): () => void {
    this.disconnectListeners.add(cb);
    return () => this.disconnectListeners.delete(cb);
  }

  async mtu(): Promise<number> {
    try {
      const m = this.connection ? await this.connection.getMtu() : await blec.getMtu();
      return m > 20 ? m : 23;
    } catch {
      return 23;
    }
  }

  async hasService(serviceUuid: string): Promise<boolean> {
    if (!this.connectedAddress) return false;
    try {
      const services = this.connection
        ? await this.connection.listServices()
        : await blec.listServices(this.connectedAddress);
      if (!Array.isArray(services)) return false;
      const target = serviceUuid.toLowerCase();
      return services.some((s) => s.uuid.toLowerCase() === target);
    } catch {
      return false;
    }
  }
}

class MockBleTransport implements BleTransport {
  readonly isMock = true;
  private connected = false;
  private disconnectListeners = new Set<() => void>();
  private subscribers = new Map<string, (bytes: Uint8Array) => void>();
  private scanTimer: ReturnType<typeof setTimeout> | null = null;
  private calTimer: ReturnType<typeof setTimeout> | null = null;
  private otaExpectedPackets = 0;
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
    cb(new TextEncoder().encode(text));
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
        setTimeout(() => this.emitBytes(BLE_CONFIG.OTA_CONTROL_UUID, [0x02]), 40);
      } else if (code === 0x04) {
        setTimeout(() => this.emitBytes(BLE_CONFIG.OTA_CONTROL_UUID, [0x05]), 120);
      }
      return;
    }

    if (id === BLE_CONFIG.OTA_DATA_UUID.toLowerCase()) {
      if (bytes.length === 8 && bytes[0] === 0x4c && bytes[1] === 0x52) {
        const pktSize = bytes[2] | (bytes[3] << 8);
        const total = bytes[4] | (bytes[5] << 8) | (bytes[6] << 16) | (bytes[7] << 24);
        this.otaExpectedPackets = Math.ceil(total / Math.max(1, pktSize));
      } else if (bytes.length > 2) {
        this.otaPacketsSeen++;
        if (this.otaPacketsSeen % 128 === 0 || this.otaPacketsSeen === this.otaExpectedPackets) {
          setTimeout(() => this.emitBytes(BLE_CONFIG.OTA_CONTROL_UUID, [0x07]), 15);
        }
      }
      return;
    }

    if (id === BLE_CONFIG.COMMAND_CHAR_UUID.toLowerCase()) {
      const cmd = new TextDecoder().decode(bytes);
      this.handleMockCommand(cmd);
    }
  }

  private handleMockCommand(cmd: string) {
    if (cmd === 's:') {
      const now = new Date();
      const clockSeconds = now.getHours() * 3600 + now.getMinutes() * 60 + now.getSeconds();
      const sync = {
        type: 'sync',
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
        battery: { on: 1, mv: 3990, pct: 87, health: 98, cycles: 42, cal: 1 },
        hardware: {
          display: 0,
          gyro: 0,
          buzzer: 0,
          touch: 0,
          power: 0,
          battery: 0,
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
        const names = ['pat', 'shake', 'swipe', 'pickup'];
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

    if (cmd === 'bat') {
      setTimeout(
        () => this.emitText(BLE_CONFIG.STATUS_CHAR_UUID, 'bat:87% mv=3990 pin=1'),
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

class WebBleTransport implements BleTransport {
  readonly isMock = false;
  // eslint-disable-next-line @typescript-eslint/no-explicit-any
  private device: any = null;
  // eslint-disable-next-line @typescript-eslint/no-explicit-any
  private server: any = null;
  // eslint-disable-next-line @typescript-eslint/no-explicit-any
  private characteristics = new Map<string, any>();
  private notifyHandlers = new Map<string, (ev: Event) => void>();
  private disconnectListeners = new Set<() => void>();
  private boundOnDisconnect = () => this.notifyDisconnect();

  private notifyDisconnect() {
    this.server = null;
    this.characteristics.clear();
    this.notifyHandlers.clear();
    for (const cb of this.disconnectListeners) {
      try {
        cb();
      } catch {
        // ignore listener error
      }
    }
  }

  private getNavBt() {
    if (typeof navigator === 'undefined') return null;
    // eslint-disable-next-line @typescript-eslint/no-explicit-any
    return (navigator as any).bluetooth ?? null;
  }

  async checkAvailability(): Promise<BleAvailability> {
    if (!this.getNavBt()) {
      return {
        ok: false,
        adapterState: 'Unknown',
        permissionsGranted: false,
        reason: 'unsupported',
        message: 'Web Bluetooth is not supported in this browser. Try Chrome or Edge.',
      };
    }
    return {
      ok: true,
      adapterState: 'On',
      permissionsGranted: true,
    };
  }

  async requestPermissions(): Promise<boolean> {
    return this.getNavBt() !== null;
  }

  async enableBluetooth(): Promise<void> {}

  async scan(onDevices: (devices: ScannedDevice[]) => void): Promise<void> {
    const bt = this.getNavBt();
    if (!bt) throw new Error('Web Bluetooth is not supported in this browser.');
    const dev = await bt.requestDevice({
      filters: [{ services: [BLE_CONFIG.SERVICE_UUID] }],
      optionalServices: [BLE_CONFIG.SERVICE_UUID, BLE_CONFIG.OTA_SERVICE_UUID],
    });
    if (!dev) return;
    this.device = dev;
    onDevices([
      {
        address: dev.id || 'web-ble',
        name: dev.name || 'Pipo',
        rssi: -55,
        services: [BLE_CONFIG.SERVICE_UUID],
      },
    ]);
  }

  async stopScan(): Promise<void> {}

  private async getChar(serviceUuid: string, charUuid: string) {
    const key = `${serviceUuid.toLowerCase()}:${charUuid.toLowerCase()}`;
    const cached = this.characteristics.get(key);
    if (cached) return cached;
    if (!this.server) throw new Error('Not connected');
    const svc = await this.server.getPrimaryService(serviceUuid);
    const ch = await svc.getCharacteristic(charUuid);
    this.characteristics.set(key, ch);
    return ch;
  }

  async connect(addr: string): Promise<void> {
    const bt = this.getNavBt();
    if (!bt) throw new Error('Web Bluetooth is not supported in this browser.');
    if (!this.device || (addr && this.device.id && this.device.id !== addr)) {
      if (typeof bt.getDevices === 'function') {
        const paired = await bt.getDevices();
        // eslint-disable-next-line @typescript-eslint/no-explicit-any
        const match = paired.find((d: any) => d.id === addr);
        if (match) this.device = match;
      }
    }
    if (!this.device) {
      throw new Error('Select Pipo from the browser Bluetooth picker first.');
    }
    this.device.removeEventListener('gattserverdisconnected', this.boundOnDisconnect);
    this.device.addEventListener('gattserverdisconnected', this.boundOnDisconnect);
    this.server = await this.device.gatt.connect();
  }

  async disconnect(): Promise<void> {
    if (this.device) {
      this.device.removeEventListener('gattserverdisconnected', this.boundOnDisconnect);
      if (this.device.gatt?.connected) {
        this.device.gatt.disconnect();
      }
    }
    this.notifyDisconnect();
  }

  async write(serviceUuid: string, charUuid: string, bytes: Uint8Array, withResponse: boolean): Promise<void> {
    const ch = await this.getChar(serviceUuid, charUuid);
    const buf = bytes.buffer.slice(bytes.byteOffset, bytes.byteOffset + bytes.byteLength);
    if (withResponse && typeof ch.writeValueWithResponse === 'function') {
      await ch.writeValueWithResponse(buf);
    } else if (typeof ch.writeValueWithoutResponse === 'function') {
      await ch.writeValueWithoutResponse(buf);
    } else {
      await ch.writeValue(buf);
    }
  }

  async subscribe(serviceUuid: string, charUuid: string, cb: (bytes: Uint8Array) => void): Promise<void> {
    const ch = await this.getChar(serviceUuid, charUuid);
    const key = `${serviceUuid.toLowerCase()}:${charUuid.toLowerCase()}`;
    const prev = this.notifyHandlers.get(key);
    if (prev) ch.removeEventListener('characteristicvaluechanged', prev);
    const handler = (ev: Event) => {
      // eslint-disable-next-line @typescript-eslint/no-explicit-any
      const dv = (ev.target as any)?.value as DataView | undefined;
      if (dv) {
        cb(new Uint8Array(dv.buffer, dv.byteOffset, dv.byteLength));
      }
    };
    this.notifyHandlers.set(key, handler);
    ch.addEventListener('characteristicvaluechanged', handler);
    await ch.startNotifications();
  }

  async unsubscribe(serviceUuid: string, charUuid: string): Promise<void> {
    const key = `${serviceUuid.toLowerCase()}:${charUuid.toLowerCase()}`;
    const ch = this.characteristics.get(key);
    const handler = this.notifyHandlers.get(key);
    if (ch && handler) {
      ch.removeEventListener('characteristicvaluechanged', handler);
    }
    this.notifyHandlers.delete(key);
    try {
      await ch?.stopNotifications();
    } catch {
      // ignore if disconnected
    }
  }

  onDisconnect(cb: () => void): () => void {
    this.disconnectListeners.add(cb);
    return () => this.disconnectListeners.delete(cb);
  }

  async mtu(): Promise<number> {
    return 512;
  }

  async hasService(serviceUuid: string): Promise<boolean> {
    if (!this.server) return false;
    try {
      await this.server.getPrimaryService(serviceUuid);
      return true;
    } catch {
      return false;
    }
  }
}

export interface BluetoothSupportIssue {
  kind: 'insecure-context' | 'chromium-disabled' | 'unsupported-browser';
  title: string;
  message: string;
}

export function getBluetoothSupportIssue(): BluetoothSupportIssue {
  if (typeof window !== 'undefined' && !window.isSecureContext) {
    return {
      kind: 'insecure-context',
      title: 'Secure connection required',
      message: 'Web Bluetooth only works over HTTPS or localhost.',
    };
  }

  const ua = typeof navigator !== 'undefined' ? navigator.userAgent : '';
  const nav =
    typeof navigator !== 'undefined'
      ? (navigator as Navigator & {
          brave?: unknown;
          userAgentData?: { brands?: Array<{ brand: string }> };
        })
      : null;
  const brands = nav?.userAgentData?.brands?.map((b) => b.brand.toLowerCase()) ?? [];
  const isBrave =
    Boolean(nav?.brave) ||
    brands.some((b) => b.includes('brave')) ||
    /\bbrave\b/i.test(ua);
  const isFirefox = /\bfirefox\b|\bfxios\b/i.test(ua);
  const isChromium =
    !isFirefox &&
    (isBrave ||
      brands.some((b) =>
        b.includes('chromium') ||
        b.includes('google chrome') ||
        b.includes('microsoft edge') ||
        b.includes('opera') ||
        b.includes('vivaldi'),
      ) ||
      /\b(chrome|chromium|crios|edg|opr|opera|vivaldi)\b/i.test(ua));

  if (isBrave) {
    return {
      kind: 'chromium-disabled',
      title: 'Web Bluetooth is turned off',
      message:
        'Brave disables Web Bluetooth by default. Enable it at brave://flags/#enable-web-bluetooth, then reload.',
    };
  }

  if (isChromium) {
    return {
      kind: 'chromium-disabled',
      title: 'Web Bluetooth is turned off',
      message:
        'Your Chromium browser supports Web Bluetooth, but it appears disabled. Enable Web Bluetooth in browser settings or chrome://flags/#enable-web-bluetooth, then reload.',
    };
  }

  return {
    kind: 'unsupported-browser',
    title: "Browser doesn't support Web Bluetooth",
    message:
      "Firefox and Safari don't support Web Bluetooth. Open Pipo in Chrome, Edge, or Brave (with Web Bluetooth enabled), or use the Android app.",
  };
}

class UnsupportedBleTransport implements BleTransport {
  readonly isMock = false;

  private get message(): string {
    return getBluetoothSupportIssue().message;
  }

  async checkAvailability(): Promise<BleAvailability> {
    return {
      ok: false,
      adapterState: 'Unknown',
      permissionsGranted: true,
      reason: 'unsupported',
      message: this.message,
    };
  }

  async requestPermissions(): Promise<boolean> {
    return false;
  }

  async enableBluetooth(): Promise<void> {}

  async scan(): Promise<void> {
    throw new Error(this.message);
  }

  async stopScan(): Promise<void> {}

  async connect(): Promise<void> {
    throw new Error(this.message);
  }

  async disconnect(): Promise<void> {}

  async write(): Promise<void> {
    throw new Error(this.message);
  }

  async subscribe(): Promise<void> {
    throw new Error(this.message);
  }

  async unsubscribe(): Promise<void> {}

  onDisconnect(): () => void {
    return () => {};
  }

  async mtu(): Promise<number> {
    return 23;
  }

  async hasService(): Promise<boolean> {
    return false;
  }
}

let transportInstance: BleTransport | null = null;
let usingWebBt = false;
let unsupportedBt = false;

export function isWebBluetoothTransport(): boolean {
  getBleTransport();
  return usingWebBt;
}

export function isBluetoothUnsupported(): boolean {
  getBleTransport();
  return unsupportedBt;
}

export function getBleTransport(): BleTransport {
  if (transportInstance) return transportInstance;
  const forceMock =
    typeof window !== 'undefined' && new URLSearchParams(window.location.search).get('mock') === '1';
  if (forceMock) {
    usingWebBt = false;
    unsupportedBt = false;
    transportInstance = new MockBleTransport();
  } else if (isTauriRuntime()) {
    usingWebBt = false;
    unsupportedBt = false;
    transportInstance = new BlecTransport();
  } else if (typeof navigator !== 'undefined' && 'bluetooth' in navigator) {
    usingWebBt = true;
    unsupportedBt = false;
    transportInstance = new WebBleTransport();
  } else {
    usingWebBt = false;
    unsupportedBt = true;
    transportInstance = new UnsupportedBleTransport();
  }
  return transportInstance;
}
