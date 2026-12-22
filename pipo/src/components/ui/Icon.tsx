import { useMemo } from '@lynx-js/react';

interface Props {
  /** A lucide-static SVG string (or any SVG using currentColor). */
  svg: string;
  size?: number;
  color: string;
  strokeWidth?: number;
  className?: string;
}

const cache = new Map<string, string>();

// <svg content> on the web can't resolve currentColor from CSS, so the colour
// is baked into the markup. Results are cached: icons re-render constantly.
function colourise(svg: string, color: string, strokeWidth: number): string {
  const key = `${color}|${strokeWidth}|${svg}`;
  let out = cache.get(key);
  if (!out) {
    out = svg
      .replace(/currentColor/g, color)
      .replace(/stroke-width="[\d.]+"/, `stroke-width="${strokeWidth}"`)
      .replace(/\sclass="[^"]*"/, '');
    cache.set(key, out);
  }
  return out;
}

export function Icon({ svg, size = 20, color, strokeWidth = 2, className }: Props) {
  const content = useMemo(() => colourise(svg, color, strokeWidth), [svg, color, strokeWidth]);
  return <svg className={className} content={content} style={{ width: `${size}px`, height: `${size}px` }} />;
}
