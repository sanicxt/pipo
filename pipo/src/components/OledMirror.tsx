import { useEffect, useRef, useState } from '@lynx-js/react';
import { ChevronRight } from 'lucide-static';

import { framebufferSvg } from '../lib/face-art';
import { haptic } from '../lib/native';
import { OLED_H, OLED_W, PipoMirrorEngine, type MirrorConfig } from '../lib/oled-renderer';
import { useTheme } from '../theme';
import { Icon } from './ui/Icon';

const PINK = '#F6A8C6';
const SCREEN = '#0E1018';
const BLANK = framebufferSvg(new Uint8Array(OLED_W * OLED_H), PINK, SCREEN);

// One wake fade per connection, even when the mirror remounts on tab switches.
let animatedWokeToken = 0;

export interface MirrorProps {
  config: Omit<MirrorConfig, 'power'>;
  power: boolean;
  wokeAt: number;
  variant: 'bot' | 'strip';
  stripLabel?: string;
  onStripTap?: () => void;
  lastActionTrigger: { cmd: string; ts: number } | null;
  lastGesture: string;
  lastGestureTs: number;
  onLook?: (cmd: string, x: number, y: number) => void;
  onBlink?: () => void;
  onLongPress?: () => void;
}

const DIRS: Record<string, string> = {
  '-1,-1': 'nw',
  '0,-1': 'n',
  '1,-1': 'ne',
  '-1,0': 'w',
  '0,0': 'center',
  '1,0': 'e',
  '-1,1': 'sw',
  '0,1': 's',
  '1,1': 'se',
};

function quantize(nx: number, ny: number) {
  const qx = nx < -0.35 ? -1 : nx > 0.35 ? 1 : 0;
  const qy = ny < -0.35 ? -1 : ny > 0.35 ? 1 : 0;
  return { cmd: DIRS[`${qx},${qy}`] ?? 'center', qx, qy };
}

interface TouchLike {
  touches?: { x: number; y: number; pageX: number; pageY: number }[];
  changedTouches?: { x: number; y: number; pageX: number; pageY: number }[];
}

export function OledMirror(props: MirrorProps) {
  const { pal } = useTheme();
  const [content, setContent] = useState(BLANK);
  const [badge, setBadge] = useState('');
  const propsRef = useRef(props);
  propsRef.current = props;
  const localLook = useRef<{ x: number; y: number } | null>(null);
  const engineRef = useRef<PipoMirrorEngine | null>(null);

  // The engine and its frame loop live on the background thread; each frame
  // becomes one SVG string for the <svg> element.
  useEffect(() => {
    const engine = new PipoMirrorEngine();
    let last = Date.now();
    let fade = 1;
    let fadeStart = 0;
    let lastAction = 0;
    let wasPowered = false;

    let offFrames = 0;

    const tick = () => {
      const p = propsRef.current;
      const now = Date.now();
      // Off, the eyes close and then nothing moves: stop drawing until power
      // is back.
      offFrames = p.power ? 0 : offFrames + 1;
      if (offFrames > 75) {
        last = now;
        return;
      }
      const dt = Math.min(0.1, (now - last) / 1000);
      last = now;

      if (p.power && !wasPowered) {
        const token = p.wokeAt || 1;
        const elapsed = p.wokeAt ? now - p.wokeAt : 9999;
        if (animatedWokeToken !== token && elapsed < 700) {
          engine.wakeAnimate();
          fadeStart = now - elapsed;
          fade = elapsed / 700;
        } else {
          fade = 1;
        }
        animatedWokeToken = token;
      }
      if (!p.power && wasPowered) animatedWokeToken = 0;
      wasPowered = p.power;
      if (fade < 1) fade = Math.min(1, (now - fadeStart) / 700);

      if (p.lastActionTrigger && p.lastActionTrigger.ts !== lastAction) {
        lastAction = p.lastActionTrigger.ts;
        engine.triggerAction(p.lastActionTrigger.cmd);
      }

      const look = localLook.current ?? { x: p.config.lookX, y: p.config.lookY };
      engine.step(dt, {
        ...p.config,
        mouth: p.variant === 'strip' ? 'none' : p.config.mouth,
        lookX: look.x,
        lookY: look.y,
        power: p.power,
      });
      const alpha = p.power ? Math.max(0.15, fade) : 0.2;
      setContent(framebufferSvg(engine.fb.data, PINK, SCREEN, alpha));
    };
    const id = setInterval(tick, 40);
    engineRef.current = engine;
    return () => {
      clearInterval(id);
      engineRef.current = null;
    };
  }, []);

  // Show the latest gesture as a badge for two seconds.
  useEffect(() => {
    if (!props.lastGesture || !props.lastGestureTs) return;
    const age = Date.now() - props.lastGestureTs;
    if (age > 2000) return;
    setBadge(props.lastGesture);
    const t = setTimeout(() => setBadge(''), Math.max(100, 2000 - age));
    return () => clearTimeout(t);
  }, [props.lastGestureTs]);

  // Touch: drag to look, double-tap to blink, hold for all faces.
  const box = useRef({ w: 1, h: 1 });
  const touch = useRef({ x: 0, y: 0, dragging: false, lastTap: 0, lastDir: '' });
  const holdTimer = useRef<ReturnType<typeof setTimeout> | null>(null);

  const clearHold = () => {
    if (holdTimer.current) clearTimeout(holdTimer.current);
    holdTimer.current = null;
  };

  const onStart = (e: TouchLike) => {
    if (!props.power) return;
    const t = e.touches?.[0];
    if (!t) return;
    touch.current.x = t.x;
    touch.current.y = t.y;
    touch.current.dragging = false;
    clearHold();
    holdTimer.current = setTimeout(() => {
      holdTimer.current = null;
      if (!touch.current.dragging) {
        haptic('medium');
        propsRef.current.onLongPress?.();
      }
    }, 450);
  };

  const onMove = (e: TouchLike) => {
    if (!props.power) return;
    const t = e.touches?.[0];
    if (!t) return;
    const cur = touch.current;
    if (!cur.dragging && Math.hypot(t.x - cur.x, t.y - cur.y) > 8) {
      cur.dragging = true;
      clearHold();
    }
    if (!cur.dragging) return;
    const nx = Math.max(-1, Math.min(1, (t.x / box.current.w) * 2 - 1));
    const ny = Math.max(-1, Math.min(1, (t.y / box.current.h) * 2 - 1));
    localLook.current = { x: nx, y: ny };
    const { cmd, qx, qy } = quantize(nx, ny);
    if (cmd !== cur.lastDir) {
      cur.lastDir = cmd;
      haptic('light');
      propsRef.current.onLook?.(cmd, qx, qy);
    }
  };

  const onEnd = () => {
    clearHold();
    if (!props.power) return;
    const cur = touch.current;
    if (cur.dragging) {
      cur.dragging = false;
      cur.lastDir = '';
      localLook.current = null;
      return;
    }
    const now = Date.now();
    if (now - cur.lastTap < 320) {
      cur.lastTap = 0;
      engineRef.current?.triggerBlink();
      haptic('light');
      propsRef.current.onBlink?.();
    } else {
      cur.lastTap = now;
    }
  };

  if (props.variant === 'strip') {
    return (
      <view className="mirror-strip pressable" bindtap={props.onStripTap}>
        <view className="mirror-strip-screen">
          <svg content={content} style={{ width: '100%', height: '100%' }} />
        </view>
        <text className="t-small bold plum-ink grow" text-maxline="1" style={{ marginLeft: '12px' }}>
          {props.stripLabel ?? ''}
        </text>
        <view style={{ marginRight: '6px' }}>
          <Icon svg={ChevronRight} size={16} color={pal.plumInk} strokeWidth={2.2} />
        </view>
      </view>
    );
  }

  // Pipo's head: ear discs behind a gold cube, the live screen in its bezel.
  // The darker lips are separate shapes under the gold ones: Android draws a
  // one-sided border on a rounded box detached from the box.
  return (
    <view className="bot-hero">
      {(['left', 'right'] as const).map((side) => (
        <view key={side} className="bot-ear" style={{ [side]: '0px' }}>
          <view className="bot-ear-lip" />
          <view className="bot-ear-face">
            <view className="bot-ear-inner" />
          </view>
        </view>
      ))}
      <view className="bot-head">
        <view className="bot-head-face">
          <view className="bot-bezel">
            <view className="bot-screen">
              <svg content={content} style={{ width: '100%', height: '100%' }} />
              <view
                className="bot-touch"
                bindlayoutchange={(e: { detail: { width: number; height: number } }) => {
                  box.current = { w: e.detail.width || 1, h: e.detail.height || 1 };
                }}
                bindtouchstart={onStart}
                bindtouchmove={onMove}
                bindtouchend={onEnd}
                bindtouchcancel={onEnd}
              />
            </view>
            {badge ? (
              <view className="bot-badge">
                <text className="t-tiny bold" style={{ color: '#2B171B' }}>
                  {badge}
                </text>
              </view>
            ) : null}
          </view>
        </view>
        <view className="bot-button" />
      </view>
    </view>
  );
}
