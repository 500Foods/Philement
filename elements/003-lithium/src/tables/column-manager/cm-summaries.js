/**
 * Column Manager summary visibility.
 *
 * Tabulator shows group calculation rows for every columnCalcs value
 * except "table". "None" therefore sets the option to "table" and then
 * removes the table calculation row.
 *
 * @module tables/column-manager/cm-summaries
 */

export const SUMMARY_MODES = [
  { value: 'table', label: 'Table' },
  { value: 'group', label: 'Groups' },
  { value: 'both', label: 'Both' },
  { value: 'none', label: 'None' },
];

/**
 * Map a Tabulator columnCalcs value to a Summaries choice.
 * The Tabulator default true shows both the table footer and group rows.
 * @param {*} value
 * @returns {'table'|'group'|'both'|'none'}
 */
export function summaryModeFromColumnCalcs(value) {
  if (value === 'table' || value === 'group' || value === 'both') return value;
  if (value === false || value === 'none' || value === null) return 'none';
  return 'both';
}

/**
 * Read the mode currently shown for a parent table.
 * @param {Object} parent - LithiumTable instance
 * @returns {'table'|'group'|'both'|'none'}
 */
export function currentSummaryMode(parent) {
  if (parent?._summaryMode) return parent._summaryMode;
  const live = parent?.table?.options?.columnCalcs;
  if (live !== undefined) return summaryModeFromColumnCalcs(live);
  return summaryModeFromColumnCalcs(parent?.tableDef?.columnCalcs);
}

/**
 * Tabulator columnCalcs value for a Summaries choice.
 * @param {string} mode
 * @returns {'table'|'group'|'both'}
 */
export function columnCalcsOption(mode) {
  if (mode === 'group' || mode === 'both' || mode === 'table') return mode;
  return 'table';
}

const SUMMARY_STORAGE_SUFFIX = '_summary_mode';

/**
 * localStorage key for the Summaries choice on a parent table.
 * @param {Object} table - LithiumTable instance
 * @returns {string}
 */
export function summaryStorageKey(table) {
  if (!table?.storageKey) return '';
  return `${table.storageKey}${SUMMARY_STORAGE_SUFFIX}`;
}

/**
 * @param {string} mode
 * @returns {'table'|'group'|'both'|'none'|null}
 */
function knownSummaryMode(mode) {
  return SUMMARY_MODES.some((choice) => choice.value === mode) ? mode : null;
}

/**
 * Read the Summaries choice saved for this table.
 * @param {Object} table - LithiumTable instance
 * @returns {'table'|'group'|'both'|'none'|null}
 */
export function readStoredSummaryMode(table) {
  const key = summaryStorageKey(table);
  if (!key) return null;
  try {
    const stored = localStorage.getItem(key);
    if (stored == null || stored === '') return null;
    return knownSummaryMode(JSON.parse(stored));
  } catch (_e) {
    return null;
  }
}

/**
 * Remember the Summaries choice across a reload.
 * @param {Object} table - LithiumTable instance
 * @param {string} mode
 */
export function writeStoredSummaryMode(table, mode) {
  const key = summaryStorageKey(table);
  const summaryMode = knownSummaryMode(mode) || summaryModeFromColumnCalcs(mode);
  if (!key) return summaryMode;
  try {
    localStorage.setItem(key, JSON.stringify(summaryMode));
  } catch (_e) {
    // Ignore storage errors
  }
  return summaryMode;
}

/**
 * Drop the saved Summaries choice so the table definition is used again.
 * @param {Object} table - LithiumTable instance
 */
export function clearStoredSummaryMode(table) {
  const key = summaryStorageKey(table);
  if (!key) return;
  try {
    localStorage.removeItem(key);
  } catch (_e) {
    // Ignore storage errors
  }
}

/**
 * Apply a saved Summaries choice after the table has been built.
 * @param {Object} table - LithiumTable instance
 * @returns {'table'|'group'|'both'|'none'|null}
 */
export function applyStoredSummaryMode(table) {
  const mode = readStoredSummaryMode(table);
  if (!mode) return null;
  return applySummaryMode(table, mode);
}

/**
 * Remember the mode the popup opened with. A later change stays pending until Save.
 * @param {Object} cm - ColumnManager instance
 */
export function rememberSummaryBaseline(cm) {
  if (!cm) return;
  cm._summaryBaseline = currentSummaryMode(cm.parentTable);
  cm._pendingSummaryMode = null;
}

/**
 * Record a Summaries change without painting it on the parent table.
 * @param {Object} cm - ColumnManager instance
 * @param {string} mode
 * @returns {'table'|'group'|'both'|'none'}
 */
export function queueSummaryMode(cm, mode) {
  const summaryMode = knownSummaryMode(mode) || summaryModeFromColumnCalcs(mode);
  if (cm) cm._pendingSummaryMode = summaryMode;
  return summaryMode;
}

/**
 * True when the popup's Summaries choice differs from the last applied one.
 * @param {Object} cm - ColumnManager instance
 * @returns {boolean}
 */
export function summaryChoicePending(cm) {
  return !!cm?._pendingSummaryMode && cm._pendingSummaryMode !== cm._summaryBaseline;
}

/**
 * Paint the pending Summaries choice and store it.
 * @param {Object} cm - ColumnManager instance
 * @returns {'table'|'group'|'both'|'none'|null}
 */
export function commitSummaryMode(cm) {
  if (!summaryChoicePending(cm)) {
    if (cm) cm._pendingSummaryMode = null;
    return cm?._summaryBaseline ?? null;
  }
  const mode = cm._pendingSummaryMode;
  applySummaryMode(cm.parentTable, mode);
  writeStoredSummaryMode(cm.parentTable, mode);
  cm._summaryBaseline = mode;
  cm._pendingSummaryMode = null;
  return mode;
}

/**
 * Drop an unsaved Summaries change. The parent table is left as it was.
 * @param {Object} cm - ColumnManager instance
 */
export function revertSummaryChoice(cm) {
  if (cm) cm._pendingSummaryMode = null;
}

/**
 * Show or hide table and group calculation rows.
 * @param {Object} parent - LithiumTable instance
 * @param {string} mode
 * @returns {'table'|'group'|'both'|'none'}
 */
export function applySummaryMode(parent, mode) {
  const summaryMode = SUMMARY_MODES.some((choice) => choice.value === mode)
    ? mode
    : summaryModeFromColumnCalcs(mode);
  if (!parent) return summaryMode;

  parent._summaryMode = summaryMode;
  const tabulator = parent.table;
  if (!tabulator?.options) return summaryMode;

  tabulator.options.columnCalcs = columnCalcsOption(summaryMode);
  const calcs = tabulator.modules?.columnCalcs;

  if (summaryMode === 'none' || summaryMode === 'group') {
    calcs?.removeCalcs?.();
  } else {
    calcs?.reinitializeCalcs?.();
    tabulator.recalc?.();
  }

  const groups = tabulator.modules?.groupRows;
  if (tabulator.options.groupBy && typeof groups?.updateGroupRows === 'function') {
    groups.updateGroupRows(true);
  }

  return summaryMode;
}
