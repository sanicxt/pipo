import { backOut, cubicOut } from 'svelte/easing';
import type { TransitionConfig } from 'svelte/transition';

// Svelte transitions run in JS, so the CSS reduced-motion rule in app.css
// doesn't reach them. Each helper collapses to an instant change instead.
function reduced(): boolean {
  return typeof window !== 'undefined' && window.matchMedia('(prefers-reduced-motion: reduce)').matches;
}

interface RiseParams {
  delay?: number;
  duration?: number;
  y?: number;
}

/** Fade in while settling up into place: content entering a page or list. */
export function rise(_node: Element, { delay = 0, duration = 320, y = 14 }: RiseParams = {}): TransitionConfig {
  if (reduced()) return { duration: 0 };
  return {
    delay,
    duration,
    easing: cubicOut,
    css: (t, u) => `opacity: ${t}; transform: translateY(${u * y}px);`,
  };
}

/** Scale up from slightly small with a little overshoot: badges and toasts. */
export function pop(_node: Element, { delay = 0, duration = 260 }: { delay?: number; duration?: number } = {}): TransitionConfig {
  if (reduced()) return { duration: 0 };
  return {
    delay,
    duration,
    easing: backOut,
    css: (t) => `opacity: ${Math.min(1, t * 1.6)}; transform: scale(${0.85 + 0.15 * t});`,
  };
}

/** Stagger for the nth item in a group, capped so long lists don't drag. */
export function stagger(i: number, step = 40, max = 6): number {
  return Math.min(i, max) * step;
}
