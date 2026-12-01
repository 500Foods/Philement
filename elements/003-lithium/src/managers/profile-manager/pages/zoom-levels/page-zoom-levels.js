/**
 * Profile Manager - Zoom Levels (index -18)
 *
 * Sliders write this browser's regional zoom. Nothing is sent to the account.
 */

import { BaseSettingsPage } from '../settings-page-base.js';
import {
  getRegionZoom,
  regionLevelBounds,
  regionZoomLabel,
  setRegionLevel,
  setRegionWheel,
  subscribeRegionZoom,
  zoomLevelBlocks,
} from '../../../../core/region-zoom.js';

export class ZoomLevelsPage extends BaseSettingsPage {
  constructor(options = {}) {
    super({ ...options, index: -18 });
    this._unsubscribe = null;
    this._onInput = (event) => this._onControl(event);
  }

  /**
   * The scales are already stored as the slider moves.
   * @returns {boolean}
   */
  canSave() {
    return false;
  }

  async onInit() {
    this._renderRows();
    this._paint();
    this.container.addEventListener('input', this._onInput);
    this.container.addEventListener('change', this._onInput);
    this._unsubscribe = subscribeRegionZoom(() => this._paint());
  }

  onShow() {
    this._paint();
  }

  destroy() {
    this.container?.removeEventListener('input', this._onInput);
    this.container?.removeEventListener('change', this._onInput);
    this._unsubscribe?.();
    this._unsubscribe = null;
  }

  _renderRows() {
    const list = this.container.querySelector('#zoom-levels-list');
    if (!list) return;
    list.replaceChildren();
    for (const block of zoomLevelBlocks()) {
      if (block.type === 'group') {
        const heading = document.createElement('h4');
        heading.className = 'zoom-levels-group';
        heading.textContent = block.label;
        list.append(heading);
        continue;
      }
      const level = block.level;
      const bounds = regionLevelBounds(level);
      const row = document.createElement('div');
      row.className = 'zoom-levels-row';

      const label = document.createElement('label');
      label.className = 'form-label';
      label.htmlFor = `zoom-level-${level.key}`;
      label.textContent = level.label;

      const input = document.createElement('input');
      input.type = 'range';
      input.className = 'zoom-levels-slider';
      input.id = `zoom-level-${level.key}`;
      input.dataset.zoom = level.key;
      input.min = String(bounds.min);
      input.max = String(bounds.max);
      input.step = String(bounds.step);

      const value = document.createElement('span');
      value.className = 'zoom-levels-value';
      value.dataset.zoomValue = level.key;

      row.append(label, input, value);
      list.append(row);
    }
  }

  _paint() {
    if (!this.container) return;
    const state = getRegionZoom();
    for (const block of zoomLevelBlocks()) {
      if (block.type !== 'level') continue;
      const level = block.level;
      const bounds = regionLevelBounds(level);
      const input = this.container.querySelector(`[data-zoom="${level.key}"]`);
      const value = this.container.querySelector(`[data-zoom-value="${level.key}"]`);
      const raw = Number(state[level.key]);
      const shown = Math.min(bounds.max, Math.max(bounds.min, Number.isFinite(raw) ? raw : 1));
      if (input && document.activeElement !== input) input.value = String(shown);
      if (value) value.textContent = regionZoomLabel(state[level.key]);
    }
    const wheel = this.container.querySelector('#zoom-levels-wheel');
    if (wheel && document.activeElement !== wheel) wheel.value = state.wheel;
  }

  _onControl(event) {
    const target = event.target;
    if (!(target instanceof HTMLElement)) return;
    if (target.id === 'zoom-levels-wheel') {
      setRegionWheel(target.value);
      return;
    }
    const key = target.dataset.zoom;
    if (!key) return;
    setRegionLevel(key, target.value);
    const value = this.container.querySelector(`[data-zoom-value="${key}"]`);
    if (value) value.textContent = regionZoomLabel(target.value);
  }
}

export default ZoomLevelsPage;
