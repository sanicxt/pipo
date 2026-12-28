import { useEffect, useState } from '@lynx-js/react';
import { Check, Clock, Moon } from 'lucide-static';

import {
  bleState,
  getHostInfo,
  pipoStore,
  sendCommand,
  setClock24Hour,
  setClockEnabled,
  setSettingsSo,
  setSettingsSt,
} from '../../lib/device';
import { useStore } from '../../lib/store';
import { showToast } from '../../lib/toast';
import { Card, Divider, PillButton, Section, Segmented, SettingsGroup, SettingsRow, Toggle } from '../ui/kit';
import { Icon } from '../ui/Icon';

const pad2 = (v: number) => String(v).padStart(2, '0');

function formatTime(date: Date, use24: boolean) {
  let hh = date.getHours();
  let period = '';
  if (!use24) {
    period = hh >= 12 ? 'PM' : 'AM';
    hh = hh % 12 || 12;
  }
  return { time: `${use24 ? pad2(hh) : hh}:${pad2(date.getMinutes())}`, period };
}

function formatDeviceClock(totalSec: number, use24: boolean): string {
  const sec = ((totalSec % 86400) + 86400) % 86400;
  let hh = Math.floor(sec / 3600);
  const mm = Math.floor((sec % 3600) / 60);
  let period = '';
  if (!use24) {
    period = hh >= 12 ? ' PM' : ' AM';
    hh = hh % 12 || 12;
  }
  return `${use24 ? pad2(hh) : hh}:${pad2(mm)}${period}`;
}

const BASE_SLEEP = [0, 5, 15, 30, 60];
const BASE_SCREEN_OFF = [0, 1, 2, 5, 10];

export function ClockTab() {
  const s = useStore(pipoStore);
  const [now, setNow] = useState(() => new Date());
  const [syncing, setSyncing] = useState(false);
  const [sleeping, setSleeping] = useState(false);

  useEffect(() => {
    const id = setInterval(() => setNow(new Date()), 1000);
    return () => clearInterval(id);
  }, []);

  const props = s.hardware.props;
  const canDeepSleep = !props || (props.touch_pin >= 0 && props.power_rail_pin >= 0);

  // A value set elsewhere gets its own option so the control never shows nothing selected.
  const sleepPresets = (BASE_SLEEP.includes(s.settings.st) ? BASE_SLEEP : [...BASE_SLEEP, s.settings.st].sort((a, b) => a - b)).map(
    (value) => ({ value, label: value === 0 ? 'Off' : `${value} min` }),
  );

  const screenOffPresets = (
    BASE_SCREEN_OFF.includes(s.settings.so) ? BASE_SCREEN_OFF : [...BASE_SCREEN_OFF, s.settings.so].sort((a, b) => a - b)
  ).map((value) => ({ value, label: value === 0 ? 'Never' : `${value} min` }));

  const pipoSeconds = s.clockSeconds + Math.max(0, Math.floor((now.getTime() - s.clockSecondsAt) / 1000));
  let drift: number | null = null;
  if (s.connected) {
    const localSec = now.getHours() * 3600 + now.getMinutes() * 60 + now.getSeconds();
    const devSec = pipoSeconds % 86400;
    let diff = Math.abs(localSec - devSec);
    if (diff > 43200) diff = 86400 - diff;
    drift = Math.round(diff / 60);
  }

  const formatted = formatTime(now, s.clock24Hour);
  const here = getHostInfo()?.platform === 'android' ? 'This phone' : 'This device';

  const syncNow = async () => {
    if (!bleState.connected) return;
    setSyncing(true);
    try {
      await sendCommand(`clock:sync=${Date.now()},${new Date().getTimezoneOffset()}`);
      showToast('Clock synced');
    } finally {
      setSyncing(false);
    }
  };

  const toggleClock = async (next: boolean) => {
    setClockEnabled(next);
    if (bleState.connected) {
      await sendCommand(next ? 'clock:on' : 'clock:off');
      showToast(next ? 'Clock shown on OLED' : 'Clock hidden', 'info');
    }
  };

  const setFormat = async (use24: boolean) => {
    setClock24Hour(use24);
    if (bleState.connected) {
      await sendCommand(`clock:fmt=${use24 ? '24' : '12'}`);
      showToast(use24 ? '24-hour format' : '12-hour format', 'info');
    }
  };

  const setSleep = async (minutes: number) => {
    setSettingsSt(minutes);
    if (bleState.connected) {
      await sendCommand(`set:st=${minutes}`);
      showToast(minutes === 0 ? 'Sleep timer off' : `Sleep after ${minutes} min`, 'info');
    }
  };

  const setScreenOff = async (minutes: number) => {
    setSettingsSo(minutes);
    if (bleState.connected) {
      await sendCommand(`set:so=${minutes}`);
      showToast(minutes === 0 ? 'Screen stays on' : `Screen off after ${minutes} min`, 'info');
    }
  };

  const sleepNow = async () => {
    if (!bleState.connected || sleeping) return;
    if (!canDeepSleep) {
      showToast('Deep sleep needs a touch pin and power rail', 'error');
      return;
    }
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

  const inSync = drift !== null && drift <= 1;

  return (
    <view className="col">
      <view className="card plum rise" style={{ marginTop: '4px' }}>
        {/* The badge gets its own row: beside the time it squeezed "12:29:30 AM"
            until each piece wrapped. */}
        <view className="row between" style={{ alignItems: 'center' }}>
          <text className="t-label plum-muted">Right now</text>
          {drift !== null ? (
            <view className={`badge ${inSync ? 'bg-lime' : 'bg-butter'}`}>
              <Icon svg={inSync ? Check : Clock} size={14} color={inSync ? '#1B2A0E' : '#2B171B'} />
              <text className={`t-tiny bold ${inSync ? 'lime-ink' : 'on-light'}`} style={{ marginLeft: '4px' }}>
                {inSync ? 'In sync' : `${drift} min off`}
              </text>
            </view>
          ) : null}
        </view>
        <view className="row" style={{ alignItems: 'flex-end', marginTop: '6px' }}>
          <text className="t-num-xl plum-ink" style={{ flexShrink: 0 }} text-maxline="1">
            {formatted.time}
          </text>
          <text className="t-title plum-muted" style={{ marginBottom: '8px', marginLeft: '4px', flexShrink: 0 }}>
            {`:${pad2(now.getSeconds())}`}
          </text>
          {formatted.period ? (
            <text className="t-title plum-muted" style={{ marginBottom: '8px', marginLeft: '6px', flexShrink: 0 }}>
              {formatted.period}
            </text>
          ) : null}
        </view>
        <text className="t-small plum-muted" style={{ marginTop: '4px' }}>
          {s.connected
            ? `${here} ${formatted.time}${formatted.period ? ` ${formatted.period}` : ''} · Pipo ${formatDeviceClock(pipoSeconds % 86400, s.clock24Hour)}`
            : "Disconnected · Connect to sync Pipo's clock"}
        </text>
        <view style={{ marginTop: '20px' }}>
          <PillButton
            label={syncing ? 'Syncing…' : 'Sync now'}
            variant="light"
            full
            disabled={!s.connected || syncing}
            onTap={() => void syncNow()}
          />
        </view>
      </view>

      <Section title="Display">
        <SettingsGroup>
          <SettingsRow
            icon={Clock}
            tone="mint"
            title="Show clock on OLED"
            subtitle="Display time while Pipo rests"
            right={<Toggle on={s.clockEnabled} disabled={!s.connected} onChange={(v) => void toggleClock(v)} />}
          />
          <Divider />
          <view style={{ padding: '16px 20px' }}>
            <text className="t-body bold ink" style={{ marginBottom: '12px' }}>
              Time format
            </text>
            <Segmented
              options={[
                { value: '12', label: '12-hour' },
                { value: '24', label: '24-hour' },
              ]}
              value={s.clock24Hour ? '24' : '12'}
              disabled={!s.connected}
              onChange={(v) => void setFormat(v === '24')}
            />
          </view>
        </SettingsGroup>
      </Section>

      <Section title="Sleep">
        <Card>
          <text className="t-body bold ink">Screen off</text>
          <text className="t-small muted" style={{ marginBottom: '12px' }}>
            Turns the screen and motion sensor off after this long untouched. Bluetooth stays on, so
            notifications still light it up. Tap Pipo's head to wake it.
          </text>
          <Segmented
            options={screenOffPresets}
            value={s.settings.so}
            disabled={!s.connected}
            onChange={(v) => void setScreenOff(v)}
          />
        </Card>
        <Card style={{ marginTop: '12px' }}>
          <text className="t-body bold ink">Auto-sleep</text>
          <text className="t-small muted" style={{ marginBottom: '12px' }}>
            Deep sleep after this long without activity, to save battery. Tap Pipo's head to wake.
          </text>
          <Segmented
            options={sleepPresets}
            value={s.settings.st}
            disabled={!s.connected || !canDeepSleep}
            onChange={(v) => void setSleep(v)}
          />
          <view style={{ marginTop: '16px' }}>
            <PillButton
              label={sleeping ? 'Putting Pipo to sleep…' : 'Sleep now'}
              icon={Moon}
              variant="subtle"
              full
              disabled={!s.connected || sleeping || !canDeepSleep}
              onTap={() => void sleepNow()}
            />
          </view>
          {s.connected && !canDeepSleep ? (
            <text className="t-small muted" style={{ marginTop: '8px' }}>
              Deep sleep requires a touch wake pin and switched power rail on this board.
            </text>
          ) : null}
        </Card>
      </Section>
    </view>
  );
}
