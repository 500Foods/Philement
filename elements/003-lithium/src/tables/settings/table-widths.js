/**
 * Named table widths at 100% navigator zoom.
 *
 * Narrow fits one navigator group, Compact two, Normal three, Wide four.
 * The step is one 150px group plus the 4px wrap gap, with the navigator's
 * horizontal padding on the narrow end. Table Navigators zoom multiplies
 * these so the wrap count stays put. A dragged pixel width is not a mode
 * and is left alone.
 *
 * The same bases are the CSS variables in src/styles/base.css.
 */

export const NAVIGATOR_ZOOM_VAR = '--li-zoom-table-navigators';

export const TABLE_WIDTH_BASE = {
  narrow: 160,
  compact: 314,
  normal: 468,
  wide: 622,
};

/** Column-manager popup, 4px wider than the panel for its border. */
export const TABLE_POPUP_WIDTH_BASE = {
  narrow: 164,
  compact: 318,
  normal: 472,
  wide: 626,
};

/**
 * Inline width that follows the navigator zoom.
 * @param {string} mode
 * @param {Record<string, number>} [bases]
 * @returns {string} Empty when the mode is not a named width
 */
export function tableWidthCss(mode, bases = TABLE_WIDTH_BASE) {
  const base = bases[mode];
  if (!base) return '';
  return `calc(${base}px * var(${NAVIGATOR_ZOOM_VAR}, 1))`;
}

/**
 * The named width in CSS pixels at a navigator zoom.
 * @param {string} mode
 * @param {unknown} [zoom]
 * @param {Record<string, number>} [bases]
 * @returns {number|null}
 */
export function scaledTableWidth(mode, zoom = 1, bases = TABLE_WIDTH_BASE) {
  const base = bases[mode];
  if (!base) return null;
  const factor = Number(zoom);
  const scale = Number.isFinite(factor) && factor > 0 ? factor : 1;
  return Math.round(base * scale);
}
