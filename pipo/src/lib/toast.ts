import { haptic } from './native';
import { createReactiveStore } from './store';

export type ToastTone = 'info' | 'success' | 'error';

export const toastStore = createReactiveStore({
  message: '',
  tone: 'info' as ToastTone,
  id: 0,
});

let timer: ReturnType<typeof setTimeout> | null = null;
let nextId = 1;

export function showToast(message: string, tone: ToastTone = 'success', durationMs = 2400) {
  if (tone !== 'info') haptic(tone);
  if (timer) clearTimeout(timer);
  const t = toastStore.state;
  t.message = message;
  t.tone = tone;
  t.id = nextId++;
  timer = setTimeout(() => {
    t.message = '';
    timer = null;
  }, durationMs);
}
