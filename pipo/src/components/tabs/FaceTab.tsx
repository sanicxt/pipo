import { useMemo, useState } from '@lynx-js/react';
import { Shuffle, Wind } from 'lucide-static';

import {
  bleState,
  pipoStore,
  sendCommand,
  setCurrentExpression,
  setBreathingEnabled,
  setBreathingIntensity,
  setBreathingSpeed,
  setShuffleEnabled,
  setShuffleExprMax,
  setShuffleExprMin,
  setShuffleNeutralMax,
  setShuffleNeutralMin,
} from '../../lib/device';
import { cap } from '../../lib/format';
import { haptic } from '../../lib/native';
import { faceSvgPath } from '../../lib/oled-renderer';
import { useStore } from '../../lib/store';
import { showToast } from '../../lib/toast';
import { useTheme } from '../../theme';
import { ActivityList } from '../ActivityList';
import { PipoBot } from '../PipoBot';
import {
  Card,
  Chip,
  Divider,
  OfflineNotice,
  PillButton,
  RangeRow,
  Section,
  SettingsGroup,
  SettingsRow,
  Sheet,
  SliderRow,
  Toggle,
} from '../ui/kit';

type Cat = 'all' | 'warm' | 'calm' | 'playful' | 'intense';

export const EXPRESSIONS: Array<{ id: string; cat: Exclude<Cat, 'all'> }> = [
  { id: 'happy', cat: 'warm' },
  { id: 'joy', cat: 'warm' },
  { id: 'love', cat: 'warm' },
  { id: 'glee', cat: 'warm' },
  { id: 'sparkle', cat: 'warm' },
  { id: 'uwu', cat: 'warm' },
  { id: 'awe', cat: 'warm' },
  { id: 'neutral', cat: 'calm' },
  { id: 'serene', cat: 'calm' },
  { id: 'sleepy', cat: 'calm' },
  { id: 'focused', cat: 'calm' },
  { id: 'blank', cat: 'calm' },
  { id: 'unimpressed', cat: 'calm' },
  { id: 'curious', cat: 'playful' },
  { id: 'surprised', cat: 'playful' },
  { id: 'confused', cat: 'playful' },
  { id: 'squeeze', cat: 'playful' },
  { id: 'xd', cat: 'playful' },
  { id: 'skeptic', cat: 'playful' },
  { id: 'suspicious', cat: 'playful' },
  { id: 'squint', cat: 'playful' },
  { id: 'sad', cat: 'intense' },
  { id: 'angry', cat: 'intense' },
  { id: 'furious', cat: 'intense' },
  { id: 'frustrated', cat: 'intense' },
  { id: 'annoyed', cat: 'intense' },
  { id: 'worried', cat: 'intense' },
  { id: 'nervous', cat: 'intense' },
  { id: 'scared', cat: 'intense' },
  { id: 'knocked', cat: 'intense' },
];

const CATEGORIES: Array<{ id: Cat; label: string }> = [
  { id: 'all', label: 'All' },
  { id: 'warm', label: 'Warm' },
  { id: 'calm', label: 'Calm' },
  { id: 'playful', label: 'Playful' },
  { id: 'intense', label: 'Intense' },
];

const MOUTHS = [
  { id: 'smile', label: 'Smile' },
  { id: 'frown', label: 'Frown' },
  { id: 'open', label: 'Open' },
  { id: 'ooo', label: 'Ooh' },
  { id: 'flat', label: 'Flat' },
  { id: 'uwum', label: 'Uwu' },
  { id: 'xdm', label: 'XD' },
  { id: 'smirk', label: 'Smirk' },
  { id: 'zigzag', label: 'Zigzag' },
  { id: 'bigo', label: 'Big O' },
  { id: 'grin', label: 'Grin' },
  { id: 'pout', label: 'Pout' },
  { id: 'wavy', label: 'Wavy' },
  { id: 'blep', label: 'Blep' },
  { id: 'grit', label: 'Grit' },
];

const MOUTH_ANIMS = [
  { id: 'talk', label: 'Talk' },
  { id: 'chew', label: 'Chew' },
  { id: 'wobble', label: 'Wobble' },
];

// Small glyphs in the engine's own style: rounded-square eyes, closed eyes as bars.
function actionGlyph(kind: string, color: string): string {
  const open = (x: number) => `<rect x="${x}" y="7" width="7" height="9" rx="2.2" fill="${color}"/>`;
  const shut = (x: number) => `<rect x="${x}" y="10.5" width="7" height="2.6" rx="1.3" fill="${color}"/>`;
  let body = '';
  if (kind === 'laugh') {
    body = `<path d="M4 13 L7.5 8.5 L11 13 M13 13 L16.5 8.5 L20 13" fill="none" stroke="${color}" stroke-width="2.4" stroke-linecap="round" stroke-linejoin="round"/>`;
  } else {
    body += kind === 'blink' || kind === 'winkl' ? shut(4) : open(4);
    body += kind === 'blink' || kind === 'winkr' ? shut(13) : open(13);
    if (kind === 'cry') {
      body += `<path d="M7.5 17.5 C6.3 19.2 6 19.8 6 20.4 a1.5 1.5 0 0 0 3 0 c0-.6-.3-1.2-1.5-2.9z" fill="${color}"/>`;
    }
  }
  return `<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 24 24">${body}</svg>`;
}

const ACTIONS = [
  { cmd: 'blink', label: 'Blink', glyph: 'blink' },
  { cmd: 'wink', label: 'Wink L', glyph: 'winkl' },
  { cmd: 'winkr', label: 'Wink R', glyph: 'winkr' },
  { cmd: 'laugh', label: 'Laugh', glyph: 'laugh' },
  { cmd: 'cry', label: 'Cry', glyph: 'cry' },
];

// Each mouth icon is the engine's own mouth outline, framed on its bounding box.
const mouthIconCache = new Map<string, string>();
function mouthIcon(id: string, color: string): string {
  const key = `${id}|${color}`;
  let svg = mouthIconCache.get(key);
  if (!svg) {
    const d = faceSvgPath('neutral', id).mouth;
    const nums = (d.match(/-?\d+(?:\.\d+)?/g) ?? []).map(Number);
    const xs = nums.filter((_, i) => i % 2 === 0);
    const ys = nums.filter((_, i) => i % 2 === 1);
    const cx = (Math.min(...xs) + Math.max(...xs)) / 2;
    const cy = (Math.min(...ys) + Math.max(...ys)) / 2;
    svg = `<svg xmlns="http://www.w3.org/2000/svg" viewBox="${cx - 13} ${cy - 8} 26 16"><path d="${d}" fill="${color}"/></svg>`;
    mouthIconCache.set(key, svg);
  }
  return svg;
}

export async function showExpression(expr: string) {
  haptic('pop');
  if (bleState.connected) await sendCommand(expr);
  else setCurrentExpression(expr);
}

export function ExpressionPicker({ open, onClose }: { open: boolean; onClose: () => void }) {
  const s = useStore(pipoStore);
  const [cat, setCat] = useState<Cat>('all');
  const items = cat === 'all' ? EXPRESSIONS : EXPRESSIONS.filter((e) => e.cat === cat);
  return (
    <Sheet
      open={open}
      onClose={onClose}
      title="All expressions"
      description={
        s.connected ? 'Tap an expression to show it on Pipo right away.' : 'Tap to preview locally. Connect to send live.'
      }
    >
      <scroll-view scroll-orientation="horizontal" style={{ width: '100%', height: '40px', marginBottom: '8px' }}>
        <view className="row">
          {CATEGORIES.map((c) => (
            <Chip key={c.id} label={c.label} active={cat === c.id} onTap={() => setCat(c.id)} />
          ))}
        </view>
      </scroll-view>
      <view className="grid">
        {items.map((e) => (
          <view key={e.id} className="cell" style={{ width: '33.33%' }}>
            <ExpressionTile
              id={e.id}
              active={s.currentExpression === e.id}
              onTap={() => {
                void showExpression(e.id);
                onClose();
              }}
            />
          </view>
        ))}
      </view>
    </Sheet>
  );
}

export function ExpressionTile({ id, active, onTap }: { id: string; active: boolean; onTap: () => void }) {
  return (
    <view className={`tile pressable ${active ? 'active' : ''}`} bindtap={onTap}>
      <PipoBot variant="screen" expression={id} width="100%" />
      <text className={`t-label ${active ? 'plum-ink' : 'ink'}`} text-maxline="1" style={{ marginTop: '8px' }}>
        {cap(id)}
      </text>
    </view>
  );
}

export function FaceTab() {
  const s = useStore(pipoStore);
  const { pal } = useTheme();
  const [breathOpen, setBreathOpen] = useState(false);
  const [shuffleOpen, setShuffleOpen] = useState(false);
  const [animMs, setAnimMs] = useState(1000);
  const glyphs = useMemo(() => Object.fromEntries(ACTIONS.map((a) => [a.glyph, actionGlyph(a.glyph, '#2B171B')])), []);

  const toggleBreathing = async (next: boolean) => {
    setBreathingEnabled(next);
    if (bleState.connected) {
      await sendCommand(`br=${next ? 1 : 0}`);
      showToast(next ? 'Breathing on' : 'Breathing off', 'info');
    }
  };
  const toggleShuffle = async (next: boolean) => {
    setShuffleEnabled(next);
    if (bleState.connected) {
      await sendCommand(`shuffle:${next ? 'on' : 'off'}`);
      showToast(next ? 'Shuffle moods on' : 'Shuffle moods off', 'info');
    }
  };
  const pickMouth = async (m: string) => {
    haptic('light');
    if (bleState.connected) await sendCommand(m);
    else bleState.currentMouth = m;
  };

  return (
    <view className="col">
      <Section title="Quick actions">
        <Card>
          <view className="row between">
            {ACTIONS.map((a) => (
              <view
                key={a.cmd}
                className={`col pressable ${s.connected ? '' : 'disabled'}`}
                style={{ alignItems: 'center' }}
                bindtap={() => {
                  if (!s.connected) return;
                  haptic('light');
                  void sendCommand(a.cmd);
                }}
              >
                <view className="action-dot">
                  <svg content={glyphs[a.glyph]} style={{ width: '24px', height: '24px' }} />
                </view>
                <text className="t-tiny bold ink" style={{ marginTop: '6px' }}>
                  {a.label}
                </text>
              </view>
            ))}
          </view>
        </Card>
      </Section>

      <Section title="Mouth">
        <Card>
          <view className="grid">
            {MOUTHS.map((m) => {
              const active = s.currentMouth === m.id;
              return (
                <view key={m.id} className="cell" style={{ width: '20%' }}>
                  <view className={`mouth-tile pressable ${active ? 'active' : ''}`} bindtap={() => void pickMouth(m.id)}>
                    <svg
                      content={mouthIcon(m.id, active ? pal.plumInk : pal.ink)}
                      style={{ width: '32px', height: '20px' }}
                    />
                    <text
                      className={`t-tiny bold ${active ? 'plum-ink' : 'ink'}`}
                      style={{ marginTop: '6px' }}
                    >
                      {m.label}
                    </text>
                  </view>
                </view>
              );
            })}
          </view>
          <text className="t-body bold ink" style={{ marginTop: '20px', marginBottom: '10px' }}>
            Animate
          </text>
          <view className="row">
            {MOUTH_ANIMS.map((a, i) => (
              <view key={a.id} className="grow" style={{ marginLeft: i ? '8px' : '0px' }}>
                <PillButton
                  label={a.label}
                  variant="subtle"
                  size="sm"
                  full
                  disabled={!s.connected}
                  onTap={() => void sendCommand(`${a.id} ${animMs}`)}
                />
              </view>
            ))}
          </view>
          <view style={{ marginTop: '12px' }}>
            <SliderRow
              label="Animation length"
              value={animMs}
              min={500}
              max={5000}
              step={250}
              format={(v) => `${(v / 1000).toFixed(1)} s`}
              disabled={!s.connected}
              onCommit={setAnimMs}
            />
          </view>
        </Card>
      </Section>

      <Section title="Idle motion">
        <SettingsGroup>
          <SettingsRow
            icon={Wind}
            tone="butter"
            title="Breathing"
            subtitle={
              s.breathingEnabled
                ? `${Math.round(s.breathingIntensity * 100)}% depth · ${(1 / Math.max(0.1, s.breathingSpeed)).toFixed(1)} s cycle`
                : 'Off'
            }
            onTap={() => setBreathOpen(true)}
            right={<Toggle on={s.breathingEnabled} disabled={!s.connected} onChange={(v) => void toggleBreathing(v)} />}
          />
          <Divider />
          <SettingsRow
            icon={Shuffle}
            tone="butter"
            title="Shuffle moods"
            subtitle={
              s.shuffleEnabled
                ? `Hold ${s.shuffleExprMin}–${s.shuffleExprMax} s · Rest ${s.shuffleNeutralMin}–${s.shuffleNeutralMax} s`
                : 'Off'
            }
            onTap={() => setShuffleOpen(true)}
            right={<Toggle on={s.shuffleEnabled} disabled={!s.connected} onChange={(v) => void toggleShuffle(v)} />}
          />
        </SettingsGroup>
      </Section>

      <ActivityList entries={s.activityLog} limit={4} />

      <Sheet
        open={breathOpen}
        onClose={() => setBreathOpen(false)}
        title="Breathing"
        description="Subtle living motion while Pipo rests."
      >
        <OfflineNotice show={!s.connected} />
        <Card>
          <view className="row between">
            <view className="col grow">
              <text className="t-body bold ink">Enable breathing</text>
              <text className="t-small muted">Gently pulse eye height when idle</text>
            </view>
            <Toggle on={s.breathingEnabled} disabled={!s.connected} onChange={(v) => void toggleBreathing(v)} />
          </view>
          <view style={{ marginTop: '12px' }}>
            <SliderRow
              label="Depth"
              value={s.breathingIntensity}
              min={0.02}
              max={0.2}
              step={0.01}
              format={(v) => `${Math.round(v * 100)}%`}
              disabled={!s.connected || !s.breathingEnabled}
              onCommit={(v) => {
                setBreathingIntensity(v);
                void sendCommand(`bri=${v.toFixed(2)}`);
              }}
            />
            <SliderRow
              label="Pace"
              value={s.breathingSpeed}
              min={0.1}
              max={1}
              step={0.05}
              format={(v) => `${(1 / Math.max(0.1, v)).toFixed(1)} s`}
              disabled={!s.connected || !s.breathingEnabled}
              onCommit={(v) => {
                setBreathingSpeed(v);
                void sendCommand(`brs=${v.toFixed(2)}`);
              }}
            />
          </view>
        </Card>
      </Sheet>

      <Sheet
        open={shuffleOpen}
        onClose={() => setShuffleOpen(false)}
        title="Shuffle moods"
        description="Cycle through expressions automatically."
      >
        <OfflineNotice show={!s.connected} />
        <Card>
          <view className="row between">
            <view className="col grow">
              <text className="t-body bold ink">Enable shuffle</text>
              <text className="t-small muted">Switch moods while Pipo is idle</text>
            </view>
            <Toggle on={s.shuffleEnabled} disabled={!s.connected} onChange={(v) => void toggleShuffle(v)} />
          </view>
          <view style={{ marginTop: '12px' }}>
            <RangeRow
              label="Hold each mood"
              lo={s.shuffleExprMin}
              hi={s.shuffleExprMax}
              min={1}
              max={15}
              unit=" s"
              disabled={!s.connected || !s.shuffleEnabled}
              onCommit={(lo, hi) => {
                setShuffleExprMin(lo);
                setShuffleExprMax(hi);
                void sendCommand(`shuffle:expr=${lo}-${hi}`);
              }}
            />
            <RangeRow
              label="Rest between moods"
              lo={s.shuffleNeutralMin}
              hi={s.shuffleNeutralMax}
              min={1}
              max={15}
              unit=" s"
              disabled={!s.connected || !s.shuffleEnabled}
              onCommit={(lo, hi) => {
                setShuffleNeutralMin(lo);
                setShuffleNeutralMax(hi);
                void sendCommand(`shuffle:neutral=${lo}-${hi}`);
              }}
            />
          </view>
        </Card>
      </Sheet>
    </view>
  );
}
