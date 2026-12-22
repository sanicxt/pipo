import { load, type Store } from '@tauri-apps/plugin-store';
import { isTauriRuntime } from './platform';

const STORE_FILE = 'pipo-settings.json';
export const THEME_KEY = 'pipo-theme';
export const LAST_DEVICE_KEY = 'pipo-last-device';
export const FAVORITE_EXPRESSIONS_KEY = 'pipo-fav-expressions';

export type ThemePreference = 'system' | 'light' | 'dark';

export interface SavedDevice {
  address: string;
  name: string;
}

let storePromise: Promise<Store | null> | null = null;

async function getStore(): Promise<Store | null> {
  if (!isTauriRuntime()) return null;
  if (!storePromise) {
    storePromise = load(STORE_FILE, { autoSave: true, defaults: {} }).catch(() => null);
  }
  return storePromise;
}

export async function getStoredValue<T>(key: string, fallback: T): Promise<T> {
  const store = await getStore();
  if (store) {
    try {
      const val = await store.get<T>(key);
      return val !== undefined && val !== null ? val : fallback;
    } catch {
      return fallback;
    }
  }
  if (typeof localStorage !== 'undefined') {
    try {
      const raw = localStorage.getItem(key);
      return raw ? (JSON.parse(raw) as T) : fallback;
    } catch {
      return fallback;
    }
  }
  return fallback;
}

export async function setStoredValue<T>(key: string, value: T): Promise<void> {
  const store = await getStore();
  if (store) {
    try {
      await store.set(key, value);
      await store.save();
      return;
    } catch {
      // fallback below
    }
  }
  if (typeof localStorage !== 'undefined') {
    try {
      localStorage.setItem(key, JSON.stringify(value));
    } catch {
      // ignore storage quota errors
    }
  }
}

export async function removeStoredValue(key: string): Promise<void> {
  const store = await getStore();
  if (store) {
    try {
      await store.delete(key);
      await store.save();
      return;
    } catch {
      // fallback below
    }
  }
  if (typeof localStorage !== 'undefined') {
    localStorage.removeItem(key);
  }
}
