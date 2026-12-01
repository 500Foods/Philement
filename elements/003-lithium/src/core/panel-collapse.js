/**
 * Panel Collapse/Expand Utility
 *
 * Consolidated panel collapse/expand logic for all managers using LithiumTable.
 * Provides smooth animated transitions for panel width and collapse button icon rotation.
 *
 * Usage:
 *   import { togglePanelCollapse, restorePanelState } from '../../core/panel-collapse.js';
 *
 *   // Toggle collapse
 *   togglePanelCollapse({
 *     panel: this.elements.leftPanel,
 *     splitter: this.leftSplitter,
 *     collapseBtn: this.elements.collapseLeftBtn,
 *     panelWidth: this.leftPanelWidth,
 *     isCollapsed: this.isLeftPanelCollapsed,
 *     onAfterToggle: () => this.tables.forEach(t => t?.table?.redraw?.()),
 *   });
 *
 *   // Restore state on init (call AFTER LithiumTable.init() and setupSplitters())
 *   restorePanelState({
 *     panel: this.elements.leftPanel,
 *     splitter: this.leftSplitter,
 *     collapseBtn: this.elements.collapseLeftBtn,
 *     isCollapsed: this.isLeftPanelCollapsed,
 *   });
 *
 * @module core/panel-collapse
 */

/**
 * Get the transition duration in ms from CSS variable.
 * Falls back to 350ms if not set.
 * @returns {number} Transition duration in milliseconds
 */
export function getTransitionDuration() {
  const root = getComputedStyle(document.documentElement);
  const duration = root.getPropertyValue('--transition-duration').trim();
  if (duration) {
    const ms = parseFloat(duration);
    if (!isNaN(ms)) return ms;
  }
  return 350;
}

/**
 * Set panel to collapsed state via inline styles (not CSS class).
 * This ensures collapse works regardless of CSS layer/specificity issues.
 * @param {HTMLElement} panel - The panel element
 */
function applyCollapsedStyles(panel) {
  panel.style.width = '0px';
  panel.style.minWidth = '0px';
  panel.style.maxWidth = '0px';
  panel.style.overflow = 'hidden';
  panel.style.flexShrink = '0';
}

/**
 * Clear collapsed inline styles so the panel can use its normal CSS rules.
 * @param {HTMLElement} panel - The panel element
 */
function clearCollapsedStyles(panel) {
  panel.style.minWidth = '';
  panel.style.maxWidth = '';
  panel.style.overflow = '';
  panel.style.flexShrink = '';
}

/**
 * Toggle panel collapse/expand with smooth animation.
 *
 * @param {Object} options - Configuration options
 * @param {HTMLElement} options.panel - The panel element to collapse/expand
 * @param {Object} options.splitter - LithiumSplitter instance
 * @param {HTMLElement} options.collapseBtn - The collapse button element
 * @param {number} options.panelWidth - The target width when expanding (pixels)
 * @param {boolean} options.isCollapsed - Current collapsed state (will be toggled)
 * @param {Function} [options.onAfterToggle] - Optional callback after animation completes
 * @returns {boolean} The new collapsed state
 */
export function togglePanelCollapse(options) {
  const { panel, splitter, collapseBtn, panelWidth, isCollapsed, onAfterToggle } = options;

  if (!panel || !splitter || !collapseBtn) {
    console.warn('[PanelCollapse] Missing required elements', { panel: !!panel, splitter: !!splitter, collapseBtn: !!collapseBtn });
    return isCollapsed;
  }

  const newCollapsedState = !isCollapsed;
  const transitionMs = getTransitionDuration();

  // Toggle the collapsed class on the button (triggers icon rotation via CSS)
  collapseBtn.classList.toggle('collapsed', newCollapsedState);

  if (newCollapsedState) {
    // COLLAPSING: Set explicit collapsed styles
    applyCollapsedStyles(panel);
  } else {
    // EXPANDING: Clear collapsed styles, then set target width
    clearCollapsedStyles(panel);
    panel.style.width = `${panelWidth}px`;
  }

  // Update splitter state (adds/removes .collapsed class on panel)
  splitter.setCollapsed(newCollapsedState);

  // Schedule callback after animation completes
  if (onAfterToggle) {
    setTimeout(onAfterToggle, transitionMs);
  }

  return newCollapsedState;
}

/**
 * Restore panel collapsed state on manager init.
 * Sets the panel and button to the persisted collapsed state without animation.
 * Panel width is handled by LithiumTable's setupPersistence(), which applies
 * the saved width mode or PanelStateManager fallback directly to the panel.
 *
 * @param {Object} options - Configuration options
 * @param {HTMLElement} options.panel - The panel element
 * @param {Object} options.splitter - LithiumSplitter instance
 * @param {HTMLElement} options.collapseBtn - The collapse button element
 * @param {boolean} options.isCollapsed - The persisted collapsed state
 */
export function restorePanelState(options) {
  const { panel, splitter, collapseBtn, isCollapsed } = options;

  // console.log('[PanelCollapse] restorePanelState called', {
  //   hasPanel: !!panel,
  //   panelId: panel?.id,
  //   hasSplitter: !!splitter,
  //   hasCollapseBtn: !!collapseBtn,
  //   collapseBtnId: collapseBtn?.id,
  //   isCollapsed,
  //   panelWidthBefore: panel?.offsetWidth,
  //   panelStyleWidth: panel?.style?.width,
  // });

  if (!panel || !splitter || !collapseBtn) {
    console.warn('[PanelCollapse] restorePanelState ABORTED - missing elements', {
      panel: !!panel, splitter: !!splitter, collapseBtn: !!collapseBtn
    });
    return;
  }

  // Set button collapsed state (for icon rotation)
  collapseBtn.classList.toggle('collapsed', isCollapsed);

  // Set panel collapsed state
  splitter.setCollapsed(isCollapsed);

  if (isCollapsed) {
    // Explicitly collapse via inline styles — don't rely on CSS class alone.
    applyCollapsedStyles(panel);
    // console.log('[PanelCollapse] Panel COLLAPSED', {
    //   panelId: panel.id,
    //   panelStyleWidth: panel.style.width,
    //   panelOffsetWidth: panel.offsetWidth,
    //   panelComputedWidth: getComputedStyle(panel).width,
    // });
  } else {
    // console.log('[PanelCollapse] Panel EXPANDED', {
    //   panelId: panel.id,
    //   panelStyleWidth: panel.style.width,
    //   panelOffsetWidth: panel.offsetWidth,
    // });
  }
}
