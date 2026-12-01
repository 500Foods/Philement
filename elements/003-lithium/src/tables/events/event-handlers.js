/**
 * Table Event Handlers
 *
 * Navigator button handlers and filter/group operations.
 *
 * @module tables/events/event-handlers
 */

import { log, Subsystems, Status } from '../../core/log.js';
import { refreshTabulatorSchemas } from '../../shared/lookups.js';
import { saveFiltersVisible } from '../persistence/persistence.js';

/**
 * Handle refresh button click.
 * @param {Object} table - LithiumTable instance
 */
export async function handleRefresh(table) {
  const refreshBtn = table.navigatorContainer?.querySelector(`#${table.cssPrefix}-nav-refresh`);
  if (refreshBtn) {
    refreshBtn.classList.add('lithium-nav-refresh-spin');
    setTimeout(() => refreshBtn.classList.remove('lithium-nav-refresh-spin'), 750);
  }

  if (table.isEditing && table.isDirty) {
    await table.handleSave?.();
  } else if (table.isEditing) {
    await table.exitEditMode?.('cancel');
  }

  // If this table uses Lookup 59 (indicated by lookupKeyIdx), refresh the schemas first
  // This ensures any changes to Lookup 59 are picked up without requiring a page reload
  if (table.lookupKeyIdx != null) {
    try {
      await refreshTabulatorSchemas();
      // After refreshing Lookup 59, reload the table configuration (schema + template)
      await table.reloadConfiguration?.();
      return;
    } catch (err) {
      log(Subsystems.TABLE, Status.WARN, `[LithiumTable] Schema refresh failed: ${err.message}`);
    }
  }

  // Fallback: just refresh data if no Lookup 59
  if (typeof table.onRefresh === 'function') {
    table.onRefresh();
  } else {
    table.loadData?.();
  }
}

/**
 * Length of the filter-row height animation, in milliseconds.
 * The stylesheet owns the duration. A missing token keeps the old 330ms.
 * @returns {number}
 */
function filterTransitionMs() {
  const raw = getComputedStyle(document.documentElement)
    .getPropertyValue('--transition-duration').trim();
  const ms = parseInt(raw, 10);
  return Number.isFinite(ms) && ms > 0 ? ms : 330;
}

/**
 * Handle filter button click - toggle header filters visibility.
 * @param {Object} table - LithiumTable instance
 */
export function handleFilter(table) {
  table.filtersVisible = !table.filtersVisible;

  const filterBtn = table.navigatorContainer?.querySelector(`#${table.cssPrefix}-nav-filter`);
  if (filterBtn) {
    filterBtn.classList.toggle('lithium-nav-btn-active', table.filtersVisible);
  }

  saveFiltersVisible(table, table.filtersVisible);

  if (table._filterCloseTimer) {
    clearTimeout(table._filterCloseTimer);
    table._filterCloseTimer = 0;
  }
  table._stopHeaderFit?.();
  table._stopHeaderFit = null;

  const transitionMs = filterTransitionMs();

  if (table.filtersVisible) {
    toggleHeaderFilters(table, true);

    const filterInputs = table.container.querySelectorAll('.tabulator-header-filter');
    filterInputs.forEach((el) => {
      el.style.height = '0';
      el.style.minHeight = '0';
      el.style.maxHeight = '0';
      el.style.opacity = '0';
    });

    requestAnimationFrame(() => {
      requestAnimationFrame(() => {
        filterInputs.forEach((el) => {
          el.style.removeProperty('height');
          el.style.removeProperty('min-height');
          el.style.removeProperty('max-height');
          el.style.removeProperty('opacity');
        });
        table.container.classList.add('lithium-filters-visible');
      });
    });
    table._stopHeaderFit = trackHeaderResizeHandles(table.container, transitionMs);
  } else {
    table.container.classList.remove('lithium-filters-visible');
    // The filter height eases shut. The resize handle is not in that
    // transition, so follow the column until the row has collapsed and
    // the editor rebuild below has laid out.
    table._stopHeaderFit = trackHeaderResizeHandles(table.container, transitionMs);
    table._filterCloseTimer = setTimeout(() => {
      table._filterCloseTimer = 0;
      toggleHeaderFilters(table, false);
      table.table?.clearHeaderFilter();
    }, transitionMs);
  }
}

/**
 * Toggle header filters on/off by updating column definitions.
 * @param {Object} table - LithiumTable instance
 * @param {boolean} visible - Whether header filters should be visible
 */
export function toggleHeaderFilters(table, visible) {
  if (!table.table) return;

  const columns = table.table.getColumns();
  const filterEditorFn = table.createFilterEditorFunction();

  const updatedColumns = columns.map((column) => {
    const definition = column.getDefinition();

    if (definition.field === '_selector') {
      return definition;
    }

    if (visible) {
      return {
        ...definition,
        headerFilter: filterEditorFn,
        headerFilterFunc: 'like',
      };
    } else {
      // eslint-disable-next-line no-unused-vars
      const { headerFilter: _, headerFilterFunc: __, headerFilterParams: ___, ...rest } = definition;
      return rest;
    }
  });

  table.table.setColumns(updatedColumns);

  // Re-enforce selectableRows: 1 after setColumns() - Tabulator may lose this setting
  table.table.modules.select?.setSelectionMode?.(1);

  requestAnimationFrame(() => {
    clearColumnInlineHeights(table);
  });
}

/**
 * Clear inline height styles from column headers.
 * @param {Object} table - LithiumTable instance
 */
export function clearColumnInlineHeights(table) {
  if (!table.container) return;
  const cols = table.container.querySelectorAll('.tabulator-header .tabulator-col');
  cols.forEach((col) => {
    col.style.removeProperty('height');
    col.style.removeProperty('min-height');
  });
  fitHeaderResizeHandles(table.container);
}

/**
 * Size each header resize handle to its column's layout height.
 * Tabulator copies getBoundingClientRect into the handle, and that rect
 * already includes the table zoom. The handle is in the header line, so
 * the copied height becomes empty space under the title. offsetHeight is
 * the layout height, before zoom. The headers element's own copied height
 * is cleared first so it cannot hold the bar at the open size.
 * @param {HTMLElement} root - Table element, or a node that contains it
 */
export function fitHeaderResizeHandles(root) {
  if (!root?.querySelectorAll) return;
  // Drop the height Tabulator wrote from getBoundingClientRect. That
  // number already includes the table zoom, and it pins the bar open
  // after the filter row has collapsed.
  root.querySelectorAll('.tabulator-header .tabulator-headers').forEach((headers) => {
    headers.style.removeProperty('height');
  });
  root.querySelectorAll('.tabulator-header .tabulator-col').forEach((col) => {
    const handle = col.nextElementSibling;
    if (!handle?.classList?.contains('tabulator-col-resize-handle')) return;
    const height = col.offsetHeight;
    if (height > 0) handle.style.height = `${height}px`;
  });
}

/**
 * Keep the header resize handles on the column height while the filter
 * row animates. The handle sits in the header line, so the open height
 * holds the bar up after the filter has started to collapse. Following
 * continues briefly after the transition so the editor rebuild, which
 * measures the zoomed rect, does not leave that gap until the next zoom.
 * @param {HTMLElement} root - Table element, or a node that contains it
 * @param {number} ms - Filter height transition, in milliseconds
 * @returns {function(): void} Stop following
 */
export function trackHeaderResizeHandles(root, ms) {
  if (!root?.querySelectorAll || typeof requestAnimationFrame !== 'function') {
    return () => {};
  }
  let frame = 0;
  let stopped = false;
  const started = performance.now();
  const limit = ms + 100;
  const step = (now) => {
    if (stopped) return;
    fitHeaderResizeHandles(root);
    if (now - started < limit) {
      frame = requestAnimationFrame(step);
    }
  };
  frame = requestAnimationFrame(step);
  return () => {
    stopped = true;
    if (frame) window.cancelAnimationFrame(frame);
  };
}

/**
 * Keep the header resize handles at the column height after Tabulator
 * measures them. One table is patched once.
 * @param {object} tabulator - Tabulator instance
 */
export function installHeaderHandleFix(tabulator) {
  const manager = tabulator?.columnManager;
  if (!manager || manager._lithiumHeaderHandleFix || typeof manager.verticalAlignHeaders !== 'function') return;
  manager._lithiumHeaderHandleFix = true;
  const original = manager.verticalAlignHeaders.bind(manager);
  let pendingFit = false;
  manager.verticalAlignHeaders = function lithiumHeaderHandleFix() {
    original();
    fitHeaderResizeHandles(tabulator.element);
    // The align writes the zoomed rect onto the handle before the fit
    // above. A later pass in the same redraw can write it again. Fit
    // once more after that pass, when the column's layout height is in.
    if (pendingFit) return;
    pendingFit = true;
    requestAnimationFrame(() => {
      pendingFit = false;
      fitHeaderResizeHandles(tabulator.element);
    });
  };
  fitHeaderResizeHandles(tabulator.element);
}

/**
 * Expand all grouped rows.
 * @param {Object} table - LithiumTable instance
 */
export function expandAll(table) {
  if (!table.table) return;
  // NOTE: keep the prior _groupVisibilityState intact so updateGroupIcons()
  // can diff old→new and animate only the groups whose state actually
  // changed. Clearing it would make all groups "first sight" and skip
  // animation entirely.
  const currentGroupBy = table.table.options.groupBy;
  table.table.setGroupStartOpen(true);
  // Clear and re-apply grouping to trigger the change
  table.table.setGroupBy(false);
  table.table.setGroupBy(currentGroupBy);
  // Update icons - state comparison will animate changed groups
  setTimeout(() => table.updateGroupIcons(), 16);
}

/**
 * Collapse all grouped rows.
 * @param {Object} table - LithiumTable instance
 */
export function collapseAll(table) {
  if (!table.table) return;
  // See note on expandAll() — we intentionally DO NOT clear
  // _groupVisibilityState here.
  const currentGroupBy = table.table.options.groupBy;
  table.table.setGroupStartOpen(false);
  // Clear and re-apply grouping to trigger the change
  table.table.setGroupBy(false);
  table.table.setGroupBy(currentGroupBy);
  // Update icons - state comparison will animate changed groups
  setTimeout(() => table.updateGroupIcons(), 16);
}
