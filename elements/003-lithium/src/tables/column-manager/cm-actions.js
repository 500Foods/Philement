/**
 * Column Manager - Actions Module
 *
 * Apply/discard changes and template building.
 *
 * @module tables/column-manager/cm-actions
 */

import { log, Subsystems, Status } from '../../core/log.js';
import {
  extractTableDefColumn,
} from '../template/capture.js';
import { loadColumnData, captureParentStateAsOriginal } from './cm-data.js';
import { restoreDefaultLayout } from './cm-defaults.js';
import { clearDirty, getCurrentColumnTableData } from './cm-state.js';
import { syncSummarySelect } from './cm-ui.js';
import {
  clearStoredSummaryMode,
  commitSummaryMode,
  rememberSummaryBaseline,
  revertSummaryChoice,
} from './cm-summaries.js';
import { isDepth2ColumnManager } from './cm-ui.js';
import { honoredColumnWidth, publishColumnManagerLayout } from './cm-shared-layout.js';

/**
 * Apply all pending changes to the parent table (called on save)
 * @param {Object} cm - ColumnManager instance
 */
export async function applyAllChangesToParent(cm) {
  if (!cm.parentTable?.table) return;

  commitSummaryMode(cm);

  const templateColumns = buildPendingTemplateColumns(cm);
  if (Object.keys(templateColumns).length > 0) {
    log(Subsystems.TABLE, Status.INFO,
      `[ColumnManager] Applying column state to parent table (${Object.keys(templateColumns).length} columns)`);
    cm.parentTable.applyTemplateColumns(templateColumns);
    // Grouping popup reads tableDef.columns[].groupable (not Tabulator defs).
    syncGroupableToParent(cm, templateColumns);
    if (isDepth2ColumnManager(cm)) {
      publishColumnManagerLayout(templateColumns);
    }
  }

  captureParentStateAsOriginal(cm);
  cm.columnData = getCurrentColumnTableData(cm);
  cm._pendingReorder = null;

  clearDirty(cm);
}

/**
 * Commit a row edit when one is open, apply the popup to the parent, and stay open.
 * @param {Object} cm - ColumnManager instance
 */
export async function applyWithoutClosing(cm) {
  const grid = cm.columnTable;
  if (grid?.isEditing && grid.isActuallyDirty?.()) {
    await grid.handleSave();
  } else if (grid?.isEditing) {
    await grid.exitEditMode?.('cancel');
  }
  await cm.applyAllChangesToParent();
}

/**
 * Cancel the open row edit, or discard every pending popup change. Stays open.
 * @param {Object} cm - ColumnManager instance
 */
export async function discardWithoutClosing(cm) {
  const grid = cm.columnTable;
  if (grid?.isEditing) {
    await grid.handleCancel();
    cm.syncDirtyState();
    return;
  }
  await cm.discardAllChanges();
}

/**
 * Drop column customizations and show the layout the table loaded with.
 * @param {Object} cm - ColumnManager instance
 */
export async function useDefaults(cm) {
  if (cm.columnTable?.isEditing) {
    await cm.columnTable.handleCancel();
  }

  const restored = restoreDefaultLayout(cm.parentTable);
  if (restored) clearStoredSummaryMode(cm.parentTable);
  await loadColumnData(cm);

  if (cm.columnTable?.table) {
    await cm.columnTable.table.replaceData(cm.columnData);
  }

  cm._pendingReorder = null;
  rememberSummaryBaseline(cm);
  clearDirty(cm);
  syncSummarySelect(cm);
}

/**
 * Discard all pending changes (called on cancel)
 * @param {Object} cm - ColumnManager instance
 */
export async function discardAllChanges(cm) {
  revertSummaryChoice(cm);
  if (!cm.columnTable?.table) {
    clearDirty(cm);
    syncSummarySelect(cm);
    return;
  }

  log(Subsystems.TABLE, Status.INFO, '[ColumnManager] Discarding pending changes');

  // Reload original column data to revert any edits
  await cm.columnTable.table.replaceData(cm.columnData);

  cm._pendingReorder = null;
  clearDirty(cm);
  syncSummarySelect(cm);
}


/**
 * Sync groupable flags into parent tableDef + _columnMeta.
 * applyTemplateColumns only rebuilds Tabulator columns; the Grouping popup
 * reads table.tableDef.columns[field].groupable exclusively.
 * Data-first tables (empty tableDef.columns) must get stubs created here.
 * @param {Object} cm - ColumnManager instance
 * @param {Object} templateColumns - Pending template column patches
 */
function syncGroupableToParent(cm, templateColumns) {
  if (!cm.parentTable || !templateColumns) return;

  if (!cm.parentTable.tableDef) {
    cm.parentTable.tableDef = { columns: {} };
  }
  if (!cm.parentTable.tableDef.columns) {
    cm.parentTable.tableDef.columns = {};
  }

  const columnMeta = cm.parentTable._columnMeta || new Map();
  cm.parentTable._columnMeta = columnMeta;

  Object.entries(templateColumns).forEach(([field, patch]) => {
    if (!field || field === '_selector' || !patch) return;
    if (!Object.prototype.hasOwnProperty.call(patch, 'groupable')) return;

    // tickCross may yield true/false or 1/0 depending on Tabulator version
    const groupable = patch.groupable === true || patch.groupable === 1;

    let colDef = cm.parentTable.tableDef.columns[field];
    if (!colDef) {
      colDef = Object.values(cm.parentTable.tableDef.columns)
        .find((c) => c && c.field === field);
    }
    if (!colDef) {
      colDef = {
        field,
        title: patch.title || field,
      };
      cm.parentTable.tableDef.columns[field] = colDef;
    }

    colDef.groupable = groupable;
    if (colDef.field == null) colDef.field = field;
    if (!colDef.title) colDef.title = patch.title || field;

    const existing = columnMeta.get(field) || {};
    columnMeta.set(field, { ...existing, groupable });
  });
}

/**
 * Build a template-state patch from the current column manager rows.
 * @param {Object} cm - ColumnManager instance
 * @returns {Object} Template columns
 */
export function buildPendingTemplateColumns(cm) {
  if (!cm.parentTable?.table) return {};

  const rowData = getCurrentColumnTableData(cm);
  const rowMap = new Map(rowData.map((row) => [row.field_name, row]));
  const parentColumns = cm.parentTable.table.getColumns();
  const templateColumns = {};

  // Get Lithium metadata from parent table
  const columnMeta = cm.parentTable._columnMeta || new Map();

  parentColumns.forEach((column) => {
    const field = column.getField();
    if (!field || field === '_selector') return;

    // Get original column definition from parent table's tableDef
    const originalColDef = cm.parentTable.tableDef?.columns?.[field] || {};

    // Get lithium metadata for this column
    const lithiumMeta = columnMeta.get(field) || {};

    // Use the canonical extractor to get the base column
    const baseColumn = extractTableDefColumn(column, originalColDef, lithiumMeta, {
      includeRuntimeOnly: true,
    });

    const managerRow = rowMap.get(field);
    if (!managerRow) {
      templateColumns[field] = baseColumn;
      return;
    }

    // Build patch column with flattened properties (no overrides wrapper)
    const patchColumn = {
      title: managerRow.column_name,
      field,
      coltype: managerRow.format,
      visible: managerRow.visible,
      editable: managerRow.editable,
      groupable: managerRow.groupable === true || managerRow.groupable === 1,
    };

    if (managerRow.alignment === 'left' || managerRow.alignment === 'center' || managerRow.alignment === 'right') {
      patchColumn.hozAlign = managerRow.alignment;
      patchColumn.headerHozAlign = managerRow.alignment;
    }
    if (managerRow.summary && managerRow.summary !== 'none') {
      patchColumn.bottomCalc = managerRow.summary;
    }

    // Add width if specified
    const parsedWidth = managerRow.width == null || managerRow.width === ''
      ? null
      : parseInt(managerRow.width, 10);
    if (Number.isFinite(parsedWidth) && parsedWidth > 0) {
      Object.assign(patchColumn, honoredColumnWidth(parsedWidth));
    }

    // Merge: start with base, apply patch (patch wins for overlapping properties)
    templateColumns[field] = { ...baseColumn, ...patchColumn };
  });

  // Order columns according to row data
  const orderedTemplateColumns = {};
  const orderedFields = rowData.map((row) => row.field_name);
  orderedFields.forEach((field) => {
    if (templateColumns[field]) {
      orderedTemplateColumns[field] = templateColumns[field];
    }
  });
  Object.entries(templateColumns).forEach(([field, config]) => {
    if (!orderedTemplateColumns[field]) {
      orderedTemplateColumns[field] = config;
    }
  });

  return orderedTemplateColumns;
}

/**
 * Handle cell edit in the column manager
 * @param {Object} cm - ColumnManager instance
 * @param {Object} cell - Tabulator cell
 */
export async function handleCellEdit(cm, cell) {
  const rowData = cell.getRow().getData();
  const field = cell.getField();
  const value = cell.getValue();

  log(Subsystems.TABLE, Status.DEBUG,
    `[ColumnManager] Cell edited: ${field} = ${value} for column ${rowData.field_name}`);

  // In Auto mode, editing the 'order' column triggers a reorder
  if (field === 'order' && cm.orderingMode === 'auto') {
    handleOrderEdit(cm, cell.getRow(), value);
    return;
  }

  cm.syncDirtyState();

  // Notify callback
  cm.onColumnChange(rowData.field, field, value);
}

/**
 * Handle order column edit in Auto mode.
 * @param {Object} cm - ColumnManager instance
 * @param {Object} editedRow - The Tabulator row that was edited
 * @param {number} newOrder - The new order value
 */
function handleOrderEdit(cm, editedRow, newOrder) {
  if (!cm.columnTable?.table) return;

  const rows = cm.columnTable.table.getRows();
  const editedField = editedRow.getData().field_name;

  // Collect all rows with their current order, and apply the edit
  const rowOrders = rows.map((row) => {
    const data = row.getData();
    return {
      row,
      field_name: data.field_name,
      order: data.field_name === editedField ? parseInt(newOrder, 10) : data.order,
    };
  });

  // Sort by the new order values (stable sort, preserving original order for ties)
  rowOrders.sort((a, b) => a.order - b.order);

  // Renumber sequentially and update each row
  rowOrders.forEach((item, index) => {
    const newSeq = index + 1;
    if (item.row.getData().order !== newSeq) {
      item.row.update({ order: newSeq });
    }
  });

  // Track the reorder
  cm._pendingReorder = rowOrders.map((item) => item.field_name);
  cm.syncDirtyState();

  log(Subsystems.TABLE, Status.DEBUG,
    `[ColumnManager] Order edited, new sequence: ${cm._pendingReorder.join(', ')}`);
}

/**
 * Handle row reorder in the column manager
 * @param {Object} cm - ColumnManager instance
 */
export async function handleRowReorder(cm) {
  if (!cm.columnTable?.table) return;

  // Get the current row order from the column manager table
  const rows = cm.columnTable.table.getRows();
  const newFieldOrder = rows.map((row) => row.getData().field_name);

  // Update order numbers in the column manager
  rows.forEach((row, index) => {
    const data = row.getData();
    row.update({ ...data, order: index + 1 });
  });

  // Track the reorder change
  cm._pendingReorder = newFieldOrder;
  cm.syncDirtyState();

  log(Subsystems.TABLE, Status.DEBUG, `[ColumnManager] Row reordered, new order: ${newFieldOrder.join(', ')}`);
}
