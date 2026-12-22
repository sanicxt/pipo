// Update checks against the GitHub releases that CI publishes on every push to
// main: the app (APK on Android, a reload on the web) and Pipo's firmware.
//
// Firmware binaries: Android downloads the release's -ota.bin directly. Release
// downloads send no CORS headers, so the web app instead uses the copy CI puts
// on GitHub Pages next to the site (firmware/firmware.json + the .bin).

import { fromBase64 } from './bytes';
import { bleState, getHostInfo, logActivity, sendOTA } from './device';
import { httpGet, openUrl, reloadApp, storageGet, storageSet } from './native';
import { createReactiveStore } from './store';
import { showToast } from './toast';

const REPO = 'sanicxt/pipo';
const LATEST_RELEASE_API = `https://api.github.com/repos/${REPO}/releases/latest`;
const PAGES_FIRMWARE = './firmware/firmware.json';
const CHECK_KEY = 'pipo-update-check';
const ANNOUNCE_EVERY_MS = 6 * 60 * 60 * 1000;

export interface FirmwareSource {
  version: string;
  url: string;
}

export const updateStore = createReactiveStore({
  checking: false,
  checkedAt: 0,
  error: '',
  /** Latest release version, '' until a check succeeds. */
  latest: '',
  releaseUrl: '',
  apkUrl: '',
  firmware: null as FirmwareSource | null,
  /** Downloading the firmware for an in-app update. */
  downloading: false,
});
const st = updateStore.state;

/** Leading x.y.z of '0.1.3', 'v0.1.3' or a git-describe build like 'v0.1.2-3-gabc-dirty'. */
export function parseVersion(v: string): [number, number, number] | null {
  const m = /^v?(\d+)\.(\d+)\.(\d+)/.exec(v.trim());
  return m ? [Number(m[1]), Number(m[2]), Number(m[3])] : null;
}

/** A git-describe or dirty build rather than a release. */
export function isDevBuild(v: string): boolean {
  return /^v?\d+\.\d+\.\d+-/.test(v.trim());
}

export function compareVersions(a: string, b: string): number {
  const pa = parseVersion(a);
  const pb = parseVersion(b);
  if (!pa || !pb) return 0;
  for (let i = 0; i < 3; i++) if (pa[i] !== pb[i]) return pa[i] - pb[i];
  return 0;
}

export function displayVersion(v: string): string {
  const p = parseVersion(v);
  if (!p) return v;
  return `${p.join('.')}${isDevBuild(v) ? ' (dev)' : ''}`;
}

const isWeb = () => getHostInfo()?.platform === 'web';

export function appUpdateAvailable(): boolean {
  return !!st.latest && compareVersions(st.latest, __APP_VERSION__) > 0;
}

/**
 * Newer firmware than Pipo runs. Firmware from before version reporting
 * (firmwareVersion '') counts as outdated.
 */
export function firmwareUpdateAvailable(): boolean {
  if (!st.firmware || !bleState.connected) return false;
  const current = bleState.firmwareVersion;
  return !current || compareVersions(st.firmware.version, current) > 0;
}

async function fetchJson<T>(url: string): Promise<T> {
  const res = await httpGet(url);
  if (res.status !== 200) throw new Error(`HTTP ${res.status}`);
  return JSON.parse(res.data) as T;
}

interface Release {
  tag_name: string;
  html_url: string;
  assets: { name: string; browser_download_url: string }[];
}

/**
 * quiet: no "up to date" or error toasts; announce: still toast when a new
 * app version is out.
 */
export async function checkForUpdates({
  quiet = false,
  announce = !quiet,
}: { quiet?: boolean; announce?: boolean } = {}): Promise<void> {
  if (st.checking) return;
  st.checking = true;
  st.error = '';
  try {
    const rel = await fetchJson<Release>(LATEST_RELEASE_API);
    const asset = (suffix: string) => rel.assets.find((a) => a.name.endsWith(suffix))?.browser_download_url ?? '';
    st.latest = rel.tag_name.replace(/^v/, '');
    st.releaseUrl = rel.html_url;
    st.apkUrl = asset('-android-aarch64.apk');

    if (isWeb()) {
      // Absent on dev servers and before the first deploy that ships it.
      try {
        const fw = await fetchJson<{ version: string; file: string }>(PAGES_FIRMWARE);
        st.firmware = { version: fw.version, url: `./firmware/${fw.file}` };
      } catch {
        st.firmware = null;
      }
    } else {
      const ota = asset('-esp32c3-ota.bin');
      st.firmware = ota ? { version: st.latest, url: ota } : null;
    }

    st.checkedAt = Date.now();
    if (appUpdateAvailable() && announce) {
      showToast(`Pipo app ${st.latest} is available`, 'info', 4000);
      await storageSet(CHECK_KEY, st.checkedAt);
    } else if (!quiet) {
      showToast('You have the latest app', 'info');
    }
  } catch (e) {
    st.error = e instanceof Error ? e.message : 'Could not check for updates';
    if (!quiet) showToast("Couldn't check for updates", 'error');
  } finally {
    st.checking = false;
  }
}

/** On launch: fill in the latest versions; mention a new app at most every few hours. */
export async function autoCheckForUpdates(): Promise<void> {
  const lastAnnounced = await storageGet<number>(CHECK_KEY, 0);
  await checkForUpdates({ quiet: true, announce: Date.now() - lastAnnounced > ANNOUNCE_EVERY_MS });
}

export function installAppUpdate() {
  if (isWeb()) reloadApp();
  else if (st.apkUrl) openUrl(st.apkUrl);
  else if (st.releaseUrl) openUrl(st.releaseUrl);
}

/** Download the latest firmware and flash it over Bluetooth. */
export async function installFirmwareUpdate(onProgress: (percent: number, status: string) => void): Promise<boolean> {
  const fw = st.firmware;
  if (!fw) return false;
  st.downloading = true;
  onProgress(0, `Downloading firmware ${fw.version}…`);
  let bytes: Uint8Array;
  try {
    const res = await httpGet(fw.url, true);
    if (res.status !== 200) throw new Error(`HTTP ${res.status}`);
    bytes = fromBase64(res.data);
    if (bytes.byteLength < 64 * 1024) throw new Error('Download looks incomplete');
  } catch (e) {
    onProgress(0, `Download failed: ${e instanceof Error ? e.message : 'network error'}`);
    return false;
  } finally {
    st.downloading = false;
  }
  const buf = bytes.buffer.slice(bytes.byteOffset, bytes.byteOffset + bytes.byteLength) as ArrayBuffer;
  const ok = await sendOTA(buf, onProgress);
  if (ok) logActivity(`Firmware ${fw.version} installed`, 'device');
  return ok;
}
