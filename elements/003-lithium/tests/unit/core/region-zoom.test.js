import { describe, it, expect, beforeEach } from 'vitest';
import {
  REGION_ZOOM_STORAGE_KEY,
  consumeWheel,
  defaultRegionZoom,
  ensureZoomLevelsSection,
  readRegionZoom,
  regionKeyAt,
  regionZoomLabel,
  resetRegionZoomForTests,
  setRegionLevel,
  beginRegionZoomSession,
  snapRegionZoom,
  storedRegionLevel,
  wheelNotchSteps,
  writeRegionZoom,
  zoomLevelBlocks,
  ZOOM_LEVELS_PAGE,
} from '../../../src/core/region-zoom.js';

function memoryStorage(initial = {}) {
  const data = { ...initial };
  return {
    data,
    getItem(key) {
      return Object.prototype.hasOwnProperty.call(data, key) ? data[key] : null;
    },
    setItem(key, value) {
      data[key] = String(value);
    },
  };
}

describe('region zoom store', () => {
  beforeEach(() => {
    resetRegionZoomForTests();
  });

  it('snaps onto the five percent grid inside 5% and 500%', () => {
    expect(snapRegionZoom(undefined)).toBe(1);
    expect(snapRegionZoom('nope')).toBe(1);
    expect(snapRegionZoom(0)).toBe(0.05);
    expect(snapRegionZoom(9)).toBe(5);
    expect(snapRegionZoom(1.02)).toBe(1);
    expect(snapRegionZoom(1.53)).toBe(1.55);
  });

  it('labels 100 percent at the default scale', () => {
    expect(regionZoomLabel(1)).toBe('100%');
    expect(regionZoomLabel(1.5)).toBe('150%');
  });

  it('keeps a missing or broken blob at 100 percent', () => {
    const empty = memoryStorage();
    expect(readRegionZoom(empty)).toEqual(defaultRegionZoom());
    const broken = memoryStorage({ [REGION_ZOOM_STORAGE_KEY]: '{oops' });
    expect(readRegionZoom(broken).menu).toBe(1);
    expect(readRegionZoom(broken).wheel).toBe('away');
  });

  it('writes only the browser key and drops unknown fields', () => {
    const storage = memoryStorage();
    const written = writeRegionZoom({
      menu: 1.5,
      mainToolbars: 1,
      secondaryToolbars: 2,
      tableContent: 1,
      tableNavigators: 0.5,
      wheel: 'toward',
      account: 'nope',
    }, storage);
    expect(Object.keys(storage.data)).toEqual([REGION_ZOOM_STORAGE_KEY]);
    const stored = JSON.parse(storage.data[REGION_ZOOM_STORAGE_KEY]);
    expect(stored.account).toBeUndefined();
    expect(stored.menu).toBe(1.5);
    expect(stored.wheel).toBe('toward');
    expect(written.wheel).toBe('toward');
    expect(readRegionZoom(storage).secondaryToolbars).toBe(2);
  });

  it('treats any wheel value other than toward as away', () => {
    const storage = memoryStorage({
      [REGION_ZOOM_STORAGE_KEY]: JSON.stringify({ menu: 1.2, wheel: 'sideways' }),
    });
    const state = readRegionZoom(storage);
    expect(state.menu).toBe(1.2);
    expect(state.wheel).toBe('away');
  });

  it('starts a sign-in at 100 percent for every configured level', () => {
    const storage = memoryStorage();
    writeRegionZoom({
      menu: 1.5,
      mainToolbars: 2,
      secondaryToolbars: 1.25,
      tableContent: 1.75,
      tableNavigators: 0.5,
      wheel: 'toward',
    }, storage);
    const started = beginRegionZoomSession(storage);
    expect(started.menu).toBe(1);
    expect(started.mainToolbars).toBe(1);
    expect(started.secondaryToolbars).toBe(1);
    expect(started.tableContent).toBe(1);
    expect(started.tableNavigators).toBe(1);
    expect(started.wheel).toBe('toward');
    const stored = JSON.parse(storage.data[REGION_ZOOM_STORAGE_KEY]);
    expect(stored.menu).toBe(1);
    expect(stored.tableNavigators).toBe(1);
    expect(started.reportEditor).toBe(1);
    expect(started.reportHtml).toBe(1);
    expect(started.reportPdf).toBe(1);
  });

  it('keeps a report fit ratio and snaps the HTML preview', () => {
    const storage = memoryStorage();
    const editor = storedRegionLevel({ exact: true }, 1.21);
    expect(editor).toBe(1.21);
    const state = setRegionLevel('reportEditor', 1.21, storage);
    expect(state.reportEditor).toBe(1.21);
    expect(setRegionLevel('reportHtml', 1.53, storage).reportHtml).toBe(1.55);
    expect(regionZoomLabel(1.21)).toBe('121%');
  });

  it('groups shell levels under Application and report levels under Reporting', () => {
    const blocks = zoomLevelBlocks();
    const groups = blocks.filter((block) => block.type === 'group').map((block) => block.label);
    expect(groups).toEqual(['Application', 'Reporting']);
    const reporting = blocks
      .filter((block) => block.type === 'level' && block.level.group === 'Reporting')
      .map((block) => block.level.key);
    expect(reporting).toEqual(['reportEditor', 'reportHtml', 'reportPdf']);
    expect(blocks[0]).toEqual({ type: 'group', label: 'Application' });
  });

  it('setRegionLevel stores the snapped scale in the given storage', () => {
    const storage = memoryStorage();
    const state = setRegionLevel('menu', 1.24, storage);
    expect(state.menu).toBe(1.25);
    expect(JSON.parse(storage.data[REGION_ZOOM_STORAGE_KEY]).menu).toBe(1.25);
    expect(setRegionLevel('unknown', 2, storage).menu).toBe(1.25);
  });
});

describe('region zoom wheel', () => {
  beforeEach(() => {
    document.body.innerHTML = `
      <aside id="sidebar">
        <div class="sidebar-header-gradient"><button id="sidebar-header"></button></div>
        <nav id="sidebar-menu"><button id="menu-btn"></button></nav>
        <div id="sidebar-radar-container"></div>
        <div class="sidebar-footer"><button id="sidebar-footer"></button></div>
      </aside>
      <div class="manager-slot-header"><button id="header-btn"></button></div>
      <div class="lithium-toolbar"><button id="tool-btn"></button></div>
      <div class="tabulator"><div id="cell"></div></div>
      <div class="lithium-navigator-container"><button id="nav-btn"></button></div>
      <div class="lithium-nav-popup"><button id="nav-menu"></button></div>
      <div id="reports-stage"><div class="tabulator"><button id="report-cell"></button></div></div>
      <div id="reports-page-html"><div id="preview-frame"></div></div>
      <div id="reports-pdf-stack"><button id="pdf-page"></button></div>
      <div id="photo-editor"><img id="photo" alt=""></div>
      <div id="plain"></div>
    `;
  });

  it('picks the innermost region and leaves owned surfaces alone', () => {
    expect(regionKeyAt(document.getElementById('menu-btn'))).toBe('menu');
    expect(regionKeyAt(document.getElementById('sidebar-header'))).toBe('');
    expect(regionKeyAt(document.getElementById('sidebar-footer'))).toBe('');
    expect(regionKeyAt(document.getElementById('sidebar-radar-container'))).toBe('');
    expect(regionKeyAt(document.getElementById('header-btn'))).toBe('mainToolbars');
    expect(regionKeyAt(document.getElementById('tool-btn'))).toBe('secondaryToolbars');
    expect(regionKeyAt(document.getElementById('cell'))).toBe('tableContent');
    expect(regionKeyAt(document.getElementById('nav-btn'))).toBe('tableNavigators');
    expect(regionKeyAt(document.getElementById('nav-menu'))).toBe('tableNavigators');
    expect(regionKeyAt(document.getElementById('report-cell'))).toBe('');
    expect(regionKeyAt(document.getElementById('preview-frame'))).toBe('reportHtml');
    expect(regionKeyAt(document.getElementById('pdf-page'))).toBe('');
    expect(regionKeyAt(document.getElementById('photo'))).toBe('');
    expect(regionKeyAt(document.getElementById('plain'))).toBe('');
    expect(regionKeyAt(null)).toBe('');
  });

  it('scroll up zooms in until the wheel preference is reversed', () => {
    const menu = document.getElementById('menu-btn');
    const away = consumeWheel(
      { ctrlKey: true, deltaY: -120, deltaMode: 0, target: menu },
      defaultRegionZoom(),
    );
    expect(away.handled).toBe(true);
    expect(away.changed).toBe(true);
    expect(away.state.menu).toBe(1.05);

    const toward = consumeWheel(
      { ctrlKey: true, deltaY: -120, deltaMode: 0, target: menu },
      { ...defaultRegionZoom(), wheel: 'toward' },
    );
    expect(toward.state.menu).toBe(0.95);
  });

  it('ignores a wheel that is not holding Ctrl', () => {
    const result = consumeWheel(
      { ctrlKey: false, deltaY: -120, deltaMode: 0, target: document.getElementById('cell') },
      defaultRegionZoom(),
    );
    expect(result.handled).toBe(false);
    expect(result.state.tableContent).toBe(1);
  });

  it('accumulates a trackpad flick until one notch', () => {
    const first = wheelNotchSteps(40, 0, 0);
    expect(first.steps).toBe(0);
    expect(first.remainder).toBe(40);
    const second = wheelNotchSteps(70, 0, first.remainder);
    expect(second.steps).toBe(1);
    expect(second.remainder).toBe(10);
  });

  it('does not step the report page', () => {
    const result = consumeWheel(
      { ctrlKey: true, deltaY: -120, deltaMode: 0, target: document.getElementById('report-cell') },
      defaultRegionZoom(),
    );
    expect(result.handled).toBe(false);
  });

  it('steps the HTML preview', () => {
    const result = consumeWheel(
      { ctrlKey: true, deltaY: -120, deltaMode: 0, target: document.getElementById('preview-frame') },
      defaultRegionZoom(),
    );
    expect(result.handled).toBe(true);
    expect(result.state.reportHtml).toBe(1.05);
    expect(result.state.reportEditor).toBe(1);
  });
});

describe('zoom levels profile row', () => {
  it('appends the page when the lookup omits it and leaves an existing row', () => {
    const added = ensureZoomLevelsSection([{ index: -1, label: 'Account' }]);
    expect(added).toHaveLength(2);
    expect(added[1].index).toBe(ZOOM_LEVELS_PAGE.index);
    expect(added[1].section).toBe('User Interface');
    expect(added[1].label).toBe('Zoom Levels');
    const again = ensureZoomLevelsSection(added);
    expect(again).toBe(added);
  });
});
