/**
 * Panel Width Persistence Module
 *
 * Panel width and collapsed state management.
 *
 * @module tables/persistence/panel-width
 */

import { getRegionZoom } from '../../core/region-zoom.js';
import { scaledTableWidth, tableWidthCss } from '../settings/table-widths.js';

/**
 * Get the width in pixels for a named mode at the current navigator zoom.
 * Narrow is one group, Compact two, and so on. Auto has no pixel width.
 * @param {string} mode - 'narrow', 'compact', 'normal', 'wide', or 'auto'
 * @returns {number|null} Width in pixels, or null for 'auto'
 */
export function getWidthForMode(mode) {
  return scaledTableWidth(mode, getRegionZoom().tableNavigators);
}

/**
 * How to size a panel on open.
 * A saved named mode wins. A drag clears that mode and leaves a pixel width.
 * Embedded tables set preferSavedPixels so the drag is kept.
 * Every other table keeps its default named mode.
 * @param {Object} table
 * @param {string|null} restoredMode
 * @returns {{ mode: string }|{ pixels: number }}
 */
export function choosePanelWidth(table, restoredMode) {
  if (restoredMode) return { mode: restoredMode };
  if (table?.preferSavedPixels && table.panel && table.panelStateManager && table.storageKey) {
    let dragged;
    try {
      dragged = localStorage.getItem(`${table.storageKey}_width_dragged`) === '1';
    } catch (_error) {
      dragged = false;
    }
    if (dragged) {
      const px = table.panelStateManager.loadWidth(0);
      if (px >= 100) return { pixels: px };
    }
  }
  return { mode: table?.tableWidthMode || 'compact' };
}

/**
 * Apply width to the panel element based on mode.
 * Called during init (restore) and when user picks a width preset.
 * @param {Object} table - LithiumTable instance
 * @param {string|null} mode - Width mode or null for pixel fallback
 */
export function applyPanelWidth(table, mode) {
  if (!table.panel) {
    console.warn('[LithiumTable] applyPanelWidth: no panel!', { storageKey: table.storageKey });
    return;
  }

  if (mode === null) {
    // No saved mode — use PanelStateManager pixel width as fallback
    if (table.panelStateManager) {
      const width = table.panelStateManager.loadWidth(280);
      table.panel.style.width = `${width}px`;
    }
  } else if (mode === 'auto') {
    table.panel.style.width = '';
    const currentWidth = table.panel.offsetWidth;
    if (table.panelStateManager) {
      table.panelStateManager.saveWidth(currentWidth);
    }
  } else {
    // Named mode. The calc follows Table Navigators zoom, so the wrap count stays put.
    const expression = tableWidthCss(mode);
    const widthPx = getWidthForMode(mode);
    if (expression && widthPx) {
      table.panel.style.width = expression;
      if (table.panelStateManager) {
        table.panelStateManager.saveWidth(widthPx);
      }
    }
  }
}

/**
 * Save pixel width from splitter drag.
 * Called by the manager's onResizeEnd callback.
 * @param {Object} table - LithiumTable instance
 * @param {number} width
 */
export function savePanelPixelWidth(table, width) {
  if (table.panelStateManager) {
    table.panelStateManager.saveWidth(width);
  }
}

/**
 * Load collapsed state from persistence.
 * @param {Object} table - LithiumTable instance
 * @param {boolean} defaultValue
 * @returns {boolean}
 */
export function loadCollapsedState(table, defaultValue = false) {
  if (table.panelStateManager) {
    return table.panelStateManager.loadCollapsed(defaultValue);
  }
  return defaultValue;
}

/**
 * Save collapsed state to persistence.
 * @param {Object} table - LithiumTable instance
 * @param {boolean} collapsed
 */
export function saveCollapsedState(table, collapsed) {
  if (table.panelStateManager) {
    table.panelStateManager.saveCollapsed(collapsed);
  }
}

export default {
  getWidthForMode,
  applyPanelWidth,
  savePanelPixelWidth,
  loadCollapsedState,
  saveCollapsedState,
};
