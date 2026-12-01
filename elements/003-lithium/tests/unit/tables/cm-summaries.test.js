import { describe, expect, it, vi } from 'vitest';
import {
  applyStoredSummaryMode,
  applySummaryMode,
  clearStoredSummaryMode,
  columnCalcsOption,
  commitSummaryMode,
  queueSummaryMode,
  readStoredSummaryMode,
  rememberSummaryBaseline,
  revertSummaryChoice,
  summaryChoicePending,
  summaryModeFromColumnCalcs,
  writeStoredSummaryMode,
} from '../../../src/tables/column-manager/cm-summaries.js';

describe('Column Manager summaries', () => {
  it('maps Tabulator columnCalcs values onto the four choices', () => {
    expect(summaryModeFromColumnCalcs('table')).toBe('table');
    expect(summaryModeFromColumnCalcs('group')).toBe('group');
    expect(summaryModeFromColumnCalcs('both')).toBe('both');
    expect(summaryModeFromColumnCalcs(true)).toBe('both');
    expect(summaryModeFromColumnCalcs(undefined)).toBe('both');
    expect(summaryModeFromColumnCalcs(false)).toBe('none');
    expect(summaryModeFromColumnCalcs(null)).toBe('none');
  });

  it('hides group rows for None by using the table option and removing the footer', () => {
    expect(columnCalcsOption('none')).toBe('table');
    expect(columnCalcsOption('group')).toBe('group');

    const removeCalcs = vi.fn();
    const updateGroupRows = vi.fn();
    const parent = {
      table: {
        options: { columnCalcs: true, groupBy: 'status' },
        modules: {
          columnCalcs: { removeCalcs, reinitializeCalcs: vi.fn() },
          groupRows: { updateGroupRows },
        },
        recalc: vi.fn(),
      },
    };

    expect(applySummaryMode(parent, 'none')).toBe('none');
    expect(parent._summaryMode).toBe('none');
    expect(parent.table.options.columnCalcs).toBe('table');
    expect(removeCalcs).toHaveBeenCalledTimes(1);
    expect(updateGroupRows).toHaveBeenCalledWith(true);

    applySummaryMode(parent, 'both');
    expect(parent.table.options.columnCalcs).toBe('both');
    expect(parent.table.modules.columnCalcs.reinitializeCalcs).toHaveBeenCalledTimes(1);
    expect(parent.table.recalc).toHaveBeenCalledTimes(1);
  });

  function summaryParent() {
    return {
      storageKey: 'profile_options_table',
      table: {
        options: { columnCalcs: 'both' },
        modules: {
          columnCalcs: { removeCalcs: vi.fn(), reinitializeCalcs: vi.fn() },
        },
        recalc: vi.fn(),
      },
    };
  }

  it('keeps a Summaries change pending until Save stores it', () => {
    localStorage.clear();
    const parent = summaryParent();
    const cm = { parentTable: parent };
    rememberSummaryBaseline(cm);
    expect(queueSummaryMode(cm, 'table')).toBe('table');
    expect(summaryChoicePending(cm)).toBe(true);
    expect(parent._summaryMode).toBeUndefined();
    expect(parent.table.modules.columnCalcs.removeCalcs).not.toHaveBeenCalled();

    expect(commitSummaryMode(cm)).toBe('table');
    expect(parent._summaryMode).toBe('table');
    expect(parent.table.options.columnCalcs).toBe('table');
    expect(readStoredSummaryMode(parent)).toBe('table');
    expect(summaryChoicePending(cm)).toBe(false);
  });

  it('drops an unsaved Summaries choice without writing it', () => {
    localStorage.clear();
    const parent = summaryParent();
    const cm = { parentTable: parent };
    rememberSummaryBaseline(cm);
    queueSummaryMode(cm, 'none');
    revertSummaryChoice(cm);
    expect(summaryChoicePending(cm)).toBe(false);
    expect(parent._summaryMode).toBeUndefined();
    expect(readStoredSummaryMode(parent)).toBeNull();
  });

  it('stores none as a mode and reapplies it by removing the footer', () => {
    localStorage.clear();
    const parent = summaryParent();
    expect(writeStoredSummaryMode(parent, 'none')).toBe('none');
    expect(readStoredSummaryMode(parent)).toBe('none');
    expect(applyStoredSummaryMode(parent)).toBe('none');
    expect(parent.table.options.columnCalcs).toBe('table');
    expect(parent.table.modules.columnCalcs.removeCalcs).toHaveBeenCalledTimes(1);

    clearStoredSummaryMode(parent);
    expect(readStoredSummaryMode(parent)).toBeNull();
  });
});
