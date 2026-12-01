/**
 * Decide which User Profile section to open after a reload.
 *
 * @module managers/profile-manager/profile-section-restore
 */

/**
 * @param {string|null} savedRaw - Stored section index
 * @param {Array<Object>} dataRows - Section rows already loaded
 * @returns {{action:'default'|'wait'|'restore', index:number, row?:Object}}
 */
export function sectionRestoreDecision(savedRaw, dataRows) {
  if (savedRaw == null || savedRaw === '') {
    return { action: 'default', index: -1 };
  }

  const index = Number.parseInt(savedRaw, 10);
  if (Number.isNaN(index)) {
    return { action: 'default', index: -1 };
  }

  if (!Array.isArray(dataRows) || dataRows.length === 0) {
    return { action: 'wait', index };
  }

  const row = dataRows.find((data) => data && Number(data.index) === index);
  if (!row) return { action: 'default', index: -1 };
  return { action: 'restore', index, row };
}

/**
 * Prefer rows already in the table. If those rows omit the saved index,
 * use the source list that was just loaded. An empty table still waits.
 * @param {string|null} savedRaw
 * @param {Array<Object>} liveRows
 * @param {Array<Object>} sourceRows
 * @returns {{action:'default'|'wait'|'restore', index:number, row?:Object}}
 */
export function resolveSectionRestore(savedRaw, liveRows, sourceRows) {
  const live = sectionRestoreDecision(savedRaw, liveRows);
  if (live.action !== 'default') return live;
  if (!Array.isArray(sourceRows) || sourceRows.length === 0) return live;
  const fromSource = sectionRestoreDecision(savedRaw, sourceRows);
  return fromSource.action === 'restore' ? fromSource : live;
}

/**
 * Find a section row, including one whose group is collapsed.
 * @param {Object} table - Tabulator instance
 * @param {number} index
 * @returns {Object|null}
 */
export function findSectionRow(table, index) {
  const wanted = Number(index);
  const matches = (row) => Number(row?.getData?.()?.index) === wanted;
  const walk = (rows) => (rows || []).find(matches) || null;

  const direct = walk(table?.getRows?.());
  if (direct) return direct;

  const groups = table?.getGroups?.() || [];
  for (const group of groups) {
    const row = walk(group.getRows?.());
    if (row) return row;
    for (const sub of group.getSubGroups?.() || []) {
      const nested = walk(sub.getRows?.());
      if (nested) return nested;
    }
  }
  return null;
}
