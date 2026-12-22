import { useState } from '@lynx-js/react';

import type { ActivityCategory, ActivityEntry } from '../lib/device';
import { Card, LinkButton, Section, Sheet } from './ui/kit';

const DOT: Record<ActivityCategory, string> = {
  face: 'bg-butter',
  moves: 'bg-blossom',
  clock: 'bg-mint-strong',
  device: 'bg-sky',
};

function hhmm(ts: number): string {
  const d = new Date(ts);
  return `${String(d.getHours()).padStart(2, '0')}:${String(d.getMinutes()).padStart(2, '0')}`;
}

function Rows({ entries }: { entries: ActivityEntry[] }) {
  return (
    <view className="col">
      {entries.map((e, i) => (
        <view key={e.id} className={`row ${i < 3 ? 'rise' : ''}`} style={{ paddingTop: i ? '10px' : '0px' }}>
          <view className={`dot ${DOT[e.category]}`} />
          <text className="t-tiny muted" style={{ marginLeft: '10px', width: '40px' }}>
            {hhmm(e.ts)}
          </text>
          <text className="t-small ink grow" text-maxline="1">
            {e.text}
          </text>
        </view>
      ))}
    </view>
  );
}

export function ActivityList({
  entries,
  title = 'Activity',
  limit = 4,
  filter,
  emptyText = 'Nothing happened yet.',
}: {
  entries: ActivityEntry[];
  title?: string;
  limit?: number;
  filter?: ActivityCategory;
  emptyText?: string;
}) {
  const [all, setAll] = useState(false);
  const list = filter ? entries.filter((e) => e.category === filter) : entries;
  return (
    <Section
      title={title}
      action={list.length > limit ? <LinkButton label="See all" onTap={() => setAll(true)} /> : undefined}
    >
      <Card>
        {list.length === 0 ? <text className="t-small muted">{emptyText}</text> : <Rows entries={list.slice(0, limit)} />}
      </Card>
      <Sheet open={all} onClose={() => setAll(false)} title="Activity log">
        <Card>
          {list.length === 0 ? <text className="t-small muted">{emptyText}</text> : <Rows entries={list} />}
        </Card>
      </Sheet>
    </Section>
  );
}
