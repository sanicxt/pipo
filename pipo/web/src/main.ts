// Web host for the Pipo Lynx app. The app's JS runs in a worker, where Web
// Bluetooth doesn't exist, so the PipoBle and PipoHost modules declared in
// src/native.d.ts are implemented here on the page and reached through
// <lynx-view>'s onNativeModulesCall.
import '@fontsource/m-plus-rounded-1c/400.css';
import '@fontsource/m-plus-rounded-1c/700.css';
import '@fontsource/m-plus-rounded-1c/800.css';
import '@lynx-js/web-core/client';
import type { LynxViewElement } from '@lynx-js/web-core/client';

import { createWebBle } from './web-ble';

// navigator.vibrate patterns for the app's haptic styles (Android browsers only).
const VIBRATION: Record<string, number | number[]> = {
  selection: 6,
  light: 10,
  medium: 18,
  heavy: 30,
  pop: [8, 30, 18],
  success: [10, 60, 18],
  error: [30, 80, 30],
  wobble: [12, 40, 12, 40, 12],
};

type Envelope = { ok: true; value: unknown } | { ok: false; error: string };

const params = new URLSearchParams(location.search);
const mock = params.get('mock') === '1';
const darkQuery = matchMedia('(prefers-color-scheme: dark)');

const view = document.createElement('lynx-view') as LynxViewElement;

function emit(name: string, payload: unknown) {
  view.sendGlobalEvent(name, [JSON.stringify(payload)]);
}

const ble = createWebBle((payload) => emit('pipo:ble', payload));

// Each module forwards every method to onNativeModulesCall below; a trailing
// function argument is the app's callback and gets the result envelope.
const forwardingModule = URL.createObjectURL(
  new Blob(
    [
      `export default function (_modules, call) {
        return new Proxy({}, {
          get(_t, name) {
            if (typeof name !== 'string' || name === 'then') return undefined;
            return (...args) => {
              const cb = typeof args[args.length - 1] === 'function' ? args.pop() : null;
              call(name, args).then((r) => cb && cb(r), (e) => cb && cb({ ok: false, error: String(e && e.message || e) }));
            };
          },
        });
      }`,
    ],
    { type: 'text/javascript' },
  ),
);

const ok = (value: unknown = null): Envelope => ({ ok: true, value });
const fail = (e: unknown): Envelope => ({ ok: false, error: e instanceof Error ? e.message : String(e) });

let wakeLock: WakeLockSentinel | null = null;

async function host(name: string, args: unknown[]): Promise<Envelope> {
  switch (name) {
    case 'info':
      return ok({
        platform: 'web',
        dark: darkQuery.matches,
        mock,
        notifications: false,
        bluetoothIssue: mock ? '' : ble.issue(),
        viewportWidth: innerWidth,
      });
    case 'storageGet':
      return ok(localStorage.getItem(String(args[0])));
    case 'storageSet':
      try {
        localStorage.setItem(String(args[0]), String(args[1]));
      } catch {
        // quota or private mode: settings just won't persist
      }
      return ok();
    case 'keepScreenOn':
      try {
        if (args[0] && 'wakeLock' in navigator) wakeLock = await navigator.wakeLock.request('screen');
        else if (!args[0] && wakeLock) {
          await wakeLock.release();
          wakeLock = null;
        }
      } catch {
        // wake lock is best effort
      }
      return ok();
    case 'haptic':
      navigator.vibrate?.(VIBRATION[String(args[0])] ?? 10);
      return ok();
    case 'setSystemBarTheme':
      document.documentElement.style.background = args[0] ? '#170E11' : '#F1E8D9';
      document.body.style.background = args[0] ? '#170E11' : '#F1E8D9';
      return ok();
    case 'notificationAccess':
      return ok(false);
    case 'openNotificationSettings':
      return ok();
    case 'pickFile':
      return ok(await pickFile(String(args[0] ?? '')));
    case 'openUrl': {
      const url = String(args[0]);
      if (url.startsWith('?')) location.search = url;
      else window.open(url, '_blank', 'noopener');
      return ok();
    }
    case 'httpGet': {
      const res = await fetch(String(args[0]), { cache: 'no-cache' });
      const data = args[1]
        ? bytesToBase64(new Uint8Array(await res.arrayBuffer()))
        : await res.text();
      return ok({ status: res.status, data });
    }
    case 'reload':
      location.reload();
      return ok();
    default:
      return fail(`PipoHost.${name} is not available on the web`);
  }
}

function bytesToBase64(bytes: Uint8Array): string {
  let bin = '';
  for (let i = 0; i < bytes.length; i += 0x8000) {
    bin += String.fromCharCode(...bytes.subarray(i, i + 0x8000));
  }
  return btoa(bin);
}

function pickFile(accept: string): Promise<{ name: string; data: string } | null> {
  return new Promise((resolve) => {
    const input = document.createElement('input');
    input.type = 'file';
    if (accept) input.accept = accept;
    input.addEventListener('cancel', () => resolve(null));
    input.addEventListener('change', async () => {
      const file = input.files?.[0];
      if (!file) return resolve(null);
      resolve({ name: file.name, data: bytesToBase64(new Uint8Array(await file.arrayBuffer())) });
    });
    input.click();
  });
}

view.nativeModulesMap = { PipoBle: forwardingModule, PipoHost: forwardingModule };
view.onNativeModulesCall = async (name: string, data: unknown, moduleName: string) => {
  const args = Array.isArray(data) ? data : [];
  try {
    if (moduleName === 'PipoBle') return await ble.call(name, args);
    if (moduleName === 'PipoHost') return await host(name, args);
    return fail(`Unknown module ${moduleName}`);
  } catch (e) {
    return fail(e);
  }
};

darkQuery.addEventListener('change', (e) => emit('pipo:theme', { dark: e.matches }));
document.addEventListener('visibilitychange', () => {
  if (!document.hidden) emit('pipo:resume', {});
});
window.addEventListener('beforeunload', (e) => {
  if (ble.busy()) e.preventDefault();
});

// Lynx CSS has no touch-action. Without it a mobile browser can take a sheet
// drag as a page pan and cancel the touch halfway, so the sheet snaps back.
view.injectStyleRules = ['.sheet-grab { touch-action: none; }'];

// The app picks its phone or two-column layout from the viewport width.
view.globalProps = { viewportWidth: innerWidth };
let resizeFrame = 0;
window.addEventListener('resize', () => {
  cancelAnimationFrame(resizeFrame);
  resizeFrame = requestAnimationFrame(() => emit('pipo:viewport', { width: innerWidth }));
});

view.setAttribute('url', './main.web.bundle');
document.body.appendChild(view);

// Lynx lays out its default "linear" display with CSS style container
// queries. Where it treats them as missing (Firefox, and any browser without
// -webkit-box-reflect) a script tags each element from getComputedStyle when
// it is connected instead. In Firefox and WebKit that runs before the app's
// styles reach the element, and it only looks again when the class or style
// changes, so every class-styled flex row stayed a column. Toggle a class on
// each new element once styles apply, so the fallback reads them again.
const hasStyleQueries =
  CSS.supports('-webkit-box-reflect: above') &&
  CSS.supports('transition-behavior:allow-discrete') &&
  CSS.supports('content-visibility: auto');
if (!hasStyleQueries) recheckLinearFallback(view);

function recheckLinearFallback(host: HTMLElement) {
  const root = host.shadowRoot;
  if (!root) return;
  const pending = new Set<Element>();
  let frame = 0;
  const flush = () => {
    frame = 0;
    for (const el of pending) {
      if (!el.isConnected) continue;
      el.classList.add('lynx-fallback-recheck');
      el.classList.remove('lynx-fallback-recheck');
    }
    pending.clear();
  };
  const queue = (node: Node) => {
    if (!(node instanceof Element)) return;
    pending.add(node);
    for (const child of node.querySelectorAll('*')) pending.add(child);
    if (!frame) frame = requestAnimationFrame(flush);
  };
  new MutationObserver((records) => {
    for (const record of records) record.addedNodes.forEach(queue);
  }).observe(root, { childList: true, subtree: true });
  queue(root.firstElementChild ?? host);
}

// Installable and usable offline (sw.js). Skipped for ?mock=1 and on the dev server.
if ('serviceWorker' in navigator && !mock && import.meta.env.PROD) {
  window.addEventListener('load', () => {
    void navigator.serviceWorker.register('./sw.js').catch(() => {});
  });
}
