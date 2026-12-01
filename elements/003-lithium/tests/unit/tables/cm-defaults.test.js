import { describe, expect, it, vi } from 'vitest';
import { restoreDefaultLayout } from '../../../src/tables/column-manager/cm-defaults.js';

vi.mock('../../../src/core/log.js', () => ({
  log: vi.fn(),
  Subsystems: { TABLE: 'TABLE' },
  Status: { INFO: 'INFO', WARN: 'WARN', ERROR: 'ERROR', DEBUG: 'DEBUG' },
}));

describe('restoreDefaultLayout', () => {
  it('puts the snapshotted columns back and resets summaries', () => {
    const setColumns = vi.fn();
    const setGroupBy = vi.fn();
    const table = {
      _defaultTableDef: {
        columnCalcs: 'group',
        columns: {
          name: {
            title: 'Name',
            field: 'name',
            coltype: 'string',
            visible: true,
            editable: false,
            width: 80,
          },
        },
      },
      tableDef: {
        columnCalcs: 'both',
        columns: {
          name: {
            title: 'Renamed',
            field: 'name',
            coltype: 'string',
            visible: false,
            editable: true,
            width: 400,
          },
        },
      },
      coltypes: {
        string: { align: 'left', editor: 'input', sorter: 'string' },
      },
      activeTemplateName: 'Wide',
      filtersVisible: false,
      createFilterEditorFunction: () => null,
      _sortColumnsByPriority: (columns) => columns,
      applyEditModeGate: () => {},
      buildSelectorColumn: () => ({ field: '_selector', title: '' }),
      applyResolvedColumnDefinitions(columns) {
        setColumns(columns);
      },
      table: {
        options: { columnCalcs: 'both' },
        setColumns,
        setGroupBy,
        modules: {
          columnCalcs: { removeCalcs: vi.fn(), reinitializeCalcs: vi.fn() },
        },
        recalc: vi.fn(),
      },
    };

    expect(restoreDefaultLayout(table)).toBe(true);
    expect(table.tableDef.columns.name.title).toBe('Name');
    expect(table.tableDef.columns.name.width).toBe(80);
    expect(table.activeTemplateName).toBeNull();
    expect(table._summaryMode).toBe('group');
    expect(table.table.options.columnCalcs).toBe('group');
    expect(setColumns).toHaveBeenCalled();
    const applied = setColumns.mock.calls[0][0];
    expect(applied[0].field).toBe('_selector');
    expect(applied.some((column) => column.field === 'name' && column.title === 'Name')).toBe(true);
    expect(setGroupBy).toHaveBeenCalledWith(false);
  });
});
