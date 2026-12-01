import { describe, expect, it } from 'vitest';
import {
  fitHeaderResizeHandles,
  installHeaderHandleFix,
  trackHeaderResizeHandles,
} from '../../src/tables/events/event-handlers.js';

function columnWithHandle(handleHeight) {
  const root = document.createElement('div');
  const header = document.createElement('div');
  header.className = 'tabulator-header';
  const headers = document.createElement('div');
  headers.className = 'tabulator-headers';
  const col = document.createElement('div');
  col.className = 'tabulator-col';
  const handle = document.createElement('span');
  handle.className = 'tabulator-col-resize-handle';
  handle.style.height = handleHeight;
  headers.append(col, handle);
  header.append(headers);
  root.append(header);
  return { root, headers, col, handle };
}

describe('header resize handles under table zoom', () => {
  it('replaces a zoomed handle height with the column layout height', () => {
    const { root, headers, col, handle } = columnWithHandle('32px');
    headers.style.height = '51px';
    Object.defineProperty(col, 'offsetHeight', { configurable: true, value: 20 });
    fitHeaderResizeHandles(root);
    expect(handle.style.height).toBe('20px');
    expect(headers.style.height).toBe('');
  });

  it('leaves a neighbour that is not a resize handle alone', () => {
    const root = document.createElement('div');
    const header = document.createElement('div');
    header.className = 'tabulator-header';
    const col = document.createElement('div');
    col.className = 'tabulator-col';
    const other = document.createElement('div');
    other.style.height = '32px';
    header.append(col, other);
    root.append(header);
    Object.defineProperty(col, 'offsetHeight', { configurable: true, value: 20 });
    fitHeaderResizeHandles(root);
    expect(other.style.height).toBe('32px');
  });

  it('fits the handles again after Tabulator aligns the header', () => {
    const { root, col, handle } = columnWithHandle('32px');
    Object.defineProperty(col, 'offsetHeight', { configurable: true, value: 48 });
    const tabulator = {
      element: root,
      columnManager: {
        verticalAlignHeaders() {
          handle.style.height = '77px';
        },
      },
    };
    installHeaderHandleFix(tabulator);
    expect(handle.style.height).toBe('48px');
    tabulator.columnManager.verticalAlignHeaders();
    expect(handle.style.height).toBe('48px');
    installHeaderHandleFix(tabulator);
    expect(tabulator.columnManager._lithiumHeaderHandleFix).toBe(true);
  });

  it('follows the column height while the filter row closes', async () => {
    const { root, col, handle } = columnWithHandle('49px');
    let offset = 49;
    Object.defineProperty(col, 'offsetHeight', { configurable: true, get: () => offset });
    const stop = trackHeaderResizeHandles(root, 1000);
    offset = 30;
    await new Promise((resolve) => requestAnimationFrame(resolve));
    expect(handle.style.height).toBe('30px');
    stop();
    offset = 21;
    await new Promise((resolve) => requestAnimationFrame(resolve));
    expect(handle.style.height).toBe('30px');
  });

  it('fits again on the next frame after the header is aligned', async () => {
    const { root, col, handle } = columnWithHandle('32px');
    let offset = 48;
    Object.defineProperty(col, 'offsetHeight', { configurable: true, get: () => offset });
    const tabulator = {
      element: root,
      columnManager: {
        verticalAlignHeaders() {
          handle.style.height = '34px';
        },
      },
    };
    installHeaderHandleFix(tabulator);
    tabulator.columnManager.verticalAlignHeaders();
    expect(handle.style.height).toBe('48px');
    offset = 21;
    handle.style.height = '34px';
    await new Promise((resolve) => requestAnimationFrame(resolve));
    expect(handle.style.height).toBe('21px');
  });
});
