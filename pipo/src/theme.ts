import { createContext, useContext } from '@lynx-js/react';

// SVG content can't read CSS variables, so icons and the mascot take colours
// from this JS copy of the tokens in app.css. Keep the two in sync.
const light = {
  paper: '#F1E8D9',
  card: '#FFFDF9',
  ink: '#2B171B',
  muted: '#76625D',
  plum: '#3F2129',
  plumInk: '#FBF4EC',
  lime: '#D4F24C',
  limeInk: '#1E2605',
  err: '#C8373C',
  mintStrong: '#1F8A5B',
  butter: '#E9862A',
  blossom: '#8A66E0',
  mint: '#1F8A5B',
  sky: '#3F86DA',
  track: '#E8DCCA',
};

const dark: typeof light = {
  ...light,
  paper: '#170E11',
  card: '#24181C',
  ink: '#FBF4EC',
  muted: '#B9A6A0',
  plum: '#4A2833',
  err: '#FF7A7E',
  butter: '#FFC46B',
  blossom: '#CDB9F6',
  mint: '#8FD8A8',
  sky: '#9CC6FA',
  track: '#3E2E33',
};

export type Palette = typeof light;
export type Accent = 'butter' | 'blossom' | 'mint' | 'sky';

export function palette(isDark: boolean): Palette {
  return isDark ? dark : light;
}

export const ThemeContext = createContext<{ dark: boolean; pal: Palette }>({ dark: false, pal: light });

export function useTheme() {
  return useContext(ThemeContext);
}
