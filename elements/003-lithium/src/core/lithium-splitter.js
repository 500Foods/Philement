/**
 * LithiumSplitter - Reusable Panel Splitter Component
 *
 * A draggable splitter for resizable panels. Supports:
 * - Horizontal resizing (left/right)
 * - Touch events for mobile
 * - Hover and active visual states
 * - Collapse/expand functionality
 * - Configurable min/max widths
 * - Callbacks for resize events
 * - Automatic width-mode clearing when user manually resizes
 *
 * Usage:
 *   import { LithiumSplitter } from './core/lithium-splitter.js';
 *
 *   const splitter = new LithiumSplitter({
 *     element: document.getElementById('splitter'),
 *     leftPanel: document.getElementById('left-panel'),
 *     rightPanel: document.getElementById('right-panel'),
 *     minWidth: 150,
 *     maxWidth: 500,
 *     onResize: (width) => { ... },
 *   });
 *
 * @module core/lithium-splitter
 */

export class LithiumSplitter {
  /**
   * Create a LithiumSplitter instance
   * @param {Object} options - Configuration options
   */
  constructor(options) {
    this.element = options.element;
    this.leftPanel = options.leftPanel;
    this.rightPanel = options.rightPanel || null;

    // Size constraints
    this.minWidth = options.minWidth || 150;
    this.maxWidth = options.maxWidth || 500;

    // LithiumTable instance(s) whose tableWidthMode should be cleared on manual resize.
    // Accepts a single LithiumTable or an array. When the user drags the splitter,
    // tableWidthMode is set to null so the Width popup shows no checkmark.
    this.tables = options.tables
      ? (Array.isArray(options.tables) ? options.tables : [options.tables])
      : [];

    // State
    this.isResizing = false;
    this.startX = 0;
    this.startWidth = 0;

    // Callbacks
    this.onResize = options.onResize || null;
    this.onResizeEnd = options.onResizeEnd || null;

    // Bind methods
    this._onMouseDown = this._onMouseDown.bind(this);
    this._onMouseMove = this._onMouseMove.bind(this);
    this._onMouseUp = this._onMouseUp.bind(this);
    this._onTouchStart = this._onTouchStart.bind(this);
    this._onTouchMove = this._onTouchMove.bind(this);
    this._onTouchEnd = this._onTouchEnd.bind(this);

    // Setup
    this._attachListeners();
  }

  /**
   * Clear tableWidthMode on associated LithiumTable instances.
   * Called when the user manually drags the splitter so that the
   * Width popup checkmark is cleared (the width no longer matches any preset).
   * Also clears the localStorage entry so that on reload, the manually
   * adjusted width (from PanelStateManager) is used instead of the old preset.
   * @private
   */
  _clearWidthModes() {
    for (const t of this.tables) {
      if (t) {
        t.tableWidthMode = null;
        // Also clear the persisted width mode from localStorage
        // so that setupPersistence() doesn't restore the old preset on reload
        if (t.storageKey) {
          try {
            localStorage.removeItem(`${t.storageKey}_width_mode`);
          } catch {
            // Ignore storage errors
          }
        }
      }
    }
  }

  /**
   * Attach event listeners to the splitter element
   * @private
   */
  _attachListeners() {
    if (!this.element) return;

    // Mouse events
    this.element.addEventListener('mousedown', this._onMouseDown);

    // Touch events
    this.element.addEventListener('touchstart', this._onTouchStart, { passive: true });
  }

  /**
   * Remove event listeners
   * @private
   */
  _detachListeners() {
    if (!this.element) return;

    this.element.removeEventListener('mousedown', this._onMouseDown);
    this.element.removeEventListener('touchstart', this._onTouchStart);
  }

  /**
   * Handle mouse down on splitter
   * @private
   */
  _onMouseDown(e) {
    if (this.leftPanel?.classList.contains('collapsed')) return;

    this.isResizing = true;
    this.element.classList.add('lithium-splitter-resizing');
    document.body.style.cursor = 'col-resize';
    document.body.style.userSelect = 'none';

    // Remove transition for immediate response
    if (this.leftPanel) {
      this.leftPanel.style.transition = 'none';
    }

    this.startX = e.clientX;
    this.startWidth = this.leftPanel?.offsetWidth || 0;

    document.addEventListener('mousemove', this._onMouseMove);
    document.addEventListener('mouseup', this._onMouseUp);
  }

  /**
   * Handle mouse move during resize
   * @private
   */
  _onMouseMove(e) {
    if (!this.isResizing) return;

    const delta = e.clientX - this.startX;
    const newWidth = Math.max(this.minWidth, Math.min(this.maxWidth, this.startWidth + delta));

    if (this.leftPanel) {
      this.leftPanel.style.width = `${newWidth}px`;
    }

    // Clear any LithiumTable width mode — the width no longer matches a preset
    this._clearWidthModes();

    if (this.onResize) {
      this.onResize(newWidth);
    }
  }

  /**
   * Handle mouse up to end resize
   * @private
   */
  _onMouseUp() {
    this._endResize();
  }

  /**
   * Handle touch start for mobile support
   * @private
   */
  _onTouchStart(e) {
    if (this.leftPanel?.classList.contains('collapsed')) return;

    this.isResizing = true;
    this.element.classList.add('lithium-splitter-resizing');

    // Remove transition for immediate response
    if (this.leftPanel) {
      this.leftPanel.style.transition = 'none';
    }

    const touch = e.touches[0];
    this.startX = touch.clientX;
    this.startWidth = this.leftPanel?.offsetWidth || 0;

    document.addEventListener('touchmove', this._onTouchMove, { passive: true });
    document.addEventListener('touchend', this._onTouchEnd);
  }

  /**
   * Handle touch move during resize
   * @private
   */
  _onTouchMove(e) {
    if (!this.isResizing) return;

    const touch = e.touches[0];
    const delta = touch.clientX - this.startX;
    const newWidth = Math.max(this.minWidth, Math.min(this.maxWidth, this.startWidth + delta));

    if (this.leftPanel) {
      this.leftPanel.style.width = `${newWidth}px`;
    }

    // Clear any LithiumTable width mode — the width no longer matches a preset
    this._clearWidthModes();

    if (this.onResize) {
      this.onResize(newWidth);
    }
  }

  /**
   * Handle touch end to end resize
   * @private
   */
  _onTouchEnd() {
    this._endResize();
  }

  /**
   * End the resize operation
   * @private
   */
  _endResize() {
    if (!this.isResizing) return;

    this.isResizing = false;
    this.element.classList.remove('lithium-splitter-resizing');
    document.body.style.cursor = '';
    document.body.style.userSelect = '';

    // Restore transition
    if (this.leftPanel) {
      this.leftPanel.style.transition = '';
    }

    // Remove document listeners
    document.removeEventListener('mousemove', this._onMouseMove);
    document.removeEventListener('mouseup', this._onMouseUp);
    document.removeEventListener('touchmove', this._onTouchMove);
    document.removeEventListener('touchend', this._onTouchEnd);

    // Get final width for callback
    const finalWidth = this.leftPanel?.offsetWidth || 0;

    if (this.onResizeEnd) {
      this.onResizeEnd(finalWidth);
    }
  }

  /**
   * Toggle collapse state of the left panel.
   * Updates startWidth to ensure subsequent drag operations use
   * the correct baseline width.
   *
   * @param {boolean} collapsed - Whether to collapse or expand
   */
  setCollapsed(collapsed) {
    if (!this.leftPanel || !this.element) {
      console.warn('[Splitter] Missing required elements', {
        leftPanel: !!this.leftPanel,
        element: !!this.element,
      });
      return;
    }

    if (collapsed) {
      this.leftPanel.classList.add('collapsed');
      this.element.classList.add('collapsed');
    } else {
      this.leftPanel.classList.remove('collapsed');
      this.element.classList.remove('collapsed');
      // Update startWidth when expanding so that subsequent drag
      // operations use the correct baseline width, not the 0 width
      // that the panel had while collapsed.
      this.startWidth = this.leftPanel.offsetWidth;
    }
  }

  /**
   * Check if left panel is collapsed
   * @returns {boolean}
   */
  isCollapsed() {
    return this.leftPanel?.classList.contains('collapsed') || false;
  }

  /**
   * Toggle collapse state
   */
  toggleCollapse() {
    this.setCollapsed(!this.isCollapsed());
  }

  /**
   * Destroy the splitter and clean up listeners
   */
  destroy() {
    this._detachListeners();

    // Clean up any active resize state
    if (this.isResizing) {
      this._endResize();
    }
  }
}

export default LithiumSplitter;
