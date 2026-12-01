/**
 * Drag handle for a Lithium Table that lives inside a profile page.
 * The stack holds the table and its navigator, so one width covers both.
 * A named Width choice still goes through the table. A drag keeps the pixels.
 */

import { LithiumSplitter } from '../../../core/lithium-splitter.js';

/**
 * @param {Object} options
 * @param {HTMLElement} options.stack
 * @param {HTMLElement} options.splitter
 * @param {Object} options.table LithiumTable instance
 * @param {number} [options.minWidth]
 * @param {number} [options.maxWidth]
 * @returns {LithiumSplitter|null}
 */
export function attachEmbeddedTableResize({ stack, splitter, table, minWidth = 160, maxWidth = 1200 }) {
  if (!stack || !splitter || !table) return null;
  const handle = new LithiumSplitter({
    element: splitter,
    leftPanel: stack,
    minWidth,
    maxWidth,
    tables: table,
    onResizeEnd: (width) => {
      table.panelStateManager?.saveWidth(width);
      if (table.storageKey) {
        try {
          localStorage.setItem(`${table.storageKey}_width_dragged`, '1');
        } catch (_error) {
          // The width is already on the stack. The next open uses the preset.
        }
      }
      table.table?.redraw?.();
    },
  });
  table.setSplitter?.(handle);
  return handle;
}
