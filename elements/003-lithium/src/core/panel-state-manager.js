/**
 * PanelStateManager - Persistent state for collapsible panels
 *
 * Saves and restores:
 * - Panel collapsed state
 * - Panel width
 *
 * @module core/panel-state-manager
 */

/**
 * PanelStateManager - Handles localStorage persistence for panel state
 *
 * Storage keys follow the pattern:
 *   - `{storageKey}_collapsed` — Boolean (true/false)
 *   - `{storageKey}_width` — Integer (pixel width)
 */
export class PanelStateManager {
  /**
   * Create a PanelStateManager instance
   * @param {string} storageKey - Base key for localStorage (e.g., 'lithium_style_left')
   */
  constructor(storageKey) {
    this.storageKey = storageKey;
    this.collapsedKey = `${storageKey}_collapsed`;
    this.widthKey = `${storageKey}_width`;
  }

  /**
   * Save collapsed state to localStorage
   * @param {boolean} collapsed - Whether the panel is collapsed
   */
  saveCollapsed(collapsed) {
    try {
      localStorage.setItem(this.collapsedKey, JSON.stringify(collapsed));
      // console.log(`[PanelState] SAVE collapsed "${collapsed}" key="${this.collapsedKey}"`);
    } catch (e) {
      console.error(`[PanelState] FAILED to save collapsed: ${e?.message}`, { key: this.collapsedKey, collapsed });
    }
  }

  /**
   * Load collapsed state from localStorage
   * @param {boolean} defaultValue - Default value if not stored
   * @returns {boolean} The stored collapsed state or default
   */
  loadCollapsed(defaultValue = false) {
    try {
      const stored = localStorage.getItem(this.collapsedKey);
      // console.log(`[PanelState] LOAD collapsed key="${this.collapsedKey}" stored="${stored}" default=${defaultValue}`);
      if (stored != null) {
        return JSON.parse(stored);
      }
    } catch {
      // Invalid JSON or localStorage not available
    }
    return defaultValue;
  }

  /**
   * Save panel width to localStorage
   * @param {number} widthPx - Panel width in pixels
   */
  saveWidth(widthPx) {
    try {
      const val = String(Math.round(widthPx));
      localStorage.setItem(this.widthKey, val);
      // console.log(`[PanelState] SAVE width "${val}" key="${this.widthKey}"`);
    } catch (e) {
      console.error(`[PanelState] FAILED to save width: ${e?.message}`, { key: this.widthKey, widthPx });
    }
  }

  /**
   * Load panel width from localStorage
   * @param {number} defaultValue - Default width if not stored
   * @returns {number} The stored width or default
   */
  loadWidth(defaultValue = 280) {
    try {
      const stored = localStorage.getItem(this.widthKey);
      // console.log(`[PanelState] LOAD width key="${this.widthKey}" stored="${stored}" default=${defaultValue}`);
      if (stored != null) {
        const px = parseInt(stored, 10);
        if (!isNaN(px) && px >= 100) {
          return px;
        }
      }
    } catch {
      // localStorage not available
    }
    return defaultValue;
  }

  /**
   * Clear all stored state for this panel
   */
  clear() {
    try {
      localStorage.removeItem(this.collapsedKey);
      localStorage.removeItem(this.widthKey);
    } catch {
      // localStorage may not be available
    }
  }
}

export default PanelStateManager;
