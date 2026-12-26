import { useEffect, useMemo, useState } from '@lynx-js/react';
import { BatteryFull, BatteryLow, BatteryMedium, CheckCircle2, AlertCircle, Info, PlugZap, Unplug } from 'lucide-static';

import { OledMirror } from './components/OledMirror';
import { PipoBot } from './components/PipoBot';
import { ScanSheet } from './components/ScanSheet';
import { ClockTab } from './components/tabs/ClockTab';
import { DeviceTab } from './components/tabs/DeviceTab';
import { ExpressionPicker, ExpressionTile, FaceTab, showExpression } from './components/tabs/FaceTab';
import { MovesTab } from './components/tabs/MovesTab';
import { Icon } from './components/ui/Icon';
import { Banner, Card, LinkButton, PillButton, Section, SheetHost } from './components/ui/kit';
import { TabBar, TopNav, type TabId } from './components/ui/TabBar';
import {
  autoReconnect,
  bleState,
  disconnect,
  getHostInfo,
  initDevice,
  pipoStore,
  resyncOnResume,
  sendCommand,
  batteryLabel,
} from './lib/device';
import { cap } from './lib/format';
import { LayoutContext, WIDE_MIN_WIDTH } from './lib/layout';
import { hostInfo, onHostEvent, setSystemBarTheme, storageGet, storageSet } from './lib/native';
import { initNotificationForwarding, refreshNotificationAccess } from './lib/notifications';
import { useStore } from './lib/store';
import { showToast, toastStore } from './lib/toast';
import { autoCheckForUpdates } from './lib/updates';
import { palette, ThemeContext, useTheme } from './theme';

export type ThemePreference = 'system' | 'light' | 'dark';
const THEME_KEY = 'pipo-theme';

const TAB_TITLES: Record<TabId, string> = { face: 'Face', moves: 'Moves', clock: 'Clock', device: 'Device' };

interface Insets {
  top: number;
  bottom: number;
}

function globalProps() {
  return (typeof lynx !== 'undefined' ? lynx.__globalProps : undefined) as Record<string, unknown> | undefined;
}

function readInsets(): Insets {
  const g = globalProps();
  return {
    top: Number(g?.statusBarHeight ?? 0) || 0,
    bottom: Number(g?.navBarHeight ?? 0) || 0,
  };
}

function readViewportWidth(): number {
  return Number(globalProps()?.viewportWidth ?? 0) || 0;
}

function greeting(hour: number) {
  return hour < 5 ? 'Good night' : hour < 12 ? 'Good morning' : hour < 18 ? 'Good afternoon' : 'Good evening';
}

function Toast({ bottom, wide }: { bottom: number; wide: boolean }) {
  const t = useStore(toastStore);
  const { dark, pal } = useTheme();
  if (!t.message) return null;
  const error = t.tone === 'error';
  const icon = t.tone === 'success' ? CheckCircle2 : error ? AlertCircle : Info;
  // The pill is inverted (ink on paper), so the success green flips with it.
  const color = t.tone === 'success' ? (dark ? '#1F8A5B' : '#8FD8A8') : error ? pal.err : pal.paper;
  return (
    <view className={`toast-wrap ${wide ? 'toast-wrap-wide' : ''}`} style={{ bottom: `${wide ? 24 : bottom + 100}px` }}>
      <view key={t.id} className={`toast ${error ? 'toast-error' : ''}`}>
        <Icon svg={icon} size={16} color={color} />
        <text className="t-small bold toast-text" style={{ marginLeft: '8px' }}>
          {t.message}
        </text>
      </view>
    </view>
  );
}

export function App() {
  const s = useStore(pipoStore);
  const [ready, setReady] = useState(false);
  const [tab, setTab] = useState<TabId>('face');
  const [scanOpen, setScanOpen] = useState(false);
  const [pickerOpen, setPickerOpen] = useState(false);
  const [themePref, setThemePref] = useState<ThemePreference>('system');
  const [systemDark, setSystemDark] = useState(false);
  const [hour, setHour] = useState(new Date().getHours());
  const [insets, setInsets] = useState<Insets>({ top: 0, bottom: 0 });
  // Seeded from the global props so a desktop page doesn't flash the phone layout.
  const [viewportWidth, setViewportWidth] = useState(readViewportWidth);
  const wide = viewportWidth >= WIDE_MIN_WIDTH;
  const layout = useMemo(() => ({ wide }), [wide]);

  const dark = themePref === 'dark' || (themePref === 'system' && systemDark);
  const theme = useMemo(() => ({ dark, pal: palette(dark) }), [dark]);

  useEffect(() => {
    setInsets(readInsets());
    let cancelled = false;
    void (async () => {
      const info = await hostInfo();
      if (cancelled) return;
      initDevice(info);
      setSystemDark(info.dark);
      // Catches a resize that landed before the 'pipo:viewport' listener.
      if (info.viewportWidth) setViewportWidth(info.viewportWidth);
      const saved = await storageGet<ThemePreference>(THEME_KEY, 'system');
      if (saved === 'light' || saved === 'dark' || saved === 'system') setThemePref(saved);
      setReady(true);
      void autoCheckForUpdates();
      await initNotificationForwarding();
      await autoReconnect();
    })();
    const offTheme = onHostEvent('pipo:theme', (e) => setSystemDark(Boolean(e.dark)));
    const offViewport = onHostEvent('pipo:viewport', (e) => setViewportWidth(Number(e.width) || 0));
    const offResume = onHostEvent('pipo:resume', () => {
      void refreshNotificationAccess();
      void resyncOnResume();
    });
    const timer = setInterval(() => setHour(new Date().getHours()), 60_000);
    return () => {
      cancelled = true;
      offTheme();
      offViewport();
      offResume();
      clearInterval(timer);
    };
  }, []);

  useEffect(() => {
    setSystemBarTheme(dark);
  }, [dark]);

  const changeTheme = (pref: ThemePreference) => {
    setThemePref(pref);
    void storageSet(THEME_KEY, pref);
  };

  const deviceName = s.connectedDevice?.name || s.bleDeviceName || 'Pipo';
  const issue = ready ? (getHostInfo()?.bluetoothIssue ?? '') : '';
  // No Bluetooth in this browser (Firefox, Safari, or flags off): nothing
  // past the connect card can work, so show only that card, without tabs.
  const noBle = issue !== '';
  const title = tab === 'face' || wide || noBle ? greeting(hour) : TAB_TITLES[tab];
  const subtitle = s.otaRunning
    ? `Updating ${deviceName}…`
    : s.connected
      ? deviceName
      : s.connecting
        ? 'Connecting…'
        : 'Pipo is not connected';
  const batteryBars = s.connected && s.battery.on && s.battery.bars >= 0 ? s.battery.bars : null;
  const usb = s.connected && s.hardware.props?.battery === 0;
  const moodName = s.clockEnabled ? 'sleepy' : s.currentExpression;

  const mirror = (variant: 'bot' | 'strip') => (
    <OledMirror
      variant={variant}
      config={{
        ew: s.settings.ew,
        eh: s.settings.eh,
        es: s.settings.es,
        er: s.settings.er,
        mw: s.settings.mw,
        expression: s.currentExpression,
        mouth: s.currentMouth,
        lookX: s.currentLook.x,
        lookY: s.currentLook.y,
        breathingEnabled: s.breathingEnabled,
        breathingIntensity: s.breathingIntensity,
        breathingSpeed: s.breathingSpeed,
        depth: s.settings.dp,
        edgeMode: s.settings.ee,
        transitionStyle: s.settings.tr,
      }}
      power={s.connected}
      wokeAt={s.wokeAt}
      stripLabel={s.connected ? `${deviceName} · ${cap(s.currentExpression)}` : 'Pipo · Disconnected'}
      onStripTap={() => setTab('face')}
      lastActionTrigger={s.lastActionTrigger}
      lastGesture={s.lastGesture}
      lastGestureTs={s.lastGestureTs}
      onLook={(cmd, x, y) => {
        bleState.currentLook = { x, y };
        void sendCommand(cmd);
      }}
      onBlink={() => void sendCommand('blink')}
      onLongPress={() => setPickerOpen(true)}
    />
  );

  const headerActions = (
    <view className="row" style={{ alignItems: 'center', flexShrink: 0 }}>
      {batteryBars !== null ? (
        <view className="badge" style={{ marginRight: '8px' }}>
          <Icon
            svg={batteryBars >= 4 ? BatteryFull : batteryBars >= 2 ? BatteryMedium : BatteryLow}
            size={18}
            color={batteryBars <= 1 ? theme.pal.err : theme.pal.mintStrong}
          />
          <text className="t-label ink" style={{ marginLeft: '6px' }}>{batteryLabel(batteryBars)}</text>
        </view>
      ) : usb ? (
        <view className="badge" style={{ marginRight: '8px' }}>
          <Icon svg={PlugZap} size={18} color={theme.pal.mintStrong} />
          <text className="t-label ink" style={{ marginLeft: '6px' }}>
            USB
          </text>
        </view>
      ) : null}
      {s.otaRunning ? (
        <view className="badge">
          <text className="t-label ink">Updating…</text>
        </view>
      ) : s.connected ? (
        <view
          className="icon-btn pressable"
          bindtap={async () => {
            await disconnect();
            showToast('Disconnected', 'info');
          }}
        >
          <Icon svg={Unplug} size={18} color={theme.pal.ink} />
        </view>
      ) : tab !== 'face' || wide ? (
        <PillButton label="Find Pipo" size="sm" disabled={s.connecting} onTap={() => setScanOpen(true)} />
      ) : null}
    </view>
  );

  const header = (
    <view className="header" style={{ paddingTop: `${insets.top}px` }}>
      <view className={`header-row ${wide ? 'header-row-wide' : ''}`}>
        <view className="row grow" style={{ alignItems: 'center', flexBasis: '0px', minWidth: '0px' }}>
          <PipoBot variant="head" expression="neutral" size={38} />
          <view className="col grow" style={{ marginLeft: '12px', minWidth: '0px' }}>
            <text className="t-title ink" text-maxline="1">
              {title}
            </text>
            <text className="t-small muted" text-maxline="1">
              {subtitle}
            </text>
          </view>
        </view>
        {wide && !noBle ? <TopNav active={tab} disabled={s.otaRunning} onChange={setTab} /> : null}
        {noBle ? null : wide ? (
          <view className="row grow" style={{ justifyContent: 'flex-end', flexBasis: '0px' }}>
            {headerActions}
          </view>
        ) : (
          headerActions
        )}
      </view>
    </view>
  );

  const hero = (
    <Card tone="plum" className="tab-in">
      <view style={{ paddingTop: '8px' }}>{mirror('bot')}</view>
      <view className="col" style={{ alignItems: 'center', marginTop: '20px' }}>
        <text className="t-small bold plum-muted">
          {s.otaRunning ? 'Updating Pipo…' : s.clockEnabled ? 'Pipo is dreaming' : 'Pipo is feeling'}
        </text>
        <text key={moodName} className="t-display plum-ink rise">
          {cap(moodName)}
        </text>
        <text className="t-tiny plum-muted t-center" style={{ marginTop: '4px' }}>
          Drag to look · double-tap to blink · hold for all faces
        </text>
      </view>
      <view className="row" style={{ marginTop: '20px' }}>
        <view className="grow" style={{ marginRight: '5px' }}>
          <PillButton
            label="Blink"
            variant="light"
            full
            disabled={!s.connected}
            onTap={() => void sendCommand('blink')}
          />
        </view>
        <view className="grow" style={{ marginLeft: '5px' }}>
          <PillButton label="All faces" full onTap={() => setPickerOpen(true)} />
        </view>
      </view>
    </Card>
  );

  const moods = (
    <Section title="Moods" action={<LinkButton label="See all" onTap={() => setPickerOpen(true)} />}>
      <view className="grid">
        {s.recentExpressions.slice(0, 6).map((e) => (
          <view key={e} className="cell" style={{ width: '33.33%' }}>
            <ExpressionTile id={e} active={s.currentExpression === e} onTap={() => void showExpression(e)} />
          </view>
        ))}
      </view>
    </Section>
  );

  const disconnectedFace = (
    <view className="col grow center" style={{ padding: '16px 20px 120px 20px' }}>
      <Card tone="plum" className="tab-in" style={{ width: '100%', maxWidth: '420px', padding: '32px 24px 24px 24px' }}>
        <view className="col" style={{ alignItems: 'center' }}>
          <PipoBot variant="head" expression={s.connecting ? 'curious' : 'sleepy'} size={200} />
          <text className="t-display plum-ink t-center" style={{ marginTop: '20px' }}>
            Let's find Pipo.
          </text>
          <text className="t-small plum-muted t-center" style={{ marginTop: '6px' }}>
            Tap Pipo's head to wake its Bluetooth.
          </text>
        </view>
        {issue || s.adapterState === 'Off' || s.connectError ? (
          <view style={{ marginTop: '20px' }}>
            <Banner
              tone={issue ? 'info' : 'error'}
              onPlum
              message={issue || (s.adapterState === 'Off' ? 'Bluetooth is off. Turn it on to find Pipo.' : s.connectError)}
            />
          </view>
        ) : null}
        <view style={{ marginTop: '20px' }}>
          <PillButton
            label={issue ? 'More options' : s.connecting ? 'Connecting…' : 'Find Pipo'}
            full
            disabled={s.connecting}
            onTap={() => setScanOpen(true)}
          />
        </view>
      </Card>
    </view>
  );

  const tabBody =
    tab === 'face' ? <FaceTab /> : tab === 'moves' ? <MovesTab /> : tab === 'clock' ? <ClockTab /> : (
      <DeviceTab themePref={themePref} onThemeChange={changeTheme} />
    );

  const phoneBody = (
    <view className="col grow">
      {tab !== 'face' ? <view className="strip-slot">{mirror('strip')}</view> : null}
      <scroll-view scroll-orientation="vertical" className="main-scroll">
        <view key={tab} className="tab-in" style={{ padding: `8px 20px ${insets.bottom + 120}px 20px` }}>
          {tab === 'face' ? hero : null}
          {tab === 'face' ? moods : null}
          {tabBody}
        </view>
      </scroll-view>
    </view>
  );

  // Desktop: the live face stays on the left, the tab fills the right.
  const wideBody = (
    <view className="wide-body">
      <scroll-view scroll-orientation="vertical" className="wide-side">
        <view style={{ paddingBottom: '32px' }}>
          {hero}
          {moods}
        </view>
      </scroll-view>
      <scroll-view scroll-orientation="vertical" className="wide-main">
        <view key={tab} className="tab-in" style={{ paddingBottom: '40px' }}>
          {tabBody}
        </view>
      </scroll-view>
    </view>
  );

  return (
    <ThemeContext.Provider value={theme}>
      <LayoutContext.Provider value={layout}>
        <view className={`pipo-root ${dark ? 'dark' : ''}`}>
          {header}
          {noBle || (!s.connected && tab === 'face') ? disconnectedFace : wide ? wideBody : phoneBody}
          {wide || noBle ? null : <TabBar active={tab} disabled={s.otaRunning} bottom={insets.bottom} onChange={setTab} />}
          <ScanSheet open={scanOpen} onClose={() => setScanOpen(false)} />
          <ExpressionPicker open={pickerOpen} onClose={() => setPickerOpen(false)} />
          <SheetHost />
          <Toast bottom={insets.bottom} wide={wide} />
        </view>
      </LayoutContext.Provider>
    </ThemeContext.Provider>
  );
}
