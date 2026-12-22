import { useState } from '@lynx-js/react';
import { AlertCircle, CheckCircle2, Download, FileUp } from 'lucide-static';

import { fromBase64 } from '../lib/bytes';
import { logActivity, pipoStore, sendOTA } from '../lib/device';
import { pickFile } from '../lib/native';
import { useStore } from '../lib/store';
import { showToast } from '../lib/toast';
import {
  checkForUpdates,
  displayVersion,
  firmwareUpdateAvailable,
  installFirmwareUpdate,
  updateStore,
} from '../lib/updates';
import { useTheme } from '../theme';
import { Banner, Card, OfflineNotice, PillButton, Sheet } from './ui/kit';
import { Icon } from './ui/Icon';

export function OtaSheet({ open, onClose }: { open: boolean; onClose: () => void }) {
  const s = useStore(pipoStore);
  const u = useStore(updateStore);
  const { pal } = useTheme();
  const [name, setName] = useState('');
  const [bytes, setBytes] = useState<Uint8Array | null>(null);
  const [progress, setProgress] = useState(0);
  const [status, setStatus] = useState('');
  const [done, setDone] = useState(false);
  const [failed, setFailed] = useState(false);

  const choose = async () => {
    if (s.otaRunning || updateStore.state.downloading) return;
    try {
      const file = await pickFile('.bin,application/octet-stream');
      if (!file) return;
      const data = fromBase64(file.data);
      setBytes(data);
      setName(file.name || 'firmware.bin');
      setProgress(0);
      setStatus(`Ready: ${file.name} (${(data.byteLength / 1024).toFixed(1)} KB)`);
      setDone(false);
      setFailed(false);
    } catch (err) {
      setStatus(err instanceof Error ? err.message : 'Could not read firmware file');
      setFailed(true);
    }
  };

  const start = async () => {
    if (!bytes || s.otaRunning) return;
    setDone(false);
    setFailed(false);
    setProgress(0);
    setStatus('Starting update…');
    const buf = bytes.buffer.slice(bytes.byteOffset, bytes.byteOffset + bytes.byteLength) as ArrayBuffer;
    const ok = await sendOTA(buf, (pct, msg) => {
      setProgress(pct);
      setStatus(msg);
    });
    setDone(ok);
    setFailed(!ok);
    if (ok) {
      logActivity('Firmware updated', 'device');
      showToast('Firmware updated');
    }
  };

  const installLatest = async () => {
    if (s.otaRunning || u.downloading) return;
    setDone(false);
    setFailed(false);
    setProgress(0);
    setName('');
    setBytes(null);
    const ok = await installFirmwareUpdate((pct, msg) => {
      setProgress(pct);
      setStatus(msg);
    });
    setDone(ok);
    setFailed(!ok);
    if (ok) showToast('Firmware updated');
  };

  const busy = s.otaRunning || u.downloading;
  const fwNewer = firmwareUpdateAvailable();
  const running = s.firmwareVersion ? displayVersion(s.firmwareVersion) : 'an older version';
  const latestLine = u.checking
    ? 'Checking for the latest release…'
    : !u.firmware
      ? u.error
        ? "Couldn't reach GitHub"
        : `Pipo runs ${running}`
      : fwNewer
      ? `${u.firmware.version} is out · Pipo runs ${running}`
      : `Pipo is up to date · ${running}`;

  const showBar = busy || done || failed;

  return (
    <Sheet
      open={open}
      // Closing mid-update would hide the progress the user has to wait for.
      onClose={() => !s.otaRunning && !u.downloading && onClose()}
      title="Firmware update"
      description="Flash a new build over Bluetooth. Keep the app open until Pipo reboots."
    >
      <OfflineNotice show={!s.connected} />
      <Card>
        <view className="row" style={{ alignItems: 'center' }}>
          <view className="srow-icon tone-mint">
            <Icon svg={Download} size={18} color={pal.mint} />
          </view>
          <view className="col grow" style={{ marginLeft: '12px' }}>
            <text className="t-body bold ink">Latest firmware</text>
            <text className="t-small muted">{latestLine}</text>
          </view>
          {!fwNewer ? (
            <PillButton
              label={u.checking ? 'Checking…' : u.error ? 'Retry' : 'Check'}
              variant="subtle"
              size="sm"
              disabled={u.checking}
              onTap={() => void checkForUpdates()}
            />
          ) : null}
        </view>
        {fwNewer && u.firmware ? (
          <view style={{ marginTop: '14px' }}>
            <PillButton
              label={
                u.downloading ? 'Downloading…' : s.otaRunning ? 'Pipo is updating…' : `Install ${u.firmware.version}`
              }
              full
              disabled={!s.connected || !s.otaAvailable || busy}
              onTap={() => void installLatest()}
            />
          </view>
        ) : null}
      </Card>

      <text className="t-label muted" style={{ margin: '18px 4px 10px 4px' }}>
        Or flash a file
      </text>
      <view
        className={`card pressable ${!s.connected || busy ? 'disabled' : ''}`}
        bindtap={() => s.connected && void choose()}
      >
        <view className="row" style={{ alignItems: 'center' }}>
          <view className="srow-icon tone-sky">
            <Icon svg={FileUp} size={18} color={pal.sky} />
          </view>
          <view className="col grow" style={{ marginLeft: '12px' }}>
            <text className="t-body bold ink" text-maxline="1">
              {name || 'Choose firmware (.bin)'}
            </text>
            <text className="t-small muted">The -ota.bin from a release, or build/pipo_idf.bin</text>
          </view>
        </view>
      </view>

      {showBar || status ? (
        <view style={{ marginTop: '12px' }}>
          <Card>
            {showBar ? (
              <view className="progress" style={{ marginBottom: '12px' }}>
                <view
                  className={`progress-fill ${done ? 'bg-mint-strong' : failed ? 'bg-err' : 'bg-sky'}`}
                  style={{ width: `${progress}%` }}
                />
              </view>
            ) : null}
            <view className="row between" style={{ alignItems: 'center' }}>
              <view className="row grow" style={{ alignItems: 'center' }}>
                {done || failed ? (
                  <view style={{ marginRight: '8px' }}>
                    <Icon svg={done ? CheckCircle2 : AlertCircle} size={16} color={done ? pal.mintStrong : pal.err} />
                  </view>
                ) : null}
                <text className="t-small ink">{status}</text>
              </view>
              {busy || done ? <text className="t-small bold muted">{`${progress}%`}</text> : null}
            </view>
          </Card>
        </view>
      ) : null}

      <view style={{ marginTop: '16px' }}>
        <PillButton
          label={s.otaRunning ? 'Pipo is updating…' : done && bytes ? 'Firmware updated' : 'Flash this file'}
          full
          disabled={!bytes || !s.connected || !s.otaAvailable || busy}
          onTap={() => void start()}
        />
      </view>
      {s.connected && !s.otaAvailable ? (
        <view style={{ marginTop: '12px' }}>
          <Banner tone="error" message="OTA service is unavailable on this firmware." />
        </view>
      ) : null}
    </Sheet>
  );
}
