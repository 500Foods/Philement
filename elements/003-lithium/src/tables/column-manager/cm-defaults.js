/**
 * Restore a LithiumTable to the column layout it loaded with.
 *
 * @module tables/column-manager/cm-defaults
 */

import { log, Subsystems, Status } from '../../core/log.js';
import { resolveColumnsWithMeta, resolveTableOptions } from '../lithium-table.js';
import { applySummaryMode, columnCalcsOption, summaryModeFromColumnCalcs } from './cm-summaries.js';

/**
 * Deep-copy a JSON table definition.
 * @param {Object} tableDef
 * @returns {Object|null}
 */
export function cloneTableDef(tableDef) {
  if (!tableDef) return null;
  return JSON.parse(JSON.stringify(tableDef));
}

/**
 * Keep the layout the table was built with.
 * Later calls leave the first snapshot in place.
 * @param {Object} table - LithiumTable instance
 */
export function rememberDefaultTableDef(table) {
  if (!table?.tableDef || table._defaultTableDef) return;
  table._defaultTableDef = cloneTableDef(table.tableDef);
}

function columnCssToken(title) {
  if (!title || typeof title !== 'string') return 'col';
  return title.replace(/[^a-zA-Z0-9_-]/g, '_').replace(/_+/g, '_');
}

/**
 * Replace the live columns, grouping, and summary mode with the snapshot.
 * @param {Object} table - LithiumTable instance
 * @returns {boolean} True when the default layout was applied
 */
export function restoreDefaultLayout(table) {
  if (!table?.table || !table._defaultTableDef) {
    log(Subsystems.TABLE, Status.WARN, '[ColumnManager] No default layout to restore');
    return false;
  }

  table.tableDef = cloneTableDef(table._defaultTableDef);
  table.activeTemplateName = null;
  table.templateMenuSelectedName = null;

  const { columns: tableDefColumns, columnMeta } = resolveColumnsWithMeta(
    table.tableDef,
    table.coltypes || {},
    { filterEditor: table.createFilterEditorFunction?.() }
  );
  table._columnMeta = columnMeta;

  let dataColumns = tableDefColumns;
  if (typeof table._sortColumnsByPriority === 'function') {
    dataColumns = table._sortColumnsByPriority(dataColumns);
  }
  table.applyEditModeGate?.(dataColumns);

  const selectorColumn = table.buildSelectorColumn?.() || null;
  const columns = selectorColumn ? [selectorColumn, ...dataColumns] : dataColumns;
  columns.forEach((col) => {
    if (col?.title && !col.cssClass?.includes('first-visible-col')) {
      col.cssClass = [col.cssClass, columnCssToken(col.title)].filter(Boolean).join(' ');
    }
  });

  const mode = summaryModeFromColumnCalcs(table.tableDef.columnCalcs);
  table._summaryMode = mode;
  if (table.table.options) {
    table.table.options.columnCalcs = columnCalcsOption(mode);
  }

  if (typeof table.applyResolvedColumnDefinitions === 'function') {
    table.applyResolvedColumnDefinitions(columns);
  } else {
    table.table.setColumns?.(columns);
  }

  const groupBy = resolveTableOptions(table.tableDef).groupBy || false;
  if (typeof table.table.setGroupBy === 'function') {
    try {
      table.table.setGroupBy(groupBy);
    } catch (err) {
      log(Subsystems.TABLE, Status.WARN,
        `[ColumnManager] Could not restore grouping: ${err.message}`);
    }
  }

  applySummaryMode(table, mode);
  log(Subsystems.TABLE, Status.INFO, '[ColumnManager] Restored the default column layout');
  return true;
}
