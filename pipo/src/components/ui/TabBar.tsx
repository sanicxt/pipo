import { haptic } from '../../lib/native';
import { useTheme } from '../../theme';

export type TabId = 'face' | 'moves' | 'clock' | 'device';

const TABS: Array<{ id: TabId; label: string }> = [
  { id: 'face', label: 'Face' },
  { id: 'moves', label: 'Moves' },
  { id: 'clock', label: 'Clock' },
  { id: 'device', label: 'Device' },
];

// Custom 24px icons; the active one gets a soft fill so it reads without colour.
function tabIcon(id: TabId, active: boolean, color: string, card: string): string {
  const fill = active ? color : 'none';
  let body = '';
  if (id === 'face') {
    body =
      '<path d="M3.5 10.5v3M20.5 10.5v3"/>' +
      `<rect x="5" y="5" width="14" height="14" rx="4.5" fill="${fill}" fill-opacity="0.18"/>` +
      `<rect x="8.4" y="9.6" width="2.4" height="3.2" rx="0.9" fill="${color}" stroke="none"/>` +
      `<rect x="13.2" y="9.6" width="2.4" height="3.2" rx="0.9" fill="${color}" stroke="none"/>` +
      '<path d="M10.6 15.4c.8.5 2 .5 2.8 0"/>';
  } else if (id === 'moves') {
    body =
      `<rect x="7.5" y="4.5" width="9" height="15" rx="3.5" fill="${fill}" fill-opacity="0.18"/>` +
      '<path d="M10.5 15.5h3"/><path d="M4 9c-.9 1.8-.9 4.2 0 6M20 9c.9 1.8.9 4.2 0 6"/>';
  } else if (id === 'clock') {
    body =
      `<circle cx="12" cy="13" r="7" fill="${fill}" fill-opacity="0.18"/>` +
      '<path d="M12 9.8V13l2.2 1.5"/><path d="M4.3 6.6 6.6 4.5M19.7 6.6l-2.3-2.1"/><path d="M7.4 19.4 6.4 21M16.6 19.4l1 1.6"/>';
  } else {
    const knob = active ? color : card;
    body =
      '<path d="M4 7h16M4 12h16M4 17h16"/>' +
      `<circle cx="9" cy="7" r="2.3" fill="${knob}"/><circle cx="15.5" cy="12" r="2.3" fill="${knob}"/><circle cx="7.5" cy="17" r="2.3" fill="${knob}"/>`;
  }
  return `<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 24 24" fill="none" stroke="${color}" stroke-width="2.1" stroke-linecap="round" stroke-linejoin="round">${body}</svg>`;
}

export function TabBar({
  active,
  disabled,
  bottom,
  onChange,
}: {
  active: TabId;
  disabled?: boolean;
  bottom: number;
  onChange: (t: TabId) => void;
}) {
  const { pal } = useTheme();
  return (
    <view className="tabbar-wrap" style={{ paddingBottom: `${bottom + 14}px` }}>
      <view className={`tabbar ${disabled ? 'disabled' : ''}`}>
        {TABS.map((t) => {
          const on = t.id === active;
          return (
            <view
              key={t.id}
              className={`tab pressable ${on ? 'active' : ''}`}
              bindtap={() => {
                if (disabled || on) return;
                haptic('selection');
                onChange(t.id);
              }}
            >
              <svg
                content={tabIcon(t.id, on, on ? pal.plumInk : pal.muted, pal.card)}
                style={{ width: '22px', height: '22px' }}
              />
              {on ? <text className="tab-label rise">{t.label}</text> : null}
            </view>
          );
        })}
      </view>
    </view>
  );
}

/** Wide screens: the tabs sit in the header as labelled pills. */
export function TopNav({
  active,
  disabled,
  onChange,
}: {
  active: TabId;
  disabled?: boolean;
  onChange: (t: TabId) => void;
}) {
  const { pal } = useTheme();
  return (
    <view className={`topnav ${disabled ? 'disabled' : ''}`}>
      {TABS.map((t) => {
        const on = t.id === active;
        return (
          <view
            key={t.id}
            className={`tab topnav-tab pressable ${on ? 'active' : ''}`}
            bindtap={() => {
              if (disabled || on) return;
              haptic('selection');
              onChange(t.id);
            }}
          >
            <svg
              content={tabIcon(t.id, on, on ? pal.plumInk : pal.muted, pal.card)}
              style={{ width: '18px', height: '18px' }}
            />
            <text className={`tab-label ${on ? '' : 'tab-label-off'}`}>{t.label}</text>
          </view>
        );
      })}
    </view>
  );
}
