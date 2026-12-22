export type ToastTone = 'info' | 'success' | 'error';

export const toastState = $state<{
  message: string;
  tone: ToastTone;
  id: number;
}>({
  message: '',
  tone: 'info',
  id: 0,
});

let timer: ReturnType<typeof setTimeout> | null = null;
let nextId = 1;

export function showToast(message: string, tone: ToastTone = 'success', durationMs = 2400) {
  if (timer) {
    clearTimeout(timer);
    timer = null;
  }
  toastState.message = message;
  toastState.tone = tone;
  toastState.id = nextId++;
  timer = setTimeout(() => {
    toastState.message = '';
    timer = null;
  }, durationMs);
}

export function clearToast() {
  if (timer) {
    clearTimeout(timer);
    timer = null;
  }
  toastState.message = '';
}

