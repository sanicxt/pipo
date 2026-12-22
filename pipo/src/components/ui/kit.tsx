import { runOnBackground, useEffect, useMainThreadRef, useRef, useState, type ReactNode } from '@lynx-js/react';
import type { MainThread } from '@lynx-js/types';
import { SliderIndicator, SliderRoot, SliderThumb, SliderTrack } from '@lynx-js/lynx-ui';
import { ChevronRight, X } from 'lucide-static';

import { useLayout } from '../../lib/layout';
import { haptic } from '../../lib/native';
import { useTheme, type Accent } from '../../theme';
import { Icon } from './Icon';

type Tap = () => void;

function tapper(onTap: Tap | undefined, disabled?: boolean, feel: 'light' | 'selection' | null = 'light') {
  return () => {
    if (disabled || !onTap) return;
    if (feel) haptic(feel);
    onTap();
  };
}

export function Card({
  tone,
  className = '',
  style,
  children,
}: {
  tone?: 'plum';
  className?: string;
  style?: Record<string, string>;
  children?: ReactNode;
}) {
  return (
    <view className={`card ${tone ?? ''} ${className}`} style={style}>
      {children}
    </view>
  );
}

/** A titled block on a page: heading outside the card, like a list title. */
export function Section({
  title,
  action,
  children,
  first,
}: {
  title?: string;
  action?: ReactNode;
  children?: ReactNode;
  first?: boolean;
}) {
  return (
    <view className="section" style={first ? { marginTop: '0px' } : undefined}>
      {title ? (
        <view className="section-head">
          <text className="t-section ink">{title}</text>
          {action}
        </view>
      ) : null}
      {children}
    </view>
  );
}

export function LinkButton({ label, onTap }: { label: string; onTap: Tap }) {
  const { pal } = useTheme();
  return (
    <view className="row pressable" bindtap={tapper(onTap)}>
      <text className="t-label ink">{label}</text>
      <Icon svg={ChevronRight} size={14} color={pal.ink} strokeWidth={2.4} />
    </view>
  );
}

export function PillButton({
  label,
  onTap,
  variant = 'primary',
  size,
  disabled,
  full,
  icon,
  className = '',
}: {
  label: string;
  onTap?: Tap;
  variant?: 'primary' | 'secondary' | 'light' | 'subtle' | 'danger';
  size?: 'sm';
  disabled?: boolean;
  full?: boolean;
  icon?: string;
  className?: string;
}) {
  const { pal } = useTheme();
  const iconColor =
    variant === 'primary' ? pal.limeInk : variant === 'light' ? '#2B171B' : variant === 'danger' ? pal.err : pal.ink;
  return (
    <view
      className={`pill pressable ${variant === 'primary' ? '' : variant} ${size ?? ''} ${disabled ? 'disabled' : ''} ${className}`}
      style={full ? { width: '100%' } : undefined}
      bindtap={tapper(onTap, disabled)}
    >
      {icon ? (
        <view style={{ marginRight: '8px' }}>
          <Icon svg={icon} size={18} color={iconColor} />
        </view>
      ) : null}
      <text className="pill-text">{label}</text>
    </view>
  );
}

export function IconButton({ icon, onTap, disabled }: { icon: string; onTap: Tap; disabled?: boolean }) {
  const { pal } = useTheme();
  return (
    <view className={`icon-btn pressable ${disabled ? 'disabled' : ''}`} bindtap={tapper(onTap, disabled)}>
      <Icon svg={icon} size={18} color={pal.ink} />
    </view>
  );
}

export function Toggle({
  on,
  onChange,
  disabled,
}: {
  on: boolean;
  onChange: (v: boolean) => void;
  disabled?: boolean;
}) {
  return (
    <view
      className={`toggle ${on ? 'on' : ''} ${disabled ? 'disabled' : ''}`}
      bindtap={tapper(() => onChange(!on), disabled, 'selection')}
    >
      <view className="toggle-knob" />
    </view>
  );
}

export interface SegOption<T> {
  value: T;
  label: string;
}

export function Segmented<T extends string | number>({
  options,
  value,
  onChange,
  disabled,
}: {
  options: SegOption<T>[];
  value: T;
  onChange: (v: T) => void;
  disabled?: boolean;
}) {
  return (
    <view className={`seg ${disabled ? 'disabled' : ''}`}>
      {options.map((o) => (
        <view
          key={String(o.value)}
          className={`seg-item ${o.value === value ? 'active' : ''}`}
          bindtap={tapper(() => o.value !== value && onChange(o.value), disabled, 'selection')}
        >
          <text className="seg-text">{o.label}</text>
        </view>
      ))}
    </view>
  );
}

export function SettingsGroup({ children }: { children?: ReactNode }) {
  return <view className="group">{children}</view>;
}

export function Divider() {
  return <view className="srow-divider" />;
}

export function SettingsRow({
  icon,
  tone = 'plum',
  title,
  subtitle,
  right,
  onTap,
  disabled,
  chevron,
}: {
  icon?: string;
  tone?: Accent | 'plum' | 'err';
  title: string;
  subtitle?: string;
  right?: ReactNode;
  onTap?: Tap;
  disabled?: boolean;
  chevron?: boolean;
}) {
  const { pal } = useTheme();
  const iconColor = tone === 'plum' ? pal.ink : tone === 'err' ? pal.err : pal[tone];
  return (
    <view
      className={`srow ${onTap ? 'pressable' : ''} ${disabled ? 'disabled' : ''}`}
      bindtap={tapper(onTap, disabled)}
    >
      {icon ? (
        <view className={`srow-icon tone-${tone}`}>
          <Icon svg={icon} size={18} color={iconColor} />
        </view>
      ) : null}
      <view className="col grow">
        <text className="t-body bold ink">{title}</text>
        {subtitle ? <text className="t-small muted">{subtitle}</text> : null}
      </view>
      {right ? <view style={{ marginLeft: '12px' }}>{right}</view> : null}
      {chevron ? (
        <view style={{ marginLeft: '8px' }}>
          <Icon svg={ChevronRight} size={18} color={pal.muted} />
        </view>
      ) : null}
    </view>
  );
}

export function Banner({ tone, message, onPlum }: { tone: 'error' | 'info'; message: string; onPlum?: boolean }) {
  const cls = tone === 'error' ? 'error' : onPlum ? 'info' : 'info-light';
  const color = tone === 'error' ? 'err' : onPlum ? 'plum-ink' : 'ink';
  return (
    <view className={`banner ${cls}`}>
      <text className={`t-small bold ${color}`}>{message}</text>
    </view>
  );
}

/**
 * A labelled slider over [min, max]. Shows the live value while dragging and
 * commits once on release, so one drag sends one BLE command.
 */
export function SliderRow({
  label,
  value,
  min,
  max,
  step = 1,
  format = (v) => String(v),
  onCommit,
  accent = 'butter',
  disabled,
}: {
  label: string;
  value: number;
  min: number;
  max: number;
  step?: number;
  format?: (v: number) => string;
  onCommit: (v: number) => void;
  accent?: Accent;
  disabled?: boolean;
}) {
  const { pal } = useTheme();
  const [live, setLive] = useState<number | null>(null);
  const span = max - min || 1;
  const toValue = (r: number) => {
    const raw = min + r * span;
    const snapped = Math.round(raw / step) * step;
    return Math.min(max, Math.max(min, Number(snapped.toFixed(4))));
  };
  const shown = live ?? value;
  return (
    <view className="col" style={{ paddingTop: '6px', paddingBottom: '6px' }}>
      <view className="row between" style={{ marginBottom: '4px' }}>
        <text className="t-label ink">{label}</text>
        <text className="t-label muted">{format(shown)}</text>
      </view>
      <SliderRoot
        className="slider-root"
        value={(value - min) / span}
        step={step / span}
        disabled={disabled}
        onValueChange={(r: number, source) => {
          if (source === 'drag') setLive(toValue(r));
        }}
        onValueCommit={(r: number) => {
          const v = toValue(r);
          setLive(null);
          if (v !== value) {
            haptic('selection');
            onCommit(v);
          }
        }}
      >
        <SliderTrack className="slider-track">
          <SliderIndicator className="slider-indicator" style={{ backgroundColor: pal[accent] }} />
          <SliderThumb>
            <view className="slider-thumb" />
          </SliderThumb>
        </SliderTrack>
      </SliderRoot>
    </view>
  );
}

/** Two-thumb slider for a [lo, hi] range of whole numbers. */
export function RangeRow({
  label,
  lo,
  hi,
  min,
  max,
  unit = '',
  onCommit,
  accent = 'butter',
  disabled,
}: {
  label: string;
  lo: number;
  hi: number;
  min: number;
  max: number;
  unit?: string;
  onCommit: (lo: number, hi: number) => void;
  accent?: Accent;
  disabled?: boolean;
}) {
  const { pal } = useTheme();
  const [live, setLive] = useState<[number, number] | null>(null);
  const span = max - min || 1;
  const toV = (r: number) => Math.round(min + r * span);
  const shown = live ?? [lo, hi];
  return (
    <view className="col" style={{ paddingTop: '6px', paddingBottom: '6px' }}>
      <view className="row between" style={{ marginBottom: '4px' }}>
        <text className="t-label ink">{label}</text>
        <text className="t-label muted">{`${shown[0]}–${shown[1]}${unit}`}</text>
      </view>
      <SliderRoot
        className="slider-root"
        value={[(lo - min) / span, (hi - min) / span] as const}
        step={1 / span}
        disabled={disabled}
        onValueChange={(r: readonly [number, number], source) => {
          if (source === 'drag') setLive([toV(r[0]), toV(r[1])]);
        }}
        onValueCommit={(r: readonly [number, number]) => {
          const a = toV(r[0]);
          const b = toV(r[1]);
          setLive(null);
          if (a !== lo || b !== hi) {
            haptic('selection');
            onCommit(a, b);
          }
        }}
      >
        <SliderTrack className="slider-track">
          <SliderIndicator className="slider-indicator" style={{ backgroundColor: pal[accent] }} />
          <SliderThumb index={0}>
            <view className="slider-thumb" />
          </SliderThumb>
          <SliderThumb index={1}>
            <view className="slider-thumb" />
          </SliderThumb>
        </SliderTrack>
      </SliderRoot>
    </view>
  );
}

export function Chip({ label, active, onTap }: { label: string; active: boolean; onTap: Tap }) {
  return (
    <view className={`chip pressable ${active ? 'active' : ''}`} bindtap={tapper(onTap, false, 'selection')}>
      <text className="chip-text">{label}</text>
    </view>
  );
}

/** Notice at the top of a sheet whose controls need a connection. */
export function OfflineNotice({ show }: { show: boolean }) {
  if (!show) return null;
  return (
    <view style={{ marginBottom: '12px' }}>
      <Banner tone="info" message="Connect to Pipo to change these." />
    </view>
  );
}

/**
 * Bottom sheet. Stays mounted through its exit animation, then unmounts.
 * Content scrolls inside; the backdrop closes it.
 */
// Sheets declared inside a tab would be clipped to its scroll-view and drawn
// under the tab bar, so every Sheet hands its tree to one <SheetHost> at the
// app root. The owner keeps its state and handlers; only the placement moves.
const sheetNodes = new Map<number, ReactNode>();
const sheetListeners = new Set<() => void>();
let nextSheetId = 1;

function publishSheet(id: number, node: ReactNode | null) {
  if (node == null) {
    if (!sheetNodes.has(id)) return;
    sheetNodes.delete(id);
  } else {
    sheetNodes.set(id, node);
  }
  sheetListeners.forEach((fn) => fn());
}

export function SheetHost() {
  const [, force] = useState(0);
  useEffect(() => {
    const fn = () => force((n) => n + 1);
    sheetListeners.add(fn);
    fn();
    return () => {
      sheetListeners.delete(fn);
    };
  }, []);
  // An empty host must not sit over the app and swallow taps.
  if (sheetNodes.size === 0) return null;
  return (
    <view className="sheet-host">
      {[...sheetNodes.entries()].map(([id, node]) => (
        <view key={id} className="sheet-slot">
          {node}
        </view>
      ))}
    </view>
  );
}

export function Sheet({
  open,
  onClose,
  title,
  description,
  children,
}: {
  open: boolean;
  onClose: () => void;
  title?: string;
  description?: string;
  children?: ReactNode;
}) {
  const { wide } = useLayout();
  const { pal } = useTheme();
  const [mounted, setMounted] = useState(open);
  const [closing, setClosing] = useState(false);
  // Bumped per open so a sheet reopened mid-close starts undragged.
  const [openId, setOpenId] = useState(0);
  const panelRef = useMainThreadRef<MainThread.Element | null>(null);
  const drag = useMainThreadRef({ y0: 0, y: 0, t: 0, v: 0, active: false });
  const dragClose = () => {
    haptic('light');
    onClose();
  };

  // Swipe down on the handle/header: the panel follows the finger on the main
  // thread, and a long enough drag or a flick closes the sheet.
  const onDragStart = (e: MainThread.TouchEvent) => {
    'main thread';
    const y = e.touches[0]?.clientY ?? 0;
    drag.current = { y0: y, y, t: Date.now(), v: 0, active: true };
    panelRef.current?.setStyleProperty('transition', 'none');
  };
  const onDragMove = (e: MainThread.TouchEvent) => {
    'main thread';
    const d = drag.current;
    if (!d.active) return;
    const y = e.touches[0]?.clientY ?? d.y;
    const now = Date.now();
    d.v = (y - d.y) / Math.max(1, now - d.t);
    d.y = y;
    d.t = now;
    const dy = y - d.y0;
    // Upward drags only give a little, like a rubber band.
    const shown = dy > 0 ? dy : dy / 6;
    panelRef.current?.setStyleProperty('transform', `translateY(${shown}px)`);
  };
  const onDragEnd = () => {
    'main thread';
    const d = drag.current;
    if (!d.active) return;
    d.active = false;
    const dy = d.y - d.y0;
    if (dy > 120 || (dy > 24 && d.v > 0.6)) {
      // Slide out from the finger right away; the close round-trips through
      // the background thread before the closing animation would start.
      panelRef.current?.setStyleProperties({
        transition: 'transform 220ms cubic-bezier(0.2, 0.7, 0.4, 1)',
        transform: 'translateY(110%)',
      });
      runOnBackground(dragClose)();
      return;
    }
    panelRef.current?.setStyleProperties({
      transition: 'transform 280ms cubic-bezier(0.22, 1, 0.36, 1)',
      transform: 'translateY(0px)',
    });
  };
  const timer = useRef<ReturnType<typeof setTimeout> | null>(null);
  const id = useRef(0);
  if (!id.current) id.current = nextSheetId++;

  useEffect(() => {
    if (timer.current) clearTimeout(timer.current);
    if (open) {
      setMounted(true);
      setClosing(false);
      setOpenId((n) => n + 1);
    } else if (mounted) {
      setClosing(true);
      timer.current = setTimeout(() => {
        setMounted(false);
        setClosing(false);
      }, 220);
    }
    return () => {
      if (timer.current) clearTimeout(timer.current);
    };
  }, [open]);

  const node = mounted ? (
    <view className={`sheet-layer ${wide ? 'sheet-wide' : ''} ${closing ? 'sheet-closing' : ''}`}>
      <view className="sheet-backdrop" bindtap={onClose} />
      <view className="sheet-panel-wrap">
        <view key={openId} className="sheet-panel" catchtap={() => {}} main-thread:ref={panelRef}>
          <view
            className="sheet-grab"
            main-thread:bindtouchstart={onDragStart}
            main-thread:bindtouchmove={onDragMove}
            main-thread:bindtouchend={onDragEnd}
            main-thread:bindtouchcancel={onDragEnd}
          >
            {wide ? <view style={{ height: '12px' }} /> : <view className="sheet-handle" />}
            {title || description ? (
              <view className="sheet-head">
                <view className="col grow" style={{ minWidth: '0px' }}>
                  {title ? <text className="t-title ink">{title}</text> : null}
                  {description ? (
                    <text className="t-small muted" style={{ marginTop: '2px' }}>
                      {description}
                    </text>
                  ) : null}
                </view>
                <view className="sheet-close pressable" bindtap={onClose}>
                  <Icon svg={X} size={16} color={pal.ink} />
                </view>
              </view>
            ) : null}
          </view>
          <scroll-view
            scroll-orientation="vertical"
            className="sheet-scroll"
            style={{ flexShrink: 1, minHeight: '0px' }}
          >
            <view style={{ padding: '12px 20px 40px 20px' }}>{children}</view>
          </scroll-view>
        </view>
      </view>
    </view>
  ) : null;

  // Re-publish on every render so the hosted tree tracks the owner's state.
  useEffect(() => {
    publishSheet(id.current, node);
  });
  useEffect(() => () => publishSheet(id.current, null), []);
  return null;
}

/**
 * Lynx inputs are uncontrolled: `value` only seeds the field. Change `seed`
 * to push a new value from outside (a picked network, a revealed password).
 */
export function TextField({
  label,
  value,
  seed = 0,
  onChange,
  placeholder,
  password,
  maxlength,
  disabled,
  trailing,
}: {
  label: string;
  value: string;
  seed?: number;
  onChange: (v: string) => void;
  placeholder?: string;
  password?: boolean;
  maxlength?: number;
  disabled?: boolean;
  trailing?: ReactNode;
}) {
  // Only the value at (re)seed time goes to the element, so typing never
  // round-trips through an attribute and moves the cursor. The web element
  // reads `value`, native Lynx reads `default-value`.
  const seeded = useRef({ seed, value });
  if (seeded.current.seed !== seed) seeded.current = { seed, value };
  const initial = { value: seeded.current.value } as Record<string, string>;
  return (
    <view className={`col field-wrap ${disabled ? 'disabled' : ''}`}>
      <text className="t-label muted" style={{ marginBottom: '6px' }}>
        {label}
      </text>
      <view className="field">
        <input
          key={`${seed}-${password ? 'p' : 't'}`}
          className="field-input"
          default-value={seeded.current.value}
          {...initial}
          placeholder={placeholder}
          type={password ? 'password' : 'text'}
          maxlength={maxlength}
          disabled={disabled}
          bindinput={(e) => onChange(String(e.detail.value ?? ''))}
        />
        {trailing ? <view style={{ marginLeft: '8px' }}>{trailing}</view> : null}
      </view>
    </view>
  );
}
