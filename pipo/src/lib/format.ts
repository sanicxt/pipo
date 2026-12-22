export function cap(s: string): string {
  if (!s) return s;
  if (s.toLowerCase() === 'xd') return 'XD';
  return s.charAt(0).toUpperCase() + s.slice(1);
}

export function timeAgo(ts: number, now = Date.now()): string {
  const s = Math.max(0, Math.round((now - ts) / 1000));
  if (s < 10) return 'just now';
  if (s < 60) return `${s}s ago`;
  const m = Math.round(s / 60);
  if (m < 60) return `${m}m ago`;
  return `${Math.round(m / 60)}h ago`;
}
