import { useEffect, useRef, useState } from '@lynx-js/react';
import {
  AlertCircle,
  Bell,
  Bluetooth,
  CheckCircle2,
  Eye,
  EyeOff,
  MinusCircle,
  Monitor,
  RefreshCw,
  ScanEye,
  Wifi,
} from 'lucide-static';

import type { ThemePreference } from '../../App';
import {
  batteryLabel,
  bleState,
  fetchWifiPassword,
  getHostInfo,
  pipoStore,
  saveWifiCredentials,
  sendCommand,
  sendWifiScan,
  setBleWindowMs,
  setSettingsBi,
  setSettingsCt,
  setSettingsDp,
  setSettingsEe,
  setSettingsEh,
  setSettingsEr,
  setSettingsEs,
  setSettingsEw,
  setSettingsGs,
  setSettingsMw,
  setSettingsNd,
  setSettingsOs,
  setSettingsSs,
  setSettingsTr,
  setWifiMode,
} from '../../lib/device';
import { openNotificationSettings } from '../../lib/native';
import {
  notifStore,
  refreshNotificationAccess,
  sendDismissCall,
  sendTestCall,
  sendTestMessage,
  updateNotificationPref,
} from '../../lib/notifications';
import { useStore } from '../../lib/store';
import { showToast } from '../../lib/toast';
import {
  appUpdateAvailable,
  checkForUpdates,
  displayVersion,
  firmwareUpdateAvailable,
  installAppUpdate,
  updateStore,
} from '../../lib/updates';
import { useTheme } from '../../theme';
import { OtaSheet } from '../OtaSheet';
import { PipoBot } from '../PipoBot';
import {
  Banner,
  Card,
  Chip,
  Divider,
  IconButton,
  LinkButton,
  OfflineNotice,
  PillButton,
  Section,
  Segmented,
  SettingsGroup,
  SettingsRow,
  Sheet,
  SliderRow,
  TextField,
  Toggle,
} from '../ui/kit';
import { Icon } from '../ui/Icon';

type SheetId = 'ota' | 'eyes' | 'display' | 'notif' | 'power' | 'wifi' | null;

const EYE_PRESETS = [
  { name: 'Cute', ew: 30, eh: 35, es: 12, er: 15, mw: 18, bi: 4, gs: 5, os: 12, ss: 8 },
  { name: 'Sleepy', ew: 40, eh: 25, es: 8, er: 20, mw: 15, bi: 8, gs: 3, os: 6, ss: 4 },
  { name: 'Energetic', ew: 36, eh: 40, es: 10, er: 8, mw: 22, bi: 2, gs: 12, os: 18, ss: 14 },
  { name: 'Robotic', ew: 32, eh: 32, es: 14, er: 2, mw: 20, bi: 5, gs: 8, os: 15, ss: 10 },
];
type EyePreset = (typeof EYE_PRESETS)[number];

const TRANSITIONS = ['Auto', 'Morph', 'Slide', 'Turn', 'Wipe'];

const HW_ITEMS = [
  { key: 'display', label: 'Display' },
  { key: 'gyro', label: 'Gyro' },
  { key: 'buzzer', label: 'Buzzer' },
  { key: 'touch', label: 'Touch' },
  { key: 'power', label: 'Power' },
  { key: 'battery', label: 'Battery' },
] as const;

const WIFI_MODE_HINT: Record<number, string> = {
  0: 'Keep the WiFi radio turned off.',
  1: 'Connect briefly to sync time over NTP.',
};

const formatPin = (pin: number) => (pin < 0 ? 'None' : `GPIO ${pin}`);

// A brownout means the supply sagged (WiFi bursts or a flat cell).
const RESET_LABELS: Record<string, string> = {
  'power-on': 'Power on',
  restart: 'Restart',
  brownout: 'Power dip (brownout)',
  crash: 'Crash',
  watchdog: 'Watchdog',
  wake: 'Woke from sleep',
  'reset pin': 'Reset button',
  usb: 'USB',
};
const resetLabel = (r: string) => RESET_LABELS[r] ?? 'Other';
const pct = (ct: number) => `${Math.round((ct / 255) * 100)}%`;

function hwStatus(val: number) {
  if (val === 0) return { label: 'OK', kind: 'ok' as const };
  if (val === 1) return { label: 'Not fitted', kind: 'missing' as const };
  return { label: 'Check', kind: 'issue' as const };
}

function Rule({ children }: { children?: unknown }) {
  return <view className="rule">{children as never}</view>;
}

function Kv({ k, v }: { k: string; v: string }) {
  return (
    <view className="kv">
      <text className="t-small muted">{k}</text>
      <text className="t-small bold ink">{v}</text>
    </view>
  );
}

export function DeviceTab({
  themePref,
  onThemeChange,
}: {
  themePref: ThemePreference;
  onThemeChange: (pref: ThemePreference) => void;
}) {
  const s = useStore(pipoStore);
  const n = useStore(notifStore);
  const u = useStore(updateStore);
  const fwNewer = firmwareUpdateAvailable();
  const appNewer = appUpdateAvailable();
  const isWebHost = getHostInfo()?.platform === 'web';
  const { pal } = useTheme();
  const [sheet, setSheet] = useState<SheetId>(null);
  const close = () => setSheet(null);
  const on = s.connected;
  const props = s.hardware.props;
  const canDeepSleep = !props || (props.touch_pin >= 0 && props.power_rail_pin >= 0);

  // ---- Bluetooth name ----
  const [deviceName, setDeviceName] = useState('');
  const [nameSeed, setNameSeed] = useState(0);
  const nameLoaded = useRef(false);
  const [saving, setSaving] = useState(false);
  const [rebooting, setRebooting] = useState(false);
  const [sleeping, setSleeping] = useState(false);

  useEffect(() => {
    if (!on) {
      nameLoaded.current = false;
      return;
    }
    if (!nameLoaded.current) void sendCommand('ble:name');
  }, [on]);
  useEffect(() => {
    if (s.bleDeviceName && !nameLoaded.current) {
      nameLoaded.current = true;
      setDeviceName(s.bleDeviceName);
      setNameSeed((x) => x + 1);
    }
  }, [s.bleDeviceName]);

  const saveName = async () => {
    const name = deviceName.trim();
    if (!name || !bleState.connected) return;
    setSaving(true);
    await sendCommand(`ble:name=${name}`);
    bleState.bleDeviceName = name;
    setSaving(false);
    showToast('Device name saved');
  };

  const sleepNow = async () => {
    if (!bleState.connected || sleeping) return;
    setSleeping(true);
    try {
      await sendCommand('sleep:now');
      await new Promise((r) => setTimeout(r, 120));
      if (bleState.lastStatus === 'sleep:unavailable') showToast('Deep sleep is unavailable on this board', 'error');
      else showToast('Pipo is going to sleep', 'info');
    } finally {
      setSleeping(false);
    }
  };

  const reboot = async () => {
    if (!bleState.connected) return;
    setRebooting(true);
    await sendCommand('restart');
    showToast('Rebooting Pipo…', 'info');
    setTimeout(() => setRebooting(false), 3000);
  };

  // ---- Eyes ----
  const matches = (p: EyePreset) =>
    s.settings.ew === p.ew && s.settings.eh === p.eh && s.settings.es === p.es && s.settings.er === p.er && s.settings.mw === p.mw;

  const applyPreset = async (p: EyePreset) => {
    if (!bleState.connected) return;
    setSettingsEw(p.ew);
    setSettingsEh(p.eh);
    setSettingsEs(p.es);
    setSettingsEr(p.er);
    setSettingsMw(p.mw);
    setSettingsBi(p.bi);
    setSettingsGs(p.gs);
    setSettingsOs(p.os);
    setSettingsSs(p.ss);
    await sendCommand(`set:ew=${p.ew},eh=${p.eh},es=${p.es},er=${p.er},mw=${p.mw},bi=${p.bi},gs=${p.gs},os=${p.os},ss=${p.ss}`);
    showToast(`${p.name} eyes applied`);
  };

  const resetEyes = async () => {
    if (!bleState.connected) return;
    setSettingsEw(36);
    setSettingsEh(36);
    setSettingsEs(10);
    setSettingsEr(12);
    setSettingsMw(20);
    setSettingsBi(3);
    setSettingsGs(6);
    setSettingsOs(12);
    setSettingsSs(10);
    setSettingsTr(0);
    setSettingsDp(60);
    setSettingsEe(1);
    await sendCommand('reset');
    await sendCommand('set:ew=36,eh=36,es=10,er=12,mw=20,bi=3,gs=6,os=12,ss=10,tr=0,dp=60,ee=1');
    showToast('Eye shape reset', 'info');
  };

  const slider = (
    label: string,
    key: 'ew' | 'eh' | 'es' | 'er' | 'mw' | 'bi' | 'gs' | 'os' | 'ss' | 'dp',
    min: number,
    max: number,
    set: (v: number) => void,
    unit = '',
    step = 1,
  ) => (
    <SliderRow
      label={label}
      value={s.settings[key]}
      min={min}
      max={max}
      step={step}
      accent="sky"
      format={(v) => `${v}${unit}`}
      disabled={!on}
      onCommit={(v) => {
        set(v);
        void sendCommand(`set:${key}=${v}`);
      }}
    />
  );

  // ---- WiFi ----
  const [ssid, setSsid] = useState('');
  const [ssidSeed, setSsidSeed] = useState(0);
  const [pass, setPass] = useState('');
  const [passSeed, setPassSeed] = useState(0);
  const [showPass, setShowPass] = useState(false);
  const [wifiScanning, setWifiScanning] = useState(false);
  const [wifiSaving, setWifiSaving] = useState(false);

  const pickSsid = (v: string) => {
    setSsid(v);
    setSsidSeed((x) => x + 1);
  };
  const scanWifi = async () => {
    setWifiScanning(true);
    await sendWifiScan();
    setTimeout(() => setWifiScanning(false), 3000);
  };
  const saveWifi = async () => {
    if (!ssid) return;
    setWifiSaving(true);
    const saved = await saveWifiCredentials(ssid, pass);
    setWifiSaving(false);
    if (saved) showToast('WiFi saved');
  };
  const revealPass = async () => {
    const next = !showPass;
    setShowPass(next);
    // Only fills an empty box, so what is being typed stays.
    if (next && !pass) {
      const stored = await fetchWifiPassword();
      if (stored === null) return showToast("Pipo didn't answer");
      setPass(stored);
      setPassSeed((x) => x + 1);
    }
  };

  // ---- Battery ----
  const bars = on && s.battery.on && s.battery.bars >= 0 ? s.battery.bars : -1;
  const hasLevel = bars >= 0;
  const barColor = bars <= 1 ? pal.err : pal.mintStrong;
  // `battery` in the hardware status means "a gauge reads the cell"; whether
  // the board runs from a cell at all is the profile's `battery` prop.
  const runsOnBattery = !!props?.battery;
  const batteryLine = hasLevel
    ? `${(s.battery.mv / 1000).toFixed(2)} V`
    : !on
      ? 'Not connected'
      : runsOnBattery
        ? 'No level sensor'
        : 'Runs on USB';

  return (
    <view className="col">
      {/* Bento: the two things people check most. */}
      <view className="row rise" style={{ marginTop: '4px' }}>
        <view className="bento grow bg-card" style={{ marginRight: '6px' }}>
          <view className="row between" style={{ alignItems: 'flex-start' }}>
            <view className="col grow">
              <text className="t-body heavy ink">Battery</text>
              <text className="t-small muted">{batteryLine}</text>
            </view>
            <IconButton icon={RefreshCw} disabled={!on} onTap={() => void sendCommand('bat')} />
          </view>
          {hasLevel ? (
            <view className="col" style={{ marginTop: '10px' }}>
              <view className="row">
                {[0, 1, 2, 3].map((i) => (
                  <view
                    key={i}
                    style={{
                      flexGrow: 1,
                      height: '14px',
                      borderRadius: '4px',
                      marginRight: i < 3 ? '4px' : '0px',
                      backgroundColor: i < bars ? barColor : pal.track,
                    }}
                  />
                ))}
              </view>
              <text className="t-body heavy" style={{ color: barColor, marginTop: '6px' }}>
                {batteryLabel(bars)}
              </text>
            </view>
          ) : (
            <text className="t-num-xl" style={{ color: pal.mintStrong }}>
              —
            </text>
          )}
        </view>
        <view className="bento grow bg-plum" style={{ marginLeft: '6px' }}>
          <view className="col">
            <text className="t-body heavy plum-ink">Firmware</text>
            <text className="t-small plum-muted" text-maxline="2">
              {!on
                ? 'Connect first'
                : fwNewer && u.firmware
                  ? `${u.firmware.version} is out`
                  : !s.firmwareVersion
                    ? 'Update over Bluetooth'
                    : u.firmware
                      ? `v${displayVersion(s.firmwareVersion)} · up to date`
                      : `v${displayVersion(s.firmwareVersion)}`}
            </text>
          </view>
          <PillButton
            label={fwNewer && u.firmware ? `Get ${u.firmware.version}` : 'Update'}
            full
            disabled={!on}
            onTap={() => setSheet('ota')}
          />
        </view>
      </view>

      <Section title={on ? 'Face and display' : 'Face and display · last known'}>
        <SettingsGroup>
          <SettingsRow
            icon={ScanEye}
            tone="sky"
            title="Eye shape"
            subtitle={`Size, radius and blink · ${s.settings.ew} × ${s.settings.eh}`}
            chevron
            onTap={() => setSheet('eyes')}
          />
          <Divider />
          <SettingsRow
            icon={Monitor}
            tone="sky"
            title="Display"
            subtitle={`Brightness ${pct(s.settings.ct)} and panel test`}
            chevron
            onTap={() => setSheet('display')}
          />
          <Divider />
          <SettingsRow
            icon={Bell}
            tone="sky"
            title="Notifications"
            subtitle={
              n.supported && !n.accessGranted
                ? 'Allow Android notification access'
                : n.enabled
                  ? `Forward alerts · show ${(s.settings.nd / 1000).toFixed(0)} s`
                  : 'Off'
            }
            chevron
            onTap={() => {
              void refreshNotificationAccess();
              setSheet('notif');
            }}
          />
        </SettingsGroup>
      </Section>

      <Section title={on ? 'Connection and power' : 'Connection and power · last known'}>
        <SettingsGroup>
          <SettingsRow
            icon={Bluetooth}
            tone="sky"
            title="Bluetooth and power"
            subtitle={`${s.bleDeviceName || s.connectedDevice?.name || 'Pipo'} · name and awake window`}
            chevron
            onTap={() => setSheet('power')}
          />
          <Divider />
          <SettingsRow
            icon={Wifi}
            tone="sky"
            title="WiFi"
            subtitle={s.wifi.ssid ? `${s.wifi.ssid} · NTP time sync` : 'Off · NTP time sync'}
            chevron
            onTap={() => setSheet('wifi')}
          />
        </SettingsGroup>
      </Section>

      <Section title="Hardware">
        <Card>
          {!on ? (
            <text className="t-small muted">Connect to Pipo to check its hardware and battery.</text>
          ) : (
            <view className="col">
              <view className="grid">
                {HW_ITEMS.map((item) => {
                  // A cell without a gauge is still a battery.
                  const raw =
                    item.key === 'battery' && runsOnBattery && s.hardware.battery === 1 ? 0 : s.hardware[item.key];
                  const st = hwStatus(raw);
                  const icon = st.kind === 'ok' ? CheckCircle2 : st.kind === 'missing' ? MinusCircle : AlertCircle;
                  const color = st.kind === 'ok' ? pal.mintStrong : st.kind === 'missing' ? pal.muted : pal.err;
                  return (
                    <view key={item.key} className="cell" style={{ width: '33.33%' }}>
                      <view className={`hw-pill ${st.kind === 'issue' ? 'bg-butter-soft' : 'bg-subtle'}`}>
                        <Icon svg={icon} size={15} color={color} />
                        <text
                          className={`t-tiny bold ${st.kind === 'missing' ? 'muted' : 'ink'}`}
                          text-maxline="1"
                          style={{ marginLeft: '6px' }}
                        >
                          {item.label}
                        </text>
                      </view>
                    </view>
                  );
                })}
              </view>
              {props ? (
                <Rule>
                  <view className="row between" style={{ marginBottom: '6px' }}>
                    <text className="t-label muted">Board profile (read-only)</text>
                    <text className="t-small bold ink">{props.board}</text>
                  </view>
                  <Kv k="Panel" v={`${props.panel.toUpperCase()} ${props.addr}`} />
                  <Kv k="IMU" v={props.imu} />
                  <Kv k="Touch" v={formatPin(props.touch_pin)} />
                  <Kv k="Buzzer" v={formatPin(props.buzzer_pin)} />
                  <Kv k="I2C" v={`SDA ${props.sda} · SCL ${props.scl}`} />
                  <Kv k="Power" v={props.battery ? 'Battery' : 'USB'} />
                  {props.battery ? (
                    <Kv k="Level sensor" v={props.battery_adc_pin >= 0 ? `GPIO ${props.battery_adc_pin}` : 'None'} />
                  ) : null}
                  {s.hardware.reset ? <Kv k="Last restart" v={resetLabel(s.hardware.reset)} /> : null}
                </Rule>
              ) : null}
            </view>
          )}
        </Card>
      </Section>

      <Section title="App">
        <Card>
          <text className="t-body bold ink" style={{ marginBottom: '12px' }}>
            Theme
          </text>
          <Segmented
            options={[
              { value: 'system', label: 'System' },
              { value: 'light', label: 'Light' },
              { value: 'dark', label: 'Dark' },
            ]}
            value={themePref}
            onChange={(v) => onThemeChange(v as ThemePreference)}
          />
          <Rule>
            <view className="row between" style={{ alignItems: 'center' }}>
              <view className="col">
                <view className="row">
                  <text className="t-small bold ink">Pipo</text>
                  <text className="t-small muted" style={{ marginLeft: '8px' }}>{`v${__APP_VERSION__}`}</text>
                </view>
                <text className="t-tiny muted">
                  {appNewer
                    ? `${u.latest} is available`
                    : u.error
                      ? "Couldn't check for updates"
                      : u.latest
                        ? 'Up to date'
                        : 'Made for your desk buddy'}
                </text>
                <view style={{ marginTop: '8px', alignSelf: 'flex-start' }}>
                  {appNewer ? (
                    <PillButton
                      label={isWebHost ? 'Reload to update' : `Download ${u.latest}`}
                      size="sm"
                      onTap={installAppUpdate}
                    />
                  ) : (
                    <LinkButton
                      label={u.checking ? 'Checking…' : 'Check for updates'}
                      onTap={() => void checkForUpdates()}
                    />
                  )}
                </view>
              </view>
              <PipoBot variant="head" expression={s.currentExpression} size={60} />
            </view>
          </Rule>
        </Card>
      </Section>

      {/* ---------- Sheets ---------- */}
      <OtaSheet open={sheet === 'ota'} onClose={close} />

      <Sheet open={sheet === 'eyes'} onClose={close} title="Eye shape" description="Changes show live on Pipo's face.">
        <OfflineNotice show={!on} />
        <view className="row" style={{ flexWrap: 'wrap', marginBottom: '4px' }}>
          {EYE_PRESETS.map((p) => (
            <Chip key={p.name} label={p.name} active={matches(p)} onTap={() => void applyPreset(p)} />
          ))}
        </view>
        <Section title="Shape">
          <Card>
            {slider('Eye width', 'ew', 10, 60, setSettingsEw, ' px')}
            {slider('Eye height', 'eh', 10, 60, setSettingsEh, ' px')}
            {slider('Eye spacing', 'es', 0, 40, setSettingsEs, ' px')}
            {slider('Corner radius', 'er', 0, 30, setSettingsEr, ' px')}
            {slider('Mouth width', 'mw', 5, 60, setSettingsMw, ' px')}
          </Card>
        </Section>
        <Section title="Timing">
          <Card>
            {slider('Blink interval', 'bi', 1, 10, setSettingsBi, ' s')}
            {slider('Look speed', 'gs', 1, 20, setSettingsGs)}
            {slider('Blink speed', 'os', 4, 30, setSettingsOs)}
            {slider('Squish speed', 'ss', 2, 20, setSettingsSs)}
          </Card>
        </Section>
        <Section title="3D and transitions">
          <Card>
            {slider('3D depth', 'dp', 0, 100, setSettingsDp, '%', 5)}
            <Rule>
              <text className="t-body bold ink" style={{ marginBottom: '10px' }}>
                Transition style
              </text>
              <view className="row" style={{ flexWrap: 'wrap' }}>
                {TRANSITIONS.map((label, i) => (
                  <Chip
                    key={label}
                    label={label}
                    active={s.settings.tr === i}
                    onTap={() => {
                      if (!on) return;
                      setSettingsTr(i);
                      void sendCommand(`set:tr=${i}`);
                    }}
                  />
                ))}
              </view>
            </Rule>
            <Rule>
              <text className="t-body bold ink" style={{ marginBottom: '10px' }}>
                Eye side edges
              </text>
              <Segmented
                options={[
                  { value: 0, label: 'Off' },
                  { value: 1, label: 'Dotted' },
                  { value: 2, label: 'Solid' },
                ]}
                value={s.settings.ee}
                disabled={!on}
                onChange={(v) => {
                  setSettingsEe(v);
                  void sendCommand(`set:ee=${v}`);
                }}
              />
            </Rule>
          </Card>
        </Section>
        <view style={{ marginTop: '20px' }}>
          <PillButton label="Reset to defaults" variant="secondary" full disabled={!on} onTap={() => void resetEyes()} />
        </view>
      </Sheet>

      <Sheet open={sheet === 'display'} onClose={close} title="Display">
        <OfflineNotice show={!on} />
        <Section title="Panel (fixed in firmware)" first>
          <Card>
            <Kv k="Controller" v={`${(props?.panel ?? s.display.type).toUpperCase()} · ${props?.addr ?? s.display.addr}`} />
            <Kv k="Resolution" v={props ? `${props.w} × ${props.h}` : '128 × 64'} />
          </Card>
        </Section>
        <Section title="Brightness">
          <Card>
            <SliderRow
              label="Brightness"
              value={s.settings.ct}
              min={0}
              max={255}
              step={5}
              accent="sky"
              format={pct}
              disabled={!on}
              onCommit={(v) => {
                setSettingsCt(v);
                void sendCommand(`display:contrast=${v}`);
              }}
            />
            <view style={{ marginTop: '16px' }}>
              <PillButton
                label="Test display"
                variant="secondary"
                full
                disabled={!on}
                onTap={() => {
                  void sendCommand('display:test');
                  showToast('Display test sent');
                }}
              />
            </view>
          </Card>
        </Section>
      </Sheet>

      <Sheet open={sheet === 'power'} onClose={close} title="Bluetooth and power">
        <OfflineNotice show={!on} />
        <Section title="Identity" first>
          <Card>
            <TextField
              label="Device name"
              value={deviceName}
              seed={nameSeed}
              placeholder="Pipo"
              maxlength={24}
              disabled={!on}
              onChange={setDeviceName}
            />
            <view style={{ marginTop: '14px' }}>
              <PillButton
                label={saving ? 'Saving…' : 'Save name'}
                full
                disabled={!on || !deviceName.trim() || saving}
                onTap={() => void saveName()}
              />
            </view>
          </Card>
        </Section>
        <Section title="Power">
          <Card>
            <SliderRow
              label="BLE awake window"
              value={s.bleWindowMs}
              min={30000}
              max={300000}
              step={15000}
              accent="sky"
              format={(v) => `${Math.round(v / 1000)} s`}
              disabled={!on}
              onCommit={(v) => {
                setBleWindowMs(v);
                void sendCommand(`ble:win=${v}`);
              }}
            />
            <view style={{ marginTop: '16px' }}>
              <PillButton
                label={sleeping ? 'Putting Pipo to sleep…' : 'Sleep now'}
                variant="secondary"
                full
                disabled={!on || sleeping || !canDeepSleep}
                onTap={() => void sleepNow()}
              />
            </view>
            <view style={{ marginTop: '10px' }}>
              <PillButton
                label={rebooting ? 'Rebooting Pipo…' : 'Reboot Pipo'}
                variant="danger"
                full
                disabled={!on || rebooting}
                onTap={() => void reboot()}
              />
            </view>
          </Card>
        </Section>
      </Sheet>

      <Sheet open={sheet === 'wifi'} onClose={close} title="WiFi">
        <OfflineNotice show={!on} />
        <Section title="Network" first>
          <Card>
            <view className="row between" style={{ alignItems: 'center' }}>
              <text className="t-small muted grow" text-maxline="1">
                {s.wifi.ssid ? `Saved: ${s.wifi.ssid}` : 'No network saved'}
              </text>
              <PillButton
                label={wifiScanning ? 'Scanning…' : 'Scan'}
                variant="secondary"
                size="sm"
                disabled={!on || wifiScanning}
                onTap={() => void scanWifi()}
              />
            </view>
            {s.wifiAps.length > 0 ? (
              <view className="row" style={{ flexWrap: 'wrap', marginTop: '12px' }}>
                {s.wifiAps.map((ap) => (
                  <view key={ap.ssid} style={{ marginBottom: '8px' }}>
                    <Chip label={ap.ssid} active={ssid === ap.ssid} onTap={() => pickSsid(ap.ssid)} />
                  </view>
                ))}
              </view>
            ) : null}
            <view style={{ marginTop: '14px' }}>
              <TextField
                label="Network name (SSID)"
                value={ssid}
                seed={ssidSeed}
                placeholder="Enter SSID"
                disabled={!on}
                onChange={setSsid}
              />
            </view>
            <view style={{ marginTop: '14px' }}>
              <TextField
                label="Password"
                value={pass}
                seed={passSeed}
                password={!showPass}
                placeholder="WiFi password"
                disabled={!on}
                onChange={setPass}
                trailing={<IconButton icon={showPass ? EyeOff : Eye} disabled={!on} onTap={() => void revealPass()} />}
              />
            </view>
            <view style={{ marginTop: '16px' }}>
              <PillButton
                label={wifiSaving ? 'Saving…' : 'Save WiFi'}
                full
                disabled={!on || !ssid || wifiSaving}
                onTap={() => void saveWifi()}
              />
            </view>
          </Card>
        </Section>
        <Section title="Mode">
          <Card>
            <Segmented
              options={[
                { value: 0, label: 'Off' },
                { value: 1, label: 'NTP sync' },
              ]}
              value={s.settings.wifiMode}
              disabled={!on}
              onChange={(v) => setWifiMode(v)}
            />
            <text className="t-small muted" style={{ marginTop: '10px' }}>
              {WIFI_MODE_HINT[s.settings.wifiMode] ?? ''}
            </text>
          </Card>
        </Section>
      </Sheet>

      <Sheet
        open={sheet === 'notif'}
        onClose={close}
        title="Notifications"
        description="Forward Android messages, calls and events to Pipo's OLED."
      >
        {n.supported ? (
          <Card>
            <view className="row between" style={{ alignItems: 'center' }}>
              <view className="col grow">
                <text className="t-body bold ink">Notification access</text>
                <text className="t-small muted">
                  {n.accessGranted ? 'Pipo can read alerts to mirror them.' : 'Enable Pipo in Android notification settings.'}
                </text>
              </view>
              <view
                className={`badge ${n.accessGranted ? 'bg-mint-soft' : 'bg-butter-soft'}`}
                style={{ marginLeft: '8px' }}
              >
                <text className="t-tiny bold ink">{n.accessGranted ? 'Allowed' : 'Needed'}</text>
              </view>
            </view>
            <view style={{ marginTop: '14px' }}>
              <PillButton
                label={n.accessGranted ? 'Open notification settings' : 'Allow notification access'}
                variant={n.accessGranted ? 'secondary' : 'primary'}
                size="sm"
                full
                onTap={() => openNotificationSettings()}
              />
            </view>
          </Card>
        ) : (
          <Banner
            tone="info"
            message="Forwarding notifications only works in the Android app. You can still set how long they stay on screen."
          />
        )}
        <Section title="Forward to Pipo">
          <SettingsGroup>
            <SettingsRow
              title="Forward notifications"
              subtitle={n.supported ? 'Send alerts automatically while connected' : 'Android app only'}
              right={
                <Toggle on={n.enabled} disabled={!n.supported} onChange={(v) => void updateNotificationPref('enabled', v)} />
              }
            />
            <Divider />
            <SettingsRow
              title="Messages and apps"
              subtitle="WhatsApp, Discord, Telegram, email and more"
              right={
                <Toggle
                  on={n.messages}
                  disabled={!n.supported || !n.enabled}
                  onChange={(v) => void updateNotificationPref('messages', v)}
                />
              }
            />
            <Divider />
            <SettingsRow
              title="Incoming calls"
              subtitle="Stays on screen until answered or ended"
              right={
                <Toggle
                  on={n.calls}
                  disabled={!n.supported || !n.enabled}
                  onChange={(v) => void updateNotificationPref('calls', v)}
                />
              }
            />
            <Divider />
            <SettingsRow
              title="Calendar events"
              subtitle="Upcoming reminders and meetings"
              right={
                <Toggle
                  on={n.calendar}
                  disabled={!n.supported || !n.enabled}
                  onChange={(v) => void updateNotificationPref('calendar', v)}
                />
              }
            />
          </SettingsGroup>
        </Section>
        <Section title="Timing">
          <Card>
            <SliderRow
              label="Display duration"
              value={s.settings.nd}
              min={2000}
              max={15000}
              step={1000}
              accent="sky"
              format={(v) => `${(v / 1000).toFixed(0)} s`}
              disabled={!on}
              onCommit={(v) => {
                setSettingsNd(v);
                void sendCommand(`set:nd=${v}`);
              }}
            />
          </Card>
        </Section>
        <Section title="Try it on Pipo">
          <Card>
            <text className="t-small muted">
              {!n.supported
                ? 'Sending notifications only works in the Android app.'
                : on
                  ? 'Preview how notifications look on Pipo right now.'
                  : 'Connect to Pipo to send a test notification.'}
            </text>
            <view className="row" style={{ marginTop: '12px' }}>
              <PillButton label="Message" size="sm" disabled={!n.supported || !on} onTap={() => void sendTestMessage()} />
              <view style={{ width: '8px' }} />
              <PillButton
                label="Call"
                variant="secondary"
                size="sm"
                disabled={!n.supported || !on}
                onTap={() => void sendTestCall()}
              />
              <view style={{ width: '8px' }} />
              <PillButton
                label="End call"
                variant="subtle"
                size="sm"
                disabled={!n.supported || !on}
                onTap={() => void sendDismissCall()}
              />
            </view>
            {n.lastForwarded ? (
              <text className="t-tiny muted" style={{ marginTop: '10px' }}>{`Last sent: ${n.lastForwarded}`}</text>
            ) : null}
          </Card>
        </Section>
      </Sheet>
    </view>
  );
}
