import { beforeEach, describe, expect, it, vi } from 'vitest';
import {
  clearSharedColumnManagerLayout,
  layoutFromTemplateColumns,
  overlaySharedColumnManagerLayout,
  publishColumnManagerLayout,
  readSharedColumnManagerLayout,
} from '../../../src/tables/column-manager/cm-shared-layout.js';

describe('shared Column Manager layout', () => {
  beforeEach(() => {
    localStorage.clear();
  });

  it('stores an explicit width as both width and minWidth', () => {
    const layout = layoutFromTemplateColumns({
      visible: { title: 'Vis', width: 28, hozAlign: 'center', headerHozAlign: 'center', visible: true },
      _selector: { width: 16 },
    });
    expect(layout.order).toEqual(['visible']);
    expect(layout.columns.visible).toEqual({
      title: 'Vis',
      visible: true,
      hozAlign: 'center',
      headerHozAlign: 'center',
      width: 28,
      minWidth: 28,
    });
  });

  it('overlays the saved layout onto every Column Manager definition', () => {
    publishColumnManagerLayout({
      visible: { title: 'Vis', width: 28, hozAlign: 'center', headerHozAlign: 'center' },
      field_name: { title: 'Field', width: 140, hozAlign: 'left', headerHozAlign: 'left' },
    });

    const overlaid = overlaySharedColumnManagerLayout({
      columns: {
        drag_handle: { field: 'drag_handle', width: 16, frozen: true },
        visible: { field: 'visible', title: 'Vis', width: 46, hozAlign: 'center' },
        field_name: { field: 'field_name', title: 'Field Name', minWidth: 120 },
      },
    });

    expect(Object.keys(overlaid.columns)).toEqual(['visible', 'field_name', 'drag_handle']);
    expect(overlaid.columns.visible.width).toBe(28);
    expect(overlaid.columns.visible.minWidth).toBe(28);
    expect(overlaid.columns.visible.hozAlign).toBe('center');
    expect(overlaid.columns.drag_handle.frozen).toBe(true);
    expect(readSharedColumnManagerLayout().columns.field_name.width).toBe(140);
  });

  it('pushes the layout onto every open Column Manager grid', () => {
    const applyTemplateColumns = vi.fn();
    const popup = document.createElement('div');
    popup.className = 'col-manager-popup';
    popup._columnManagerInstance = {
      columnTable: {
        applyTemplateColumns,
        tableDef: { columns: { visible: { field: 'visible', width: 46 } } },
      },
    };
    document.body.appendChild(popup);

    publishColumnManagerLayout({
      visible: { title: 'Shown', width: 32, hozAlign: 'center', headerHozAlign: 'center', visible: true },
    });

    expect(applyTemplateColumns).toHaveBeenCalledOnce();
    expect(popup._columnManagerInstance.columnTable.tableDef.columns.visible).toMatchObject({
      title: 'Shown',
      width: 32,
      minWidth: 32,
      hozAlign: 'center',
    });
    popup.remove();
    clearSharedColumnManagerLayout();
  });
});
