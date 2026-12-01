/**
 * Scrollbar Manager - OverlayScrollbars Integration
 *
 * Provides centralized scrollbar management for Lithium using OverlayScrollbars.
 * This module handles initialization, configuration, and cleanup for scrollable
 * components including Tabulator tables, CodeMirror, SunEditor, and popups.
 *
 * Features:
 * - Consistent cross-browser scrollbar styling (Chrome, Firefox, Safari, Edge)
 * - Rounded track and thumb with inset effect
 * - Automatic cleanup on component destruction
 * - Theme-aware styling via CSS variables
 *
 * Usage:
 *   import { scrollbarManager } from '../../core/scrollbar-manager.js';
 *
 *   // Initialize for Tabulator (called automatically by LithiumTable)
 *   const osInstance = scrollbarManager.initTabulator(tableHolderElement);
 *
 *   // Initialize for CodeMirror
 *   const osInstance = scrollbarManager.initCodeMirror(scrollerElement);
 *
 *   // Initialize for SunEditor
 *   const osInstance = scrollbarManager.initSunEditor(editorElement);
 *
 *   // Initialize for popup/dropdown
 *   const osInstance = scrollbarManager.initPopup(popupElement);
 *
 *   // Cleanup when done
 *   scrollbarManager.destroy(osInstance);
 *
 * @module core/scrollbar-manager
 */

import {
  OverlayScrollbars,
  ScrollbarsHidingPlugin,
  SizeObserverPlugin,
  ClickScrollPlugin,
} from 'overlayscrollbars';

import { log, Subsystems, Status } from './log.js';

// ── Plugin Registration ───────────────────────────────────────────────────

// Register plugins for advanced scrollbar behavior
OverlayScrollbars.plugin(ScrollbarsHidingPlugin);
OverlayScrollbars.plugin(SizeObserverPlugin);
OverlayScrollbars.plugin(ClickScrollPlugin);

// ── Configuration Presets ─────────────────────────────────────────────────

/**
 * Base configuration for all Lithium scrollbars
 * @type {Object}
 */
const BASE_CONFIG = {
  paddingAbsolute: true, // Reserve space for scrollbars (classic mode)
  scrollbars: {
    theme: 'os-theme-lithium',
    visibility: 'auto', // Hide when content fits, show when overflow exists
    autoHide: 'never',  // Once visible, stay visible (don't fade)
    autoHideDelay: 800,
    autoHideSuspend: false,
    dragScroll: true,
    clickScroll: true,
    pointers: ['mouse', 'touch', 'pen'],
  },
};

function applyInstanceThemeClasses(instance, themeClasses = '') {
  if (!instance || typeof themeClasses !== 'string' || themeClasses.trim() === '') {
    return;
  }

  const elements = instance.elements?.();
  const scrollbars = [
    elements?.scrollbarHorizontal?.scrollbar,
    elements?.scrollbarVertical?.scrollbar,
  ].filter(Boolean);

  if (scrollbars.length === 0) {
    return;
  }

  themeClasses
    .split(/\s+/)
    .filter(Boolean)
    .forEach((className) => {
      scrollbars.forEach((scrollbar) => scrollbar.classList.add(className));
    });
}

function attachTabulatorPerpendicularAxisPin(instance) {
  if (!instance) {
    return () => {};
  }

  const elements = instance.elements?.();
  const viewport = elements?.viewport;
  const horizontalHandle = elements?.scrollbarHorizontal?.handle;
  const verticalHandle = elements?.scrollbarVertical?.handle;

  if (!viewport || !horizontalHandle || !verticalHandle) {
    return () => {};
  }

  let dragAxis = null;
  let lockedScrollLeft = 0;
  let lockedScrollTop = 0;

  const clearDragAxis = () => {
    dragAxis = null;
  };

  const pinHorizontalDrag = () => {
    dragAxis = 'x';
    lockedScrollTop = viewport.scrollTop;
  };

  const pinVerticalDrag = () => {
    dragAxis = 'y';
    lockedScrollLeft = viewport.scrollLeft;
  };

  const enforcePinnedAxis = () => {
    if (dragAxis === 'x' && viewport.scrollTop !== lockedScrollTop) {
      viewport.scrollTop = lockedScrollTop;
    }

    if (dragAxis === 'y' && viewport.scrollLeft !== lockedScrollLeft) {
      viewport.scrollLeft = lockedScrollLeft;
    }
  };

  horizontalHandle.addEventListener('pointerdown', pinHorizontalDrag);
  verticalHandle.addEventListener('pointerdown', pinVerticalDrag);
  viewport.addEventListener('scroll', enforcePinnedAxis, { passive: true });
  window.addEventListener('pointerup', clearDragAxis);
  window.addEventListener('pointercancel', clearDragAxis);
  window.addEventListener('blur', clearDragAxis);

  return () => {
    horizontalHandle.removeEventListener('pointerdown', pinHorizontalDrag);
    verticalHandle.removeEventListener('pointerdown', pinVerticalDrag);
    viewport.removeEventListener('scroll', enforcePinnedAxis);
    window.removeEventListener('pointerup', clearDragAxis);
    window.removeEventListener('pointercancel', clearDragAxis);
    window.removeEventListener('blur', clearDragAxis);
    clearDragAxis();
  };
}

function syncTabulatorScrollbarSlot(tableHolder, slot) {
  if (!tableHolder || !slot) {
    return;
  }

  slot.style.top = `${tableHolder.offsetTop}px`;
  slot.style.left = `${tableHolder.offsetLeft}px`;
  slot.style.width = `${tableHolder.clientWidth}px`;
  slot.style.height = `${tableHolder.clientHeight}px`;
}

function ensureTabulatorScrollbarSlot(tableHolder) {
  const tabulator = tableHolder?.closest?.('.tabulator');
  if (!tabulator) {
    return { slot: null, sync: () => {}, destroy: () => {} };
  }

  let slot = tabulator.querySelector(':scope > .lithium-table-osb-slot');
  if (!slot) {
    slot = document.createElement('div');
    slot.className = 'lithium-table-osb-slot';
    slot.setAttribute('aria-hidden', 'true');
    tabulator.appendChild(slot);
  }

  const sync = () => syncTabulatorScrollbarSlot(tableHolder, slot);
  sync();

  return {
    slot,
    sync,
    destroy: () => {
      slot?.remove();
    },
  };
}

/**
 * Tabulator-specific scrollbar configuration.
 *
 * The active probe must preserve `.tabulator-tableholder` as Tabulator's
 * scrolling viewport. Reparenting or replacing the holder breaks Tabulator's
 * layout and virtual-scroll assumptions.
 *
 * To keep the DOM shape stable, `initTabulator()` initializes OSB against the
 * existing holder and reuses the existing `.tabulator-table` content element.
 * The generated scrollbar chrome stays attached to the holder so it anchors to
 * the true scroll viewport instead of the outer Tabulator shell / footer.
 *
 * Behavior:
 *   - visibility: 'auto' — scrollbar appears only when content overflows
 *   - autoHide: 'never' — never fades out while overflow exists
 *   - paddingAbsolute: true — classic (gutter) mode: scrollbar reserves its
 *     own layout space at the edge of the viewport, never overlaying content
 *   - showNativeOverlaidScrollbars: false — hide any native bar
 *
 * @type {Object}
 */
const TABULATOR_CONFIG = {
  ...BASE_CONFIG,
  paddingAbsolute: true,
  showNativeOverlaidScrollbars: false,
  overflow: { x: 'scroll', y: 'scroll' },
  scrollbars: {
    ...BASE_CONFIG.scrollbars,
    theme: 'os-theme-lithium os-theme-lithium-tabulator',
    autoHide: 'never',  // Never fade - show/hide completely instead
    autoHideDelay: 0,
    autoHideSuspend: false,
    clickScroll: true,
    pointers: ['mouse', 'touch'],
  },
};



/**
 * SunEditor-specific scrollbar configuration
 * @type {Object}
 */
const SUNEDITOR_CONFIG = {
  ...BASE_CONFIG,
  scrollbars: {
    ...BASE_CONFIG.scrollbars,
    theme: 'os-theme-lithium os-theme-lithium-suneditor',
    dragScroll: true,
    clickScroll: true,
  },
};

/**
 * Minimal/unobtrusive scrollbar configuration
 * @type {Object}
 */
const MINIMAL_CONFIG = {
  ...BASE_CONFIG,
  scrollbars: {
    ...BASE_CONFIG.scrollbars,
    theme: 'os-theme-lithium os-theme-lithium-minimal',
    autoHide: 'move',
    autoHideDelay: 500,
  },
};

/**
 * Popup/dropdown scrollbar configuration
 * Prevents scroll propagation to parent containers
 * @type {Object}
 */
const POPUP_CONFIG = {
  ...BASE_CONFIG,
  // Set paddingAbsolute: false for popups - the host element may not have
  // proper padding set, which breaks scrollbar reservation
  paddingAbsolute: false,
  // Force overflow behavior - OSB should always treat content as vertically scrollable
  // This prevents --os-viewport-overflow-y from being set to 'hidden'
  overflow: { x: 'hidden', y: 'scroll' },
  scrollbars: {
    ...BASE_CONFIG.scrollbars,
    theme: 'os-theme-lithium os-theme-lithium-popup',
    dragScroll: true,
    clickScroll: true,
    // Ensure scrollbars are visible when content overflows
    visibility: 'visible',
    autoHide: 'never',
  },
};

// ── Instance Tracking ─────────────────────────────────────────────────────

/**
 * WeakMap to track OverlayScrollbars instances for cleanup
 * @type {WeakMap<HTMLElement, OverlayScrollbars>}
 */
const instanceMap = new WeakMap();

/**
 * Track all active instances for global cleanup if needed
 * @type {Set<OverlayScrollbars>}
 */
const activeInstances = new Set();

// ── Scrollbar Manager Class ────────────────────────────────────────────────

class ScrollbarManager {
  constructor() {
    this.initialized = true;
  }

  /**
   * Initialize OverlayScrollbars on an element with the specified configuration
   *
   * @param {HTMLElement} element - The scrollable element
   * @param {Object} config - OverlayScrollbars configuration
   * @param {Object} [callbacks] - Optional callbacks for scroll events
   * @returns {OverlayScrollbars|null} The OverlayScrollbars instance or null if initialization failed
   */
  init(element, config = BASE_CONFIG, callbacks = {}) {
    if (!element) {
      console.warn('[ScrollbarManager] Cannot initialize: element is null');
      return null;
    }

    // Check if element already has an instance
    if (instanceMap.has(element)) {
      const existing = instanceMap.get(element);
      if (existing && !existing.destroyed) {
        return existing;
      }
      // Instance was destroyed, remove from map
      instanceMap.delete(element);
    }

    try {
      const themeClasses = config?.scrollbars?.theme || '';

      // Create the OverlayScrollbars instance using v2 signature:
      // OverlayScrollbars({ target, ... }, config, callbacks)
      const instance = OverlayScrollbars({
        target: element,
      }, config, {
        ...callbacks,
        initialized: (instance) => {
          applyInstanceThemeClasses(instance, themeClasses);
          instanceMap.set(element, instance);
          activeInstances.add(instance);
          if (callbacks.initialized) {
            callbacks.initialized(instance);
          }
        },
        destroyed: (instance, destroyedBy) => {
          instanceMap.delete(element);
          activeInstances.delete(instance);
          if (callbacks.destroyed) {
            callbacks.destroyed(instance, destroyedBy);
          }
        },
      });

      return instance;
    } catch (error) {
      console.error('[ScrollbarManager] Failed to initialize OverlayScrollbars:', error);
      return null;
    }
  }

  /**
   * Initialize scrollbar for a Tabulator table holder.
   *
   * Preserves `.tabulator-tableholder` as the real scroll viewport and avoids
   * reparenting it. This keeps Tabulator's row manager attached to the same
   * element it expects while letting OSB render scrollbar chrome inside the
   * holder viewport.
   *
   * @param {HTMLElement} tableHolder - The .tabulator-tableholder element
   * @param {Object} [callbacks] - Optional callbacks for scroll events
   * @returns {OverlayScrollbars|null}
   */
  initTabulator(tableHolder, callbacks = {}) {
    log(Subsystems.UI, Status.DEBUG, `initTabulator: entry, holder exists: ${!!tableHolder}, has .tabulator-table: ${!!tableHolder?.querySelector?.('.tabulator-table')}`);
    if (!tableHolder) return null;

     if (instanceMap.has(tableHolder)) {
       const existing = instanceMap.get(tableHolder);
       if (existing && !existing.destroyed) {
         log(Subsystems.UI, Status.DEBUG, `initTabulator: returning existing instance from map`);
         return existing;
       }
       log(Subsystems.UI, Status.DEBUG, `initTabulator: clearing stale/cached instance from map`);
       instanceMap.delete(tableHolder);
       if (tableHolder.__overlayscrollbars) {
         delete tableHolder.__overlayscrollbars;
       }
     }

     const scrollbarSlot = ensureTabulatorScrollbarSlot(tableHolder);
    try {
      const themeClasses = TABULATOR_CONFIG.scrollbars.theme;
      const instance = OverlayScrollbars({
        target: tableHolder,
        elements: {
          viewport: tableHolder,
          content: () => tableHolder.querySelector('.tabulator-table'),
        },
        scrollbars: {
          slot: () => ensureTabulatorScrollbarSlot(tableHolder).slot,
        },
      }, TABULATOR_CONFIG, {
        ...callbacks,
        initialized: (inst) => {
          log(Subsystems.UI, Status.DEBUG, `initTabulator: OSB initialized callback`);
          scrollbarSlot.sync();
          applyInstanceThemeClasses(inst, themeClasses);
          inst.__lithiumTabulatorAxisPinCleanup = attachTabulatorPerpendicularAxisPin(inst);
          inst.__lithiumTabulatorScrollbarSlotSync = scrollbarSlot.sync;
          inst.__lithiumTabulatorScrollbarSlotDestroy = scrollbarSlot.destroy;
          instanceMap.set(tableHolder, inst);
          activeInstances.add(inst);
          log(Subsystems.UI, Status.DEBUG, `initTabulator: instance stored in map, activeInstances size: ${activeInstances.size}`);
          if (callbacks.initialized) {
            callbacks.initialized(inst);
          }
        },
        updated: (inst, updateInfo) => {
          inst.__lithiumTabulatorScrollbarSlotSync?.();
          if (callbacks.updated) {
            callbacks.updated(inst, updateInfo);
          }
        },
        destroyed: (inst, destroyedBy) => {
          log(Subsystems.UI, Status.DEBUG, `initTabulator: OSB destroyed callback, reason: ${destroyedBy}`);
          inst.__lithiumTabulatorAxisPinCleanup?.();
          delete inst.__lithiumTabulatorAxisPinCleanup;
          inst.__lithiumTabulatorScrollbarSlotDestroy?.();
          delete inst.__lithiumTabulatorScrollbarSlotDestroy;
          delete inst.__lithiumTabulatorScrollbarSlotSync;
          instanceMap.delete(tableHolder);
          activeInstances.delete(inst);
          log(Subsystems.UI, Status.DEBUG, `initTabulator: after destroy, instanceMap size: ${instanceMap.size}, activeInstances size: ${activeInstances.size}`);
          if (callbacks.destroyed) {
            callbacks.destroyed(inst, destroyedBy);
          }
        },
      });

      log(Subsystems.UI, Status.DEBUG, `initTabulator: OverlayScrollbars() call returned instance: ${!!instance}`);
      return instance;
    } catch (error) {
      console.error('[ScrollbarManager] Failed to initialize Tabulator OverlayScrollbars:', error);
      return null;
    }
  }
  


  /**
   * Initialize scrollbar for a SunEditor instance
   *
   * @param {HTMLElement} editorElement - The SunEditor wrapper element
   * @param {Object} [callbacks] - Optional callbacks for scroll events
   * @returns {OverlayScrollbars|null}
   */
  initSunEditor(editorElement, callbacks = {}) {
    if (!editorElement) return null;

    // SunEditor wraps content in a specific structure
    // We need to target the actual scrollable container
    const scrollable = editorElement.querySelector('.se-wrapper-inner') ||
                      editorElement.querySelector('.se-wrapper') ||
                      editorElement;

    if (scrollable) {
      scrollable.classList.add('lithium-suneditor-scrollable');
    }

    return this.init(scrollable, SUNEDITOR_CONFIG, callbacks);
  }

   /**
    * Initialize scrollbar for a popup or dropdown
    * Prevents scroll propagation to parent containers
    *
    * @param {HTMLElement} element - The popup/dropdown scrollable element
    * @param {Object} [callbacks] - Optional callbacks for scroll events
    * @returns {OverlayScrollbars|null}
    *
    * Usage:
    *   const dropdown = document.querySelector('.tabulator-edit-list');
    *   const osInstance = scrollbarManager.initPopup(dropdown);
    *
    *   // Cleanup when popup closes
    *   scrollbarManager.destroy(osInstance);
    */
   initPopup(element, callbacks = {}) {
     if (!element) {
       console.error('[ScrollbarManager] initPopup: element is null/undefined');
       log(Subsystems.UI, Status.ERROR, '[initPopup] element is null/undefined');
       return null;
     }

     log(Subsystems.UI, Status.DEBUG, '[initPopup] Called for element: ' + element.className + ', tag: ' + element.tagName);

     // Add popup class for styling
     element.classList.add('lithium-popup-scrollable');

     // Initialize with popup config - use v2 signature
     // Let OSB create its own viewport/content structure
     try {
       log(Subsystems.UI, Status.DEBUG, '[initPopup] Creating OverlayScrollbars instance');
       const instance = OverlayScrollbars(
         {
           target: element,
         },
         POPUP_CONFIG,
         {
           ...callbacks,
           initialized: function(instance) {
             log(Subsystems.UI, Status.INFO, '[initPopup] OSB initialized successfully');
             // Log DOM structure
             const host = element.querySelector('.os-host');
             const viewport = element.querySelector('[data-overlayscrollbars-viewport]');
             const content = element.querySelector('[data-overlayscrollbars-content]');
             log(Subsystems.UI, Status.DEBUG, '[initPopup] DOM check - host: ' + !!host + ', viewport: ' + !!viewport + ', content: ' + !!content);
             if (viewport) {
               log(Subsystems.UI, Status.DEBUG, '[initPopup] viewport overflow-y: ' + getComputedStyle(viewport).overflowY + ', overflow-x: ' + getComputedStyle(viewport).overflowX);
             }
             // Add attribute for CSS targeting
             element.setAttribute('data-overlayscrollbars', 'popup');
             if (callbacks.initialized) {
               callbacks.initialized(instance);
             }
           },
           updated: function(instance, changes) {
             log(Subsystems.UI, Status.DEBUG, '[initPopup] OSB updated');
             if (callbacks.updated) {
               callbacks.updated(instance, changes);
             }
           },
           destroyed: function(instance, destroyedBy) {
             log(Subsystems.UI, Status.DEBUG, '[initPopup] OSB destroyed, reason: ' + destroyedBy);
             if (callbacks.destroyed) {
               callbacks.destroyed(instance, destroyedBy);
             }
           }
         }
       );

       if (instance) {
         instanceMap.set(element, instance);
         activeInstances.add(instance);
         log(Subsystems.UI, Status.INFO, '[initPopup] Instance stored, total active: ' + activeInstances.size);
       } else {
         console.error('[ScrollbarManager] initPopup: OverlayScrollbars returned null/undefined!');
         log(Subsystems.UI, Status.ERROR, '[initPopup] OverlayScrollbars returned null/undefined!');
       }

       return instance;
     } catch (error) {
       console.error('[ScrollbarManager] initPopup: Exception during initialization', error);
       log(Subsystems.UI, Status.ERROR, '[initPopup] Exception: ' + error.message);
       return null;
     }
   }


  /**
   * Initialize scrollbar for a generic element
   *
   * @param {HTMLElement} element - The scrollable element
   * @param {Object} [options] - Options for initialization
   * @param {boolean} [options.minimal=false] - Use minimal scrollbar style
   * @param {Object} [callbacks] - Optional callbacks for scroll events
   * @returns {OverlayScrollbars|null}
   */
  initGeneric(element, options = {}, callbacks = {}) {
    const config = options.minimal ? MINIMAL_CONFIG : BASE_CONFIG;
    return this.init(element, config, callbacks);
  }

  /**
   * Update an existing OverlayScrollbars instance
   * Call this after content changes that might affect scrollability
   *
   * @param {OverlayScrollbars|null} instance
   */
  update(instance) {
    if (instance && !instance.destroyed) {
      instance.__lithiumTabulatorScrollbarSlotSync?.();
      instance.update();
    }
  }

  /**
   * Destroy an OverlayScrollbars instance and clean up
   *
   * @param {OverlayScrollbars|null} instance
   */
  destroy(instance) {
    if (instance && !instance.destroyed) {
      instance.destroy();
    }
  }

  /**
   * Destroy all active OverlayScrollbars instances
   * Useful for cleanup when switching managers or logging out
   */
  destroyAll() {
    activeInstances.forEach((instance) => {
      if (!instance.destroyed) {
        instance.destroy();
      }
    });
    activeInstances.clear();
  }

  /**
   * Get the OverlayScrollbars instance for an element
   *
   * @param {HTMLElement} element
   * @returns {OverlayScrollbars|undefined}
   */
  getInstance(element) {
    return instanceMap.get(element);
  }

  /**
   * Check if an element has an OverlayScrollbars instance
   *
   * @param {HTMLElement} element
   * @returns {boolean}
   */
  hasInstance(element) {
    const instance = instanceMap.get(element);
    return instance && !instance.destroyed;
  }

  /**
   * Scroll an element to a specific position
   *
   * @param {OverlayScrollbars|null} instance
   * @param {Object} position
   * @param {number} [position.x]
   * @param {number} [position.y]
   * @param {Object} [options]
   * @param {boolean} [options.smooth=true]
   */
  scrollTo(instance, position, options = { smooth: true }) {
    if (!instance || instance.destroyed) return;

    const behavior = options.smooth ? 'smooth' : 'instant';
    const { viewport } = instance.elements();

    if (position.y !== undefined) {
      viewport.scrollTo({
        top: position.y,
        behavior,
      });
    }

    if (position.x !== undefined) {
      viewport.scrollTo({
        left: position.x,
        behavior,
      });
    }
  }

  /**
   * Get scroll position of an instance
   *
   * @param {OverlayScrollbars|null} instance
   * @returns {{x: number, y: number}|null}
   */
  getScrollPosition(instance) {
    if (!instance || instance.destroyed) return null;

    const { viewport } = instance.elements();
    return {
      x: viewport.scrollLeft,
      y: viewport.scrollTop,
    };
  }

  /**
   * Check if element is scrollable (has overflow)
   *
   * @param {HTMLElement} element
   * @returns {boolean}
   */
  isScrollable(element) {
    if (!element) return false;
    return element.scrollHeight > element.clientHeight ||
           element.scrollWidth > element.clientWidth;
  }
}

// ── Singleton Export ──────────────────────────────────────────────────────

export const scrollbarManager = new ScrollbarManager();

// ── Convenience Exports ───────────────────────────────────────────────────

export const {
  initTabulator,
  initSunEditor,
  initPopup,
  initGeneric,
  update,
  destroy,
  destroyAll,
  getInstance,
  hasInstance,
  scrollTo,
  getScrollPosition,
  isScrollable,
} = scrollbarManager;

// ── Default Export ────────────────────────────────────────────────────────

export default scrollbarManager;
