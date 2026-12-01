/**
 * Editor view scale. Fit, the zoom buttons, and Ctrl or Cmd plus the
 * wheel write the Reporting "Main editor" zoom level. The profile
 * slider writes that same level. The number is not stored on the
 * definition. Scroll up zooms in unless Zoom Levels reverses the wheel.
 */

import { log, Subsystems, Status } from '../../core/log.js';
import { getRegionZoom, setRegionLevel, subscribeRegionZoom } from '../../core/region-zoom.js';
import { pageFrame } from './canvas.js';
import { RULER_SIZE } from './rulers.js';
import {
  fitWidthScale,
  formatViewScale,
  readViewScale,
  stepViewScale,
  viewScaleLabel,
  wheelViewScaleDirection,
  wheelZoomHeld,
} from './scale.js';

export const reportViewMethods = {
  _paneWidth() {
    const stage = this.elements.stage;
    if (!stage) return 0;
    const body = stage.querySelector('.reports-stage-body');
    const style = body ? getComputedStyle(body) : null;
    const pad = style
      ? (Number.parseFloat(style.paddingLeft) || 0) + (Number.parseFloat(style.paddingRight) || 0)
      : 0;
    return Math.max(0, stage.clientWidth - pad);
  },

  _fitScale(doc) {
    const frame = pageFrame(doc);
    if (!frame || frame.omitted || frame.error || !(frame.contentWidthPx > 0)) return 1;
    const sides = this._rulerSides(doc);
    const bars = (sides.left ? RULER_SIZE : 0) + (sides.right ? RULER_SIZE : 0);
    return fitWidthScale(this._paneWidth(), frame.contentWidthPx + bars);
  },

  /**
   * The open scale, or the stored zoom level when a new document
   * has not chosen one yet. A stored level counts as a choice, so
   * opening the editor does not refit over 100%.
   * @param {object} doc
   * @returns {number}
   */
  _currentScale(doc) {
    if (this._scale > 0) return this._scale;
    const stored = getRegionZoom().reportEditor;
    if (stored > 0) {
      this._scale = stored;
      this._scaleChosen = true;
      return stored;
    }
    if (!(this._paneWidth() > 0)) return 1;
    this._scale = this._fitScale(doc);
    return this._scale;
  },

  _setScale(scale, chosen) {
    const text = formatViewScale(scale);
    const next = Number(text);
    if (!(next > 0)) return;
    this._scale = next;
    if (chosen) this._scaleChosen = true;
    const canvas = this.elements.stage && this.elements.stage.querySelector('.reports-canvas');
    if (canvas) canvas.style.setProperty('--reports-scale', text);
    this._syncZoom();
    if (this._zoomEcho) return;
    if (Math.abs(getRegionZoom().reportEditor - next) < 0.001) return;
    this._zoomEcho = true;
    setRegionLevel('reportEditor', next);
    this._zoomEcho = false;
  },

  _syncZoom() {
    const canvas = this.elements.stage && this.elements.stage.querySelector('.reports-canvas');
    const hasSheet = Boolean(canvas && canvas.querySelector('.reports-sheet'));
    const scale = this._scale > 0 ? this._scale : readViewScale(canvas);
    if (this.elements.zoomLabel) this.elements.zoomLabel.textContent = viewScaleLabel(scale);
    if (this.elements.zoomOutBtn) {
      this.elements.zoomOutBtn.disabled = !hasSheet || stepViewScale(scale, -1) === scale;
    }
    if (this.elements.zoomInBtn) {
      this.elements.zoomInBtn.disabled = !hasSheet || stepViewScale(scale, 1) === scale;
    }
    if (this.elements.fitBtn) this.elements.fitBtn.disabled = !hasSheet;
    if (this.elements.zoom100Btn) this.elements.zoom100Btn.disabled = !hasSheet;
  },

  _fitWidth() {
    if (this._closed || !this.doc) return;
    this._scaleChosen = false;
    const scale = this._fitScale(this.doc);
    this._setScale(scale);
    log(Subsystems.MANAGER, Status.INFO, `[Reports] View scale ${viewScaleLabel(scale)}`);
  },

  _zoom100() {
    if (this._closed || !this.doc) return;
    this._setScale(1, true);
    log(Subsystems.MANAGER, Status.INFO, '[Reports] View scale 100%');
  },

  _zoomBy(direction) {
    if (this._closed || !this.doc) return;
    const canvas = this.elements.stage && this.elements.stage.querySelector('.reports-canvas');
    const current = this._scale > 0 ? this._scale : readViewScale(canvas);
    const next = stepViewScale(current, direction);
    if (next === current) return;
    this._setScale(next, true);
    log(Subsystems.MANAGER, Status.INFO, `[Reports] View scale ${viewScaleLabel(next)}`);
  },

  _wheelZoom(event) {
    if (this._closed || !this.doc || !event.target || !event.target.closest) return;
    if (!event.target.closest('#reports-page')) return;
    if (!wheelZoomHeld(event)) return;
    let direction = wheelViewScaleDirection(event.deltaY);
    if (!direction) return;
    if (getRegionZoom().wheel === 'toward') direction = -direction;
    event.preventDefault();
    this._zoomBy(direction);
  },

  _dropPane() {
    if (this._paneWatch) this._paneWatch.disconnect();
    this._paneWatch = null;
    this._unsubscribeZoom?.();
    this._unsubscribeZoom = null;
  },

  _watchPane() {
    this._dropPane();
    this._unsubscribeZoom = subscribeRegionZoom((state) => {
      if (this._closed || this._zoomEcho) return;
      const next = state.reportEditor;
      if (!(next > 0) || Math.abs(next - this._scale) < 0.001) return;
      this._zoomEcho = true;
      this._setScale(next, true);
      this._zoomEcho = false;
    });
    if (this._closed || !this.elements.stage || typeof ResizeObserver !== 'function') return;
    this._paneWatch = new ResizeObserver(() => {
      if (this._closed || this._scaleChosen || !this.doc) return;
      if (!(this._paneWidth() > 0)) return;
      this._setScale(this._fitScale(this.doc));
    });
    this._paneWatch.observe(this.elements.stage);
  },
};
