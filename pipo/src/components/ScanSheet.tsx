import { useEffect, useState } from '@lynx-js/react';
import { Bluetooth, BluetoothOff, ChevronRight, ShieldAlert } from 'lucide-static';

import {
  bleState,
  connectToDevice,
  enableBluetoothAdapter,
  getHostInfo,
  pipoStore,
  requestBlePermissions,
  startScanning,
  stopScanning,
  usesDeviceChooser,
} from '../lib/device';
import { openUrl } from '../lib/native';
import { useStore } from '../lib/store';
import { showToast } from '../lib/toast';
import { useTheme } from '../theme';
import { PipoBot } from './PipoBot';
import { Banner, Divider, PillButton, Section, SettingsGroup, Sheet } from './ui/kit';
import { Icon } from './ui/Icon';

function signal(rssi: number): { bars: number; label: string } {
  if (rssi >= -60) return { bars: 3, label: 'Close' };
  if (rssi >= -75) return { bars: 2, label: 'Near' };
  return { bars: 1, label: 'Far' };
}

function Prompt({
  expression,
  title,
  message,
  action,
  onAction,
  disabled,
  icon,
}: {
  expression?: string;
  title: string;
  message: string;
  action: string;
  onAction: () => void;
  disabled?: boolean;
  icon?: string;
}) {
  return (
    <view className="card butter-card" style={{ alignItems: 'center' }}>
      {expression ? <PipoBot variant="head" expression={expression} size={84} /> : null}
      {icon ? <Icon svg={icon} size={22} color="#2B171B" /> : null}
      <text className="t-body bold t-center" style={{ color: '#2B171B', marginTop: '10px' }}>
        {title}
      </text>
      <text className="t-small t-center" style={{ color: 'rgba(43,23,27,0.75)', marginTop: '4px' }}>
        {message}
      </text>
      <view style={{ marginTop: '14px', width: '100%' }}>
        <PillButton label={action} variant="light" full disabled={disabled} onTap={onAction} />
      </view>
    </view>
  );
}

export function ScanSheet({ open, onClose }: { open: boolean; onClose: () => void }) {
  const s = useStore(pipoStore);
  const { pal } = useTheme();
  const [scanned, setScanned] = useState(false);
  const chooser = usesDeviceChooser();
  const issue = getHostInfo()?.bluetoothIssue ?? '';

  useEffect(() => {
    if (open) {
      if (!chooser && !issue) {
        setScanned(true);
        void startScanning(8000);
      }
    } else {
      void stopScanning();
    }
  }, [open]);

  const connect = async (address: string, name: string) => {
    if (await connectToDevice(address, name)) {
      onClose();
      showToast(`Connected to ${name}`);
    }
  };

  const pickInBrowser = async () => {
    setScanned(true);
    await startScanning(8000);
    if (bleState.scanResults.length > 0 && !bleState.connecting) {
      const dev = bleState.scanResults[0];
      await connect(dev.address, dev.name);
    }
  };

  let body;
  if (issue) {
    body = (
      <Prompt
        expression="confused"
        title="Bluetooth isn't available here"
        message={issue}
        action="Preview demo mode"
        onAction={() => openUrl('?mock=1')}
      />
    );
  } else if (s.permissionDenied) {
    body = (
      <Prompt
        icon={ShieldAlert}
        title="Bluetooth permission needed"
        message="Allow nearby Bluetooth access so we can find Pipo."
        action="Allow Bluetooth"
        onAction={async () => {
          if (await requestBlePermissions()) await startScanning(8000);
        }}
      />
    );
  } else if (s.adapterState === 'Off') {
    body = (
      <Prompt
        icon={BluetoothOff}
        title="Bluetooth is off"
        message="Turn it on to find Pipo."
        action="Turn on Bluetooth"
        onAction={async () => {
          await enableBluetoothAdapter();
          if (bleState.adapterState === 'On') await startScanning(8000);
        }}
      />
    );
  } else if (chooser) {
    body = (
      <Prompt
        expression="happy"
        title="Connect over Web Bluetooth"
        message="Your browser will ask you to pick your Pipo from a device list."
        action={s.connecting ? 'Connecting…' : 'Choose Pipo'}
        disabled={s.scanning || s.connecting}
        onAction={() => void pickInBrowser()}
      />
    );
  } else {
    body = (
      <view className="col">
        <view className="row between" style={{ minHeight: '40px' }}>
          <view className="row">
            <Icon svg={Bluetooth} size={16} color={pal.ink} />
            <text className="t-small muted" style={{ marginLeft: '8px' }}>
              {s.scanning ? 'Scanning nearby…' : `${s.scanResults.length} found`}
            </text>
          </view>
          {!s.scanning ? (
            <PillButton
              label="Rescan"
              variant="secondary"
              size="sm"
              disabled={s.connecting}
              onTap={() => void startScanning(8000)}
            />
          ) : null}
        </view>

        {s.scanResults.length > 0 ? (
          <Section title="Nearby">
            <SettingsGroup>
              {s.scanResults.map((d, i) => {
                const sig = signal(d.rssi);
                return (
                  <view key={d.address} className="col">
                    {i ? <Divider /> : null}
                    <view
                      className={`srow pressable ${s.connecting ? 'disabled' : ''}`}
                      bindtap={() => !s.connecting && void connect(d.address, d.name)}
                    >
                      <view className="srow-icon tone-sky">
                        <Icon svg={Bluetooth} size={18} color={pal.sky} />
                      </view>
                      <view className="col grow">
                        <text className="t-body bold ink" text-maxline="1">
                          {d.name}
                        </text>
                        <text className="t-small muted" text-maxline="1">
                          {d.address}
                        </text>
                      </view>
                      <view className="row" style={{ alignItems: 'flex-end', marginRight: '6px' }}>
                        {[6, 10, 14].map((h, b) => (
                          <view
                            key={h}
                            className="sig-bar"
                            style={{ height: `${h}px`, backgroundColor: sig.bars > b ? pal.ink : pal.track }}
                          />
                        ))}
                      </view>
                      <text className="t-small muted">{sig.label}</text>
                      <Icon svg={ChevronRight} size={16} color={pal.muted} />
                    </view>
                  </view>
                );
              })}
            </SettingsGroup>
          </Section>
        ) : !s.scanning && scanned ? (
          <view style={{ marginTop: '12px' }}>
            <Prompt
              expression="worried"
              title="Couldn't reach Pipo"
              message="Move closer, tap Pipo's head, and try again."
              action="Try again"
              onAction={() => void startScanning(8000)}
            />
          </view>
        ) : null}

        {s.lastSavedDevice && !s.connected ? (
          <Section title="Last paired">
            <SettingsGroup>
              <view
                className={`srow pressable ${s.connecting ? 'disabled' : ''}`}
                bindtap={() => {
                  const d = bleState.lastSavedDevice;
                  if (d && !bleState.connecting) void connect(d.address, d.name);
                }}
              >
                <view className="col grow">
                  <text className="t-body bold ink">{s.lastSavedDevice.name}</text>
                  <text className="t-small muted">{s.lastSavedDevice.address}</text>
                </view>
                <view className="mini-pill">
                  <text className="t-label" style={{ color: '#2B171B' }}>
                    Reconnect
                  </text>
                </view>
              </view>
            </SettingsGroup>
          </Section>
        ) : null}
      </view>
    );
  }

  return (
    <Sheet
      open={open}
      onClose={onClose}
      title="Find Pipo"
      description="Tap Pipo's head to wake its Bluetooth if it doesn't appear."
    >
      {body}
      {s.connectError && !issue ? (
        <view style={{ marginTop: '12px' }}>
          <Banner tone="error" message={s.connectError} />
        </view>
      ) : null}
    </Sheet>
  );
}
