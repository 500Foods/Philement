import { readFileSync } from 'node:fs';
import { resolve } from 'node:path';
import { beforeEach, describe, expect, it } from 'vitest';
import {
  getRegionZoom,
  resetRegionZoomForTests,
  setRegionLevel,
  setRegionWheel,
} from '../../../src/core/region-zoom.js';
import { ZoomLevelsPage } from '../../../src/managers/profile-manager/pages/zoom-levels/page-zoom-levels.js';

function pageFromTemplate() {
  const html = readFileSync(
    resolve(process.cwd(), 'src/managers/profile-manager/pages/zoom-levels/page-zoom-levels.html'),
    'utf8',
  );
  const host = document.createElement('div');
  host.innerHTML = html;
  return host.firstElementChild;
}

describe('Zoom Levels page', () => {
  beforeEach(() => {
    localStorage.clear();
    resetRegionZoomForTests();
  });

  it('groups Application, Reporting, and Scrollwheel', async () => {
    const container = pageFromTemplate();
    const page = new ZoomLevelsPage();
    await page.init(container, {});

    const captions = [...container.querySelectorAll('.zoom-levels-caption')].map((node) => node.textContent);
    expect(captions).toEqual([
      'Zoom Levels: Application',
      'Zoom Levels: Reporting',
      'Zoom Levels: Scrollwheel',
    ]);

    const panels = container.querySelectorAll('.zoom-levels-panel');
    expect([...panels[0].querySelectorAll('input')].map((input) => input.dataset.zoom)).toEqual([
      'menu', 'mainToolbars', 'secondaryToolbars', 'tableContent', 'tableNavigators',
    ]);
    expect([...panels[1].querySelectorAll('input')].map((input) => input.dataset.zoom)).toEqual([
      'reportEditor', 'reportHtml', 'reportPdf',
    ]);
    expect(container.querySelector('#zoom-levels-wheel').className).toContain('zoom-levels-wheel');
    const reset = container.querySelector('#zoom-levels-reset');
    expect(reset.textContent).toBe('Reset Zoom Levels');
    expect(reset.classList.contains('btn-primary')).toBe(true);

    page.destroy();
  });

  it('keeps the tracks at 400px and the wheel at its own width', () => {
    const css = readFileSync(
      resolve(process.cwd(), 'src/managers/profile-manager/pages/zoom-levels/page-zoom-levels.css'),
      'utf8',
    );
    expect(css).toMatch(/\.zoom-levels-slider\s*\{[^}]*width:\s*400px/);
    expect(css).toMatch(/::-webkit-slider-runnable-track\s*\{[^}]*height:\s*16px/);
    expect(css).toMatch(/\.zoom-levels-wheel\s*\{[^}]*background-position:\s*right/);
    expect(css).toMatch(/\.zoom-levels-row:nth-child\(odd\)/);
    expect(css).toMatch(/grid-template-columns:\s*12rem 400px 4rem/);
  });

  it('resets every level to 100% and keeps the wheel direction', async () => {
    const container = pageFromTemplate();
    const page = new ZoomLevelsPage();
    await page.init(container, {});

    setRegionLevel('menu', 1.6);
    setRegionLevel('reportPdf', 2.5);
    setRegionWheel('toward');
    container.querySelector('#zoom-levels-reset').click();

    const state = getRegionZoom();
    expect(state.menu).toBe(1);
    expect(state.mainToolbars).toBe(1);
    expect(state.secondaryToolbars).toBe(1);
    expect(state.tableContent).toBe(1);
    expect(state.tableNavigators).toBe(1);
    expect(state.reportEditor).toBe(1);
    expect(state.reportHtml).toBe(1);
    expect(state.reportPdf).toBe(1);
    expect(state.wheel).toBe('toward');
    expect(container.querySelector('#zoom-level-menu').value).toBe('1');
    expect(container.querySelector('[data-zoom-value="menu"]').textContent).toBe('100%');
    expect(container.querySelector('[data-zoom-value="reportPdf"]').textContent).toBe('100%');
    expect(container.querySelector('#zoom-levels-wheel').value).toBe('toward');

    page.destroy();
  });
});
