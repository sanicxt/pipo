// PipoBle on Web Bluetooth. Mirrors the Android module: same methods, same
// result envelopes, notifications and disconnects reported through emit().

type Envelope = { ok: true; value: unknown } | { ok: false; error: string };

const SERVICE_UUID = '4fafc201-1fb5-459e-8fcc-c5c9c331914b';
const OTA_SERVICE_UUID = 'd6f1d96d-594c-4c53-b1c6-244a1dfde6d8';

// Minimal Web Bluetooth typings; lib.dom doesn't ship them.
interface Char extends EventTarget {
  value?: DataView;
  writeValueWithResponse?(v: BufferSource): Promise<void>;
  writeValueWithoutResponse?(v: BufferSource): Promise<void>;
  writeValue(v: BufferSource): Promise<void>;
  startNotifications(): Promise<Char>;
  stopNotifications(): Promise<Char>;
}
interface Server {
  connected: boolean;
  // Chrome 160+: ATT MTU - 3 for the current link.
  maxWriteWithoutResponseSize?: number;
  getPrimaryService(uuid: string): Promise<{ getCharacteristic(uuid: string): Promise<Char> }>;
}
interface Device extends EventTarget {
  id: string;
  name?: string;
  gatt?: { connected: boolean; connect(): Promise<Server>; disconnect(): void };
}
interface Bluetooth {
  requestDevice(o: unknown): Promise<Device>;
  getDevices?(): Promise<Device[]>;
}

function b64ToBytes(s: string): Uint8Array<ArrayBuffer> {
  const bin = atob(s);
  const out = new Uint8Array(bin.length);
  for (let i = 0; i < bin.length; i++) out[i] = bin.charCodeAt(i);
  return out;
}

function bytesToB64(b: Uint8Array): string {
  let bin = '';
  for (let i = 0; i < b.length; i++) bin += String.fromCharCode(b[i]);
  return btoa(bin);
}

/** Why Web Bluetooth can't be used here, or '' when it can. */
function supportIssue(): string {
  if (!window.isSecureContext) return 'Web Bluetooth only works over HTTPS or localhost.';
  if ('bluetooth' in navigator) return '';
  const nav = navigator as Navigator & { brave?: unknown; userAgentData?: { brands?: { brand: string }[] } };
  const ua = navigator.userAgent;
  const brands = nav.userAgentData?.brands?.map((b) => b.brand.toLowerCase()) ?? [];
  const isBrave = Boolean(nav.brave) || brands.some((b) => b.includes('brave'));
  if (/\b(iphone|ipad|crios|fxios)\b/i.test(ua)) {
    return "Browsers on iPhone and iPad don't support Web Bluetooth. Use a computer or an Android phone.";
  }
  const isFirefox = /\bfirefox\b|\bfxios\b/i.test(ua);
  const isChromium =
    !isFirefox &&
    (isBrave ||
      brands.some((b) => /chromium|google chrome|microsoft edge|opera|vivaldi/.test(b)) ||
      /\b(chrome|chromium|crios|edg|opr|opera|vivaldi)\b/i.test(ua));
  if (isBrave) {
    return 'Brave turns Web Bluetooth off by default. Enable it at brave://flags/#enable-web-bluetooth, then reload.';
  }
  if (isChromium) {
    return 'Web Bluetooth looks turned off. Enable it in chrome://flags/#enable-web-bluetooth, then reload.';
  }
  return "This browser doesn't support Web Bluetooth. Open Pipo in Chrome, Edge or Brave, or use the Android app.";
}

export function createWebBle(emit: (payload: unknown) => void) {
  const bt = (navigator as Navigator & { bluetooth?: Bluetooth }).bluetooth;
  let device: Device | null = null;
  let server: Server | null = null;
  const chars = new Map<string, Char>();
  const handlers = new Map<string, (ev: Event) => void>();
  let writes = 0;

  const key = (s: string, c: string) => `${s.toLowerCase()}:${c.toLowerCase()}`;

  const onGattDisconnected = () => {
    server = null;
    chars.clear();
    handlers.clear();
    emit({ type: 'disconnect' });
  };

  async function getChar(service: string, char: string): Promise<Char> {
    const k = key(service, char);
    const hit = chars.get(k);
    if (hit) return hit;
    if (!server) throw new Error('Not connected');
    const ch = await (await server.getPrimaryService(service)).getCharacteristic(char);
    chars.set(k, ch);
    return ch;
  }

  const ok = (value: unknown = null): Envelope => ({ ok: true, value });

  async function call(name: string, a: unknown[]): Promise<Envelope> {
    switch (name) {
      case 'check':
        return ok({ adapterState: bt ? 'On' : 'Unknown', permissionsGranted: Boolean(bt) });
      case 'enable':
        return ok();
      case 'startScan': {
        if (!bt) throw new Error(supportIssue() || 'Web Bluetooth is unavailable');
        // The chooser is the scan: it resolves with the one device the user picked.
        const dev = await bt.requestDevice({
          filters: [{ services: [SERVICE_UUID] }],
          optionalServices: [SERVICE_UUID, OTA_SERVICE_UUID],
        });
        device = dev;
        emit({
          type: 'scan',
          devices: [{ address: dev.id || 'web-ble', name: dev.name || 'Pipo', rssi: -55, services: [SERVICE_UUID] }],
        });
        return ok();
      }
      case 'stopScan':
        return ok();
      case 'connect': {
        if (!bt) throw new Error('Web Bluetooth is unavailable');
        const addr = String(a[0] ?? '');
        if ((!device || (addr && device.id !== addr)) && bt.getDevices) {
          const match = (await bt.getDevices()).find((d) => d.id === addr);
          if (match) device = match;
        }
        if (!device?.gatt) throw new Error('Choose Pipo from the browser Bluetooth picker first.');
        device.removeEventListener('gattserverdisconnected', onGattDisconnected);
        device.addEventListener('gattserverdisconnected', onGattDisconnected);
        server = await device.gatt.connect();
        return ok();
      }
      case 'disconnect':
        if (device) {
          device.removeEventListener('gattserverdisconnected', onGattDisconnected);
          if (device.gatt?.connected) device.gatt.disconnect();
        }
        server = null;
        chars.clear();
        handlers.clear();
        return ok();
      case 'write': {
        const [service, char, data, withResponse] = a as [string, string, string, boolean];
        const ch = await getChar(service, char);
        const bytes = b64ToBytes(data);
        writes++;
        try {
          if (withResponse && ch.writeValueWithResponse) await ch.writeValueWithResponse(bytes);
          else if (ch.writeValueWithoutResponse) await ch.writeValueWithoutResponse(bytes);
          else await ch.writeValue(bytes);
        } finally {
          writes--;
        }
        return ok();
      }
      case 'subscribe': {
        const [service, char] = a as [string, string];
        const ch = await getChar(service, char);
        const k = key(service, char);
        const prev = handlers.get(k);
        if (prev) ch.removeEventListener('characteristicvaluechanged', prev);
        const handler = (ev: Event) => {
          const dv = (ev.target as Char).value;
          if (!dv) return;
          emit({
            type: 'notify',
            service: service.toLowerCase(),
            char: char.toLowerCase(),
            data: bytesToB64(new Uint8Array(dv.buffer, dv.byteOffset, dv.byteLength)),
          });
        };
        handlers.set(k, handler);
        ch.addEventListener('characteristicvaluechanged', handler);
        await ch.startNotifications();
        return ok();
      }
      case 'unsubscribe': {
        const [service, char] = a as [string, string];
        const k = key(service, char);
        const ch = chars.get(k);
        const h = handlers.get(k);
        if (ch && h) ch.removeEventListener('characteristicvaluechanged', h);
        handlers.delete(k);
        try {
          await ch?.stopNotifications();
        } catch {
          // already disconnected
        }
        return ok();
      }
      case 'mtu': {
        // Chrome negotiates the MTU itself; only Chrome 160+ reports it. A
        // write without response longer than MTU - 3 fails or is cut short
        // depending on the OS, so until it's known assume 185 (CoreBluetooth's
        // long-standing floor; Chrome asks for more everywhere). Pipo rejects
        // a cut packet, so a wrong guess fails the update instead of
        // corrupting it.
        const max = server?.maxWriteWithoutResponseSize;
        return ok(typeof max === 'number' && max > 20 ? max + 3 : 185);
      }
      case 'hasService':
        if (!server) return ok(false);
        try {
          await server.getPrimaryService(String(a[0]));
          return ok(true);
        } catch {
          return ok(false);
        }
      default:
        return { ok: false, error: `PipoBle.${name} is not available on the web` };
    }
  }

  return {
    call,
    issue: supportIssue,
    /** A write is in flight (OTA in progress): warn before leaving the page. */
    busy: () => writes > 0,
  };
}
