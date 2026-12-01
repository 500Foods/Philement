import { afterEach, beforeEach, describe, expect, it } from 'vitest';
import { getRegionZoom, resetRegionZoomForTests, setRegionLevel } from '../../src/core/region-zoom.js';
import { ReportPdfPage } from '../../src/managers/reports/reports-pdf.js';

describe('PDF preview zoom level', () => {
  let page;

  beforeEach(() => {
    resetRegionZoomForTests();
    localStorage.removeItem('lithium_zoom_regions');
    document.body.innerHTML = '<div id="pdf-root"></div>';
  });

  afterEach(() => {
    page?.destroy();
    document.body.innerHTML = '';
  });

  it('opens at the stored level and follows the slider', () => {
    setRegionLevel('reportPdf', 1.5);
    page = new ReportPdfPage({ container: document.getElementById('pdf-root') });
    expect(page.settings.mode).toBe('scale');
    expect(page.settings.scale).toBe(1.5);
    setRegionLevel('reportPdf', 2);
    expect(page.settings.scale).toBe(2);
    expect(page.settings.mode).toBe('scale');
    expect(getRegionZoom().reportPdf).toBe(2);
  });
});
