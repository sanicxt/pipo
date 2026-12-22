declare module '@lynx-js/types' {
  // eslint-disable-next-line @typescript-eslint/no-empty-object-type
  interface GlobalProps {
    /** System bar insets in dp, set by the Android host. */
    statusBarHeight?: number;
    navBarHeight?: number;
    /** Viewport width in dp / CSS px, set by both hosts; 'pipo:viewport' updates it. */
    viewportWidth?: number;
  }
}

/** package.json version, injected at build time. */
declare global {
  const __APP_VERSION__: string;
  /** Developer tools (gesture readout); set by `PIPO_DEV=1`, off in releases. */
  const __PIPO_DEV__: boolean;
}

// This export makes the file a module
export {};
