import { describe, expect, it, vi } from 'vitest';
import { buildSelectorColumn } from '../../../src/tables/columns/column-management.js';
import { toggleColumnManager } from '../../../src/tables/column-manager/cm-integration.js';

function hostTable(className) {
  const popup = document.createElement('div');
  popup.className = className;
  const container = document.createElement('div');
  popup.appendChild(container);
  document.body.appendChild(popup);
  return {
    cssPrefix: 'lithium',
    container,
    primaryKeyField: ['id'],
    toggleColumnManager: vi.fn(),
  };
}

describe('Column Manager selector chooser', () => {
  it('labels the chooser on a normal table Column Manager', () => {
    const container = document.createElement('div');
    const column = buildSelectorColumn({
      cssPrefix: 'lithium',
      container,
      primaryKeyField: ['id'],
    });
    const header = column.titleFormatter();
    expect(header.title).toBe('Column Manager');
    expect(header.querySelector('fa')).toBeTruthy();
  });

  it('uses the same chooser icon inside a Column Manager', () => {
    const table = hostTable('col-manager-popup');
    const header = buildSelectorColumn(table).titleFormatter();
    expect(header.title).toBe('Column Manager Manager');
    expect(header.className).toBe('lithium-col-chooser-btn');
    expect(header.querySelector('fa')).toBeTruthy();
    expect(header.querySelector('svg')).toBeNull();
    table.container.parentElement.remove();
  });

  it('omits the chooser on the Column Manager Manager', () => {
    const table = hostTable('col-manager-popup depth-2');
    const header = buildSelectorColumn(table).titleFormatter();
    expect(header.querySelector('fa')).toBeNull();
    expect(header.classList.contains('lithium-col-chooser-btn')).toBe(false);
    table.container.parentElement.remove();
  });

  it('does not open a third column manager from the Column Manager Manager', async () => {
    const table = hostTable('col-manager-popup depth-2');
    const stopPropagation = vi.fn();
    await toggleColumnManager(table, { stopPropagation }, { getElement: () => table.container });
    expect(stopPropagation).toHaveBeenCalledOnce();
    expect(table.columnManager).toBeUndefined();
    table.container.parentElement.remove();
  });
});
