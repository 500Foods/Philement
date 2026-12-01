import { afterEach, describe, expect, it } from 'vitest';
import { resetRegionZoomForTests, setRegionLevel } from '../../src/core/region-zoom.js';
import { applyPanelWidth, choosePanelWidth, getWidthForMode } from '../../src/tables/persistence/panel-width.js';
import { setTableWidth } from '../../src/tables/settings/table-settings.js';
import {
  scaledTableWidth,
  TABLE_POPUP_WIDTH_BASE,
  TABLE_WIDTH_BASE,
  tableWidthCss,
} from '../../src/tables/settings/table-widths.js';

afterEach(() => {
  resetRegionZoomForTests();
  localStorage.removeItem('lithium_zoom_regions');
  localStorage.removeItem('width_test_width_mode');
  localStorage.removeItem('width_test_width_dragged');
});

describe('navigator width modes', () => {
  it('keeps the 100% wrap widths', () => {
    expect(scaledTableWidth('narrow')).toBe(160);
    expect(scaledTableWidth('compact')).toBe(314);
    expect(scaledTableWidth('normal')).toBe(468);
    expect(scaledTableWidth('wide')).toBe(622);
    expect(scaledTableWidth('auto')).toBeNull();
    expect(tableWidthCss('compact')).toBe('calc(314px * var(--li-zoom-table-navigators, 1))');
  });

  it('multiplies each named width by the navigator zoom', () => {
    setRegionLevel('tableNavigators', 2);
    expect(getWidthForMode('narrow')).toBe(320);
    expect(getWidthForMode('compact')).toBe(628);
    expect(getWidthForMode('normal')).toBe(936);
    expect(getWidthForMode('wide')).toBe(1244);
    expect(getWidthForMode('auto')).toBeNull();
    expect(scaledTableWidth('compact', 1.5)).toBe(471);
    expect(scaledTableWidth('narrow', 2, TABLE_POPUP_WIDTH_BASE)).toBe(328);
  });

  it('writes a live calc on the panel and remembers the scaled pixels', () => {
    const saved = [];
    const panel = document.createElement('div');
    document.body.appendChild(panel);
    const table = {
      storageKey: 'width_test',
      panel,
      panelStateManager: { saveWidth: (px) => saved.push(px) },
    };

    applyPanelWidth(table, 'compact');
    expect(panel.style.width).toContain('314px');
    expect(panel.style.width).toContain('--li-zoom-table-navigators');
    expect(saved).toEqual([314]);

    setRegionLevel('tableNavigators', 2);
    applyPanelWidth(table, 'compact');
    expect(saved).toEqual([314, 628]);
    expect(TABLE_WIDTH_BASE.compact).toBe(314);
  });

  it('keeps a dragged embedded width and lets a named mode win', () => {
    const panel = document.createElement('div');
    const table = {
      storageKey: 'width_test',
      panel,
      preferSavedPixels: true,
      tableWidthMode: 'wide',
      panelStateManager: { loadWidth: () => 840 },
    };
    expect(choosePanelWidth(table, null)).toEqual({ mode: 'wide' });
    localStorage.setItem('width_test_width_dragged', '1');
    expect(choosePanelWidth(table, null)).toEqual({ pixels: 840 });
    expect(choosePanelWidth(table, 'compact')).toEqual({ mode: 'compact' });
    localStorage.removeItem('width_test_width_dragged');
  });

  it('leaves auto on the settings path and scales a named pick', () => {
    const panel = document.createElement('div');
    const table = { storageKey: 'width_test', panel };
    setTableWidth(table, 'auto');
    expect(panel.style.width).toBe('auto');
    expect(panel.style.flex).toBe('1 1 0%');

    setRegionLevel('tableNavigators', 2);
    setTableWidth(table, 'wide');
    expect(panel.style.width).toContain('622px');
    expect(panel.style.width).toContain('--li-zoom-table-navigators');
    expect(panel.style.flex).toBe('0 0 auto');
    expect(table.tableWidthMode).toBe('wide');
  });
});
