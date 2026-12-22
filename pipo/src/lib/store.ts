import { useEffect, useState } from '@lynx-js/react';

// Stand-in for Svelte's $state: a deep proxy that reports every write, so the
// device logic ported from the old app keeps mutating fields in place.
// Listeners are batched to one notification per microtask.
export function createReactiveStore<T extends object>(initial: T) {
  const listeners = new Set<() => void>();
  let version = 0;
  let queued = false;
  const proxies = new WeakMap<object, object>();

  const emit = () => {
    version++;
    if (queued) return;
    queued = true;
    void Promise.resolve().then(() => {
      queued = false;
      for (const l of listeners) l();
    });
  };

  const wrap = <O extends object>(obj: O): O => {
    const cached = proxies.get(obj);
    if (cached) return cached as O;
    const p = new Proxy(obj, {
      get(target, key, recv) {
        const v = Reflect.get(target, key, recv);
        // Plain nested objects become reactive too; arrays are always
        // replaced wholesale by the device code, so they stay raw.
        return v && typeof v === 'object' && !Array.isArray(v) ? wrap(v as object) : v;
      },
      set(target, key, value, recv) {
        const prev = Reflect.get(target, key, recv);
        const ok = Reflect.set(target, key, value, recv);
        if (prev !== value) emit();
        return ok;
      },
    });
    proxies.set(obj, p);
    return p;
  };

  return {
    state: wrap(initial),
    subscribe(fn: () => void) {
      listeners.add(fn);
      return () => {
        listeners.delete(fn);
      };
    },
    version: () => version,
  };
}

export type ReactiveStore<T extends object> = ReturnType<typeof createReactiveStore<T>>;

/** Re-render when the store changes; returns its (mutable) state. */
export function useStore<T extends object>(store: ReactiveStore<T>): T {
  const [, setV] = useState(0);
  useEffect(() => store.subscribe(() => setV(store.version())), [store]);
  return store.state;
}
