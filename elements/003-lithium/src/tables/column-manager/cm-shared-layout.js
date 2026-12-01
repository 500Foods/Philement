/**
 * Shared column layout for every Column Manager.
 *
 * The Column Manager Manager edits this once. Opening a Column Manager
 * from any table reads the same record.
 *
 * @module tables/column-manager/cm-shared-layout
 */

const STORAGE_KEY = 'lithium_column_manager_layout';

/**
 * @returns {{ columns: Object, order: string[] }|null}
 */
export function readSharedColumnManagerLayout() {
  try {
    const stored = localStorage.getItem(STORAGE_KEY);
    if (!stored) return null;
    const parsed = JSON.parse(stored);
    if (!parsed || typeof parsed.columns !== 'object' || parsed.columns == null) return null;
    return {
      columns: parsed.columns,
      order: Array.isArray(parsed.order) ? parsed.order : [],
    };
  } catch (_err) {
    return null;
  }
}

/**
 * @param {{ columns: Object, order: string[] }} layout
 */
export function writeSharedColumnManagerLayout(layout) {
  localStorage.setItem(STORAGE_KEY, JSON.stringify(layout));
}

export function clearSharedColumnManagerLayout() {
  localStorage.removeItem(STORAGE_KEY);
}

/**
 * An explicit width has to win over a coltype minWidth, or a narrower
 * Vis column stays at the coltype floor and looks unchanged.
 * @param {number} width
 * @returns {{ width: number, minWidth: number }}
 */
export function honoredColumnWidth(width) {
  return { width, minWidth: width };
}

/**
 * @param {Object} templateColumns - Field patches from the column manager rows
 * @returns {{ columns: Object, order: string[] }}
 */
export function layoutFromTemplateColumns(templateColumns) {
  const columns = {};
  const order = [];
  Object.entries(templateColumns || {}).forEach(([field, patch]) => {
    if (!field || field === '_selector' || !patch) return;
    order.push(field);
    const entry = {};
    if (patch.title != null) entry.title = patch.title;
    if (patch.visible != null) entry.visible = patch.visible;
    if (patch.hozAlign) entry.hozAlign = patch.hozAlign;
    if (patch.headerHozAlign) entry.headerHozAlign = patch.headerHozAlign;
    if (Number.isFinite(patch.width) && patch.width > 0) {
      Object.assign(entry, honoredColumnWidth(patch.width));
    }
    columns[field] = entry;
  });
  return { columns, order };
}

/**
 * Overlay the shared layout onto a column-manager table definition.
 * @param {Object} columnDef
 * @returns {Object}
 */
export function overlaySharedColumnManagerLayout(columnDef) {
  const saved = readSharedColumnManagerLayout();
  if (!saved || !columnDef?.columns) return columnDef;

  const next = {};
  const seen = new Set();
  const place = (field) => {
    if (!field || seen.has(field)) return;
    const base = columnDef.columns[field];
    if (!base) return;
    seen.add(field);
    const patch = saved.columns[field] || {};
    const merged = { ...base };
    ['title', 'visible', 'hozAlign', 'headerHozAlign'].forEach((key) => {
      if (patch[key] != null && patch[key] !== '') merged[key] = patch[key];
    });
    if (Number.isFinite(patch.width) && patch.width > 0) {
      Object.assign(merged, honoredColumnWidth(patch.width));
    }
    next[field] = merged;
  };

  saved.order.forEach(place);
  Object.keys(columnDef.columns).forEach(place);
  return { ...columnDef, columns: next };
}

function stampColumnManagerTableDef(grid, templateColumns) {
  const columns = grid?.tableDef?.columns;
  if (!columns) return;
  Object.entries(templateColumns || {}).forEach(([field, patch]) => {
    const col = columns[field];
    if (!col || !patch || field === '_selector') return;
    if (patch.title != null) col.title = patch.title;
    if (patch.visible != null) col.visible = patch.visible;
    if (patch.hozAlign) col.hozAlign = patch.hozAlign;
    if (patch.headerHozAlign) col.headerHozAlign = patch.headerHozAlign;
    if (Number.isFinite(patch.width) && patch.width > 0) {
      Object.assign(col, honoredColumnWidth(patch.width));
    }
  });
}

/**
 * Save the layout and push it onto every open Column Manager grid.
 * @param {Object} templateColumns
 */
export function publishColumnManagerLayout(templateColumns) {
  const layout = layoutFromTemplateColumns(templateColumns);
  writeSharedColumnManagerLayout(layout);
  if (typeof document === 'undefined') return;

  document.querySelectorAll('.col-manager-popup').forEach((popup) => {
    const grid = popup._columnManagerInstance?.columnTable;
    if (!grid || typeof grid.applyTemplateColumns !== 'function') return;
    grid.applyTemplateColumns(templateColumns);
    stampColumnManagerTableDef(grid, templateColumns);
  });
}
