import { useMemo } from '@lynx-js/react';

import { pipoStore } from '../lib/device';
import { BOT_BOX, botSvg, type BotVariant } from '../lib/face-art';
import { useStore } from '../lib/store';

export function PipoBot({
  expression = 'neutral',
  mouth,
  eyes,
  variant = 'full',
  size = 120,
  width,
}: {
  expression?: string;
  mouth?: string;
  /** Eye style; Pipo's own by default. */
  eyes?: number;
  variant?: BotVariant;
  /** Width in px; height follows the variant's aspect ratio. */
  size?: number;
  /** Or a CSS width (e.g. '100%'); the aspect ratio keeps the height. */
  width?: string;
}) {
  const own = useStore(pipoStore).settings.ep;
  const eyeStyle = eyes ?? own;
  const content = useMemo(
    () => botSvg(expression, variant, mouth, eyeStyle),
    [expression, variant, mouth, eyeStyle],
  );
  const ratio = BOT_BOX[variant].ratio;
  const style = width
    ? { width, aspectRatio: `${1 / ratio}` }
    : { width: `${size}px`, height: `${Math.round(size * ratio)}px` };
  return <svg content={content} style={style} />;
}
