import { useMemo } from '@lynx-js/react';

import { BOT_BOX, botSvg, type BotVariant } from '../lib/face-art';

export function PipoBot({
  expression = 'neutral',
  mouth,
  variant = 'full',
  size = 120,
  width,
}: {
  expression?: string;
  mouth?: string;
  variant?: BotVariant;
  /** Width in px; height follows the variant's aspect ratio. */
  size?: number;
  /** Or a CSS width (e.g. '100%'); the aspect ratio keeps the height. */
  width?: string;
}) {
  const content = useMemo(() => botSvg(expression, variant, mouth), [expression, variant, mouth]);
  const ratio = BOT_BOX[variant].ratio;
  const style = width
    ? { width, aspectRatio: `${1 / ratio}` }
    : { width: `${size}px`, height: `${Math.round(size * ratio)}px` };
  return <svg content={content} style={style} />;
}
