import { createContext, useContext } from '@lynx-js/react';

/** Width (dp / CSS px) from which the app uses the two-column desktop layout. */
export const WIDE_MIN_WIDTH = 768;

export const LayoutContext = createContext<{ wide: boolean }>({ wide: false });

export function useLayout() {
  return useContext(LayoutContext);
}
