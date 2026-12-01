/**
 * Column Manager - UI Module
 *
 * Popup DOM creation and positioning.
 *
 * @module tables/column-manager/cm-ui
 */

import { processIcons } from '../../core/icons.js';
import { getRegionZoom } from '../../core/region-zoom.js';
import { scaledTableWidth, TABLE_POPUP_WIDTH_BASE, tableWidthCss } from '../settings/table-widths.js';
import { saveSetting, restoreSetting } from './cm-state.js';
import { currentSummaryMode, SUMMARY_MODES } from './cm-summaries.js';

/**
 * Check if this is a depth-2 column manager
 * @param {Object} cm - ColumnManager instance
 * @returns {boolean} True if depth-2
 */
export function isDepth2ColumnManager(cm) {
  if (cm.parentTable?.container) {
    return cm.parentTable.container.closest('.col-manager-popup') !== null;
  }
  return false;
}

/**
 * Create the popup container
 * @param {Object} cm - ColumnManager instance
 */
export function createPopup(cm) {
  // Create popup element
  cm.popup = document.createElement('div');
  cm.popup.className = `${cm.cssPrefix}-popup`;

  // Add depth-2 class if this is a column manager of a column manager
  if (isDepth2ColumnManager(cm)) {
    cm.popup.classList.add('depth-2');
  }

  cm.popup.setAttribute('data-manager-id', cm.managerId);

  // Restore saved dimensions or use defaults
  const savedWidth = restoreSetting(cm, 'width', 500);
  const savedHeight = restoreSetting(cm, 'height', 400);

  cm.popup.style.width = `${savedWidth}px`;
  cm.popup.style.height = `${savedHeight}px`;

  // Build popup structure
  const isDepth2 = isDepth2ColumnManager(cm);
  const title = isDepth2 ? 'Column Manager Manager' : 'Column Manager';
  const summaryMode = currentSummaryMode(cm.parentTable);
  const summaryOptions = SUMMARY_MODES.map((choice) => (
    `<option value="${choice.value}"${choice.value === summaryMode ? ' selected' : ''}>${choice.label}</option>`
  )).join('');

  // Restore saved position (only if exists)
  const savedX = restoreSetting(cm, 'x', null);
  const savedY = restoreSetting(cm, 'y', null);
  if (savedX !== null && savedY !== null) {
    cm.popup.style.left = `${savedX}px`;
    cm.popup.style.top = `${savedY}px`;
  } else {
    // Only position relative to anchor if no saved position
    positionPopup(cm);
  }

  cm.popup.innerHTML = `
    <div class="${cm.cssPrefix}-header">
      <span class="${cm.cssPrefix}-title">${title}</span>
      <div class="${cm.cssPrefix}-header-tools">
        <button type="button" class="${cm.cssPrefix}-defaults-btn" title="Remove column changes and use the default layout">
          <fa fa-rotate-left></fa>
          Use Defaults
        </button>
        <label class="${cm.cssPrefix}-summaries">
          <span class="${cm.cssPrefix}-summaries-label">Summaries</span>
          <select class="${cm.cssPrefix}-summaries-select" aria-label="Summaries">
            ${summaryOptions}
          </select>
        </label>
      </div>
      <div class="${cm.cssPrefix}-header-actions">
        <button type="button" class="${cm.cssPrefix}-save-btn" title="Apply changes" disabled data-tooltip="Apply changes to the table" data-shortcut-id="editsave" data-tooltip-original="Apply changes to the table">
          <fa fa-square-full></fa>
        </button>
        <button type="button" class="${cm.cssPrefix}-cancel-btn" title="Discard changes" disabled data-tooltip="Discard changes" data-shortcut-id="editcancel" data-tooltip-original="Discard changes">
          <fa fa-octagon></fa>
        </button>
        <button type="button" class="${cm.cssPrefix}-close-btn" title="Close" data-tooltip='Close and apply changes to table'>
          <fa fa-xmark></fa>
        </button>
      </div>
    </div>
    <div class="${cm.cssPrefix}-content">
      <div class="lithium-table-container" id="${cm.cssPrefix}-table-container-${cm.managerId}"></div>
      <div class="lithium-navigator-container" id="${cm.cssPrefix}-navigator-${cm.managerId}"></div>
    </div>
    <div class="${cm.cssPrefix}-resize-handle ${cm.cssPrefix}-resize-handle-tl" title="Resize"></div>
    <div class="${cm.cssPrefix}-resize-handle ${cm.cssPrefix}-resize-handle-tr" title="Resize"></div>
    <div class="${cm.cssPrefix}-resize-handle ${cm.cssPrefix}-resize-handle-bl" title="Resize"></div>
    <div class="${cm.cssPrefix}-resize-handle ${cm.cssPrefix}-resize-handle-br" title="Resize"></div>
  `;

  // Append to body (separate from table container)
  document.body.appendChild(cm.popup);

  // Store reference to this instance on the popup for cleanup
  cm.popup._columnManagerInstance = cm;

  processIcons(cm.popup);
}

/**
 * Position popup relative to anchor element
 * @param {Object} cm - ColumnManager instance
 */
export function positionPopup(cm) {
  if (!cm.anchorElement || !cm.popup) return;

  const anchorRect = cm.anchorElement.getBoundingClientRect();

  // Position: top-left corner of popup anchored to bottom-left of icon
  cm.popup.style.left = `${anchorRect.left}px`;
  cm.popup.style.top = `${anchorRect.bottom + 4}px`;

  // Ensure popup doesn't go off-screen horizontally
  const maxLeft = window.innerWidth - parseInt(cm.popup.style.width, 10) - 20;
  if (anchorRect.left > maxLeft) {
    cm.popup.style.left = `${maxLeft}px`;
  }

  // Ensure popup doesn't go off-screen vertically
  const popupHeight = parseInt(cm.popup.style.height, 10);
  const maxTop = window.innerHeight - popupHeight - 20;
  if (anchorRect.bottom + 4 > maxTop) {
    // Position above the icon instead
    cm.popup.style.top = `${anchorRect.top - popupHeight - 4}px`;
  }
}

/**
 * Show the column manager
 * @param {Object} cm - ColumnManager instance
 */
export function show(cm) {
  if (cm.popup) {
    // Only reposition if no saved position exists
    const savedX = restoreSetting(cm, 'x', null);
    const savedY = restoreSetting(cm, 'y', null);
    if (savedX === null || savedY === null) {
      positionPopup(cm);
    }
    
    cm.popup.classList.add('visible');

    if (cm.columnTable?.table) {
      setTimeout(() => {
        cm.columnTable.table.redraw(true);
      }, 100);
    }
  }
}

/**
 * Hide the column manager
 * @param {Object} cm - ColumnManager instance
 */
export function hide(cm) {
  if (cm.popup) {
    cm.popup.classList.remove('visible');
  }
}

/**
 * Close the column manager
 * @param {Object} cm - ColumnManager instance
 */
export function close(cm) {
  hide(cm);

  // Remove event listeners
  document.removeEventListener('keydown', cm.handleKeyDown);
  document.removeEventListener('click', cm.handleClickOutside);

  cm.onClose?.();
}

/**
 * Match the Summaries control to the parent table.
 * @param {Object} cm - ColumnManager instance
 */
export function syncSummarySelect(cm) {
  const select = cm.popup?.querySelector(`.${cm.cssPrefix}-summaries-select`);
  if (!select) return;
  select.value = currentSummaryMode(cm.parentTable);
}

/**
 * Handle table width changes from the navigator
 * @param {Object} cm - ColumnManager instance
 * @param {string} mode - Width mode
 */
export function setTableWidth(cm, mode) {
  if (!cm.popup) return;

  const width = tableWidthCss(mode, TABLE_POPUP_WIDTH_BASE);
  if (mode === 'auto' || !width) {
    cm.popup.style.width = '';
    cm.popup.style.maxWidth = '95vw';
  } else {
    cm.popup.style.width = width;
    cm.popup.style.maxWidth = '95vw';
  }

  const zoom = getRegionZoom().tableNavigators;
  const px = scaledTableWidth(mode, zoom, TABLE_POPUP_WIDTH_BASE);
  saveSetting(cm, 'width', px || parseInt(cm.popup.style.width, 10) || 500);

  // Redraw the table to fit new dimensions
  if (cm.columnTable?.table) {
    cm.columnTable.table.redraw();
  }
}
