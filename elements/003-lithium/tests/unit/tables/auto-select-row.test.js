import { describe, expect, it, vi } from 'vitest';
import { autoSelectRow } from '../../../src/tables/data/data-loading.js';

describe('autoSelectRow', () => {
  it('does not select a row while the table is restoring its own selection', () => {
    const select = vi.fn();
    const table = {
      _ignoreAutoSelect: true,
      table: {
        getRows: () => [{ select, getData: () => ({ key_idx: 1 }) }],
        getSelectedRows: () => [],
        blockRedraw: () => {},
        restoreRedraw: () => {},
      },
      primaryKeyField: ['key_idx'],
    };

    autoSelectRow(table, null);

    expect(select).not.toHaveBeenCalled();
  });
});
