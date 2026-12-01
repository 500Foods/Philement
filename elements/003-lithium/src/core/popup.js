/**
 * Popup System
 *
 * Centralized popup management for all manager UI popups.
 * Provides consistent positioning, animations, and close behavior.
 *
 * @module core/popup
 */

import { processIcons } from './icons.js';
import { log, Subsystems, Status } from './log.js';
import { getAllShortcuts } from './shortcuts.js';
import { getTours, launchTour, isVideoTour, launchVideoTour, showTourList, getToursForManager } from '../managers/tour/tour.js';
import { hideZoomPopup } from './zoom-control.js';

// ===== State =====
const managerTours = new Map();

let activeShortcutsPopup = null;
let activeShortcutsButton = null;
let activeShortcutsTransitioning = false;
let activeToursPopup = null;
let activeToursButton = null;
let activeToursTransitioning = false;
let activeTrainingPopup = null;
let activeTrainingButton = null;
let activeTrainingTransitioning = false;
let activeManagerMenuPopup = null;
let activeManagerMenuButton = null;
let activeExportPopup = null;
let activeExportCloseHandler = null;

// ===== Constants =====

const DEFAULT_TRANSITION_DURATION = 350;

/**
 * Get the transition duration from computed style or default
 * @param {HTMLElement} element - Element to get transition duration from
 * @returns {number} Transition duration in ms
 */
function getTransitionDuration(element) {
  if (!element) return DEFAULT_TRANSITION_DURATION;
  const computed = getComputedStyle(element);
  const duration = parseFloat(computed.transitionDuration) * 1000;
  return duration || DEFAULT_TRANSITION_DURATION;
}

/**
 * Generic hide function for a popup with animation support
 * @param {HTMLElement} popup - Popup element to hide
 * @param {Function} clearState - Function to clear popup state
 * @param {boolean} skipAnimation - If true, remove immediately
 */
function hidePopup(popup, clearState, skipAnimation = false) {
  if (!popup) {
    clearState();
    return;
  }

  if (skipAnimation || !popup.parentNode) {
    if (popup && popup.parentNode) popup.remove();
    clearState();
    document.removeEventListener('click', handleOutsideClick);
    document.removeEventListener('keydown', handleEscapeKey);
    return;
  }

  popup.classList.remove('visible');
  const duration = getTransitionDuration(popup);

  setTimeout(() => {
    if (popup && popup.parentNode) {
      popup.remove();
    }
    clearState();
  }, duration);
}

export { hidePopup };

// ===== Positioning =====

/**
 * Position a popup relative to a button
 * @param {HTMLElement} popup - Popup element
 * @param {HTMLElement} button - Reference button
 * @param {string} alignment - 'header-dropdown', 'footer-riseup', 'left', 'right', 'below-left', 'below-right'
 */
export function positionPopup(popup, button, alignment = 'left') {
  const buttonRect = button.getBoundingClientRect();
  popup.style.position = 'fixed';
  popup.style.zIndex = '10001';

  // Need to wait for popup to be in DOM and rendered to get dimensions
  requestAnimationFrame(() => {
    requestAnimationFrame(() => {
      if (alignment === 'header-dropdown') {
        popup.style.top = `${buttonRect.bottom + 1}px`;
        popup.style.right = `${window.innerWidth - buttonRect.right}px`;
        popup.style.left = 'auto';
        popup.style.bottom = 'auto';
      } else if (alignment === 'footer-riseup') {
        popup.style.bottom = `${window.innerHeight - buttonRect.top + 1}px`;
        popup.style.right = `${window.innerWidth - buttonRect.right}px`;
        popup.style.top = 'auto';
        popup.style.left = 'auto';
      } else {
        // Position above the button
        const popupRect = popup.getBoundingClientRect();
        popup.style.top = `${buttonRect.top - popupRect.height - 8}px`;
        if (alignment === 'right') {
          popup.style.right = `${window.innerWidth - buttonRect.right}px`;
          popup.style.left = 'auto';
        } else {
          popup.style.left = `${buttonRect.left}px`;
          popup.style.right = 'auto';
        }
      }
    });
  });
}

// ===== Close Handlers =====

/**
 * Handle clicks outside popups
 */
function handleOutsideClick(event) {
  const popups = [
    activeShortcutsPopup,
    activeToursPopup,
    activeTrainingPopup,
    activeManagerMenuPopup,
    activeExportPopup
  ].filter(Boolean);

  // Also check for zoom popup
  const zoomPopup = document.querySelector('.zoom-popup');
  if (zoomPopup) popups.push(zoomPopup);

  const isOutside = popups.every(p => !p.contains(event.target));
  const isButton = event.target.closest('.manager-ui-btn') || event.target.closest('.zoom-btn');

  if (isOutside && !isButton) {
    // Close with animation when clicking outside
    closeAllPopups(false);
    closeExportPopup(false);
    // Hide zoom popup if open
    if (zoomPopup && zoomPopup.classList.contains('visible')) {
      hideZoomPopup(false);
    }
  }
}

/**
 * Handle escape key to close popups
 */
function handleEscapeKey(event) {
  if (event.key === 'Escape') {
    closeAllPopups(false);
    // Also close zoom popup if open
    const zoomPopup = document.querySelector('.zoom-popup');
    if (zoomPopup && zoomPopup.classList.contains('visible')) {
      hideZoomPopup(false);
    }
  }
}

// ===== Close All Popups =====

/**
 * Close all active popups
 * @param {boolean} skipAnimation - If true, skip animation (when opening new popup)
 */
export function closeAllPopups(skipAnimation = false) {
  // Toggle off button backgrounds
  if (activeShortcutsButton) {
    activeShortcutsButton.classList.remove('popup-active');
    activeShortcutsButton = null;
  }
  if (activeToursButton) {
    activeToursButton.classList.remove('popup-active');
    activeToursButton = null;
  }
  if (activeTrainingButton) {
    activeTrainingButton.classList.remove('popup-active');
    activeTrainingButton = null;
  }
  if (activeManagerMenuButton) {
    activeManagerMenuButton.classList.remove('popup-active');
    activeManagerMenuButton = null;
  }

  // Use skipAnimation to determine if we animate when closing
  // When opening a new popup, skipAnimation=true for instant close
  // When clicking outside or pressing escape, skipAnimation=false for animated close
  hideShortcutsPopup(skipAnimation);
  hideToursPopup(skipAnimation);
  hideTrainingPopup(skipAnimation);
  hideManagerMenuPopup(skipAnimation);
  closeExportPopup(skipAnimation);

  // Close zoom popup if open
  const zoomPopup = document.querySelector('.zoom-popup');
    if (zoomPopup && zoomPopup.classList.contains('visible')) {
      hideZoomPopup(skipAnimation);
    }

  // Dispatch event for other popup systems
  document.dispatchEvent(new CustomEvent('close-all-popups'));
}

// ===== Shortcuts Popup =====

export async function showShortcutsPopup(button) {
  if (activeShortcutsPopup) {
    hideShortcutsPopup();
    return;
  }
  if (activeShortcutsTransitioning) {
    return;
  }
  activeShortcutsTransitioning = true;
  closeAllPopups(false);

  activeShortcutsButton = button;
  button.classList.add('popup-active');

  const popup = document.createElement('div');
  popup.className = 'manager-ui-popup manager-header-popup manager-ui-shortcuts-popup';

  const shortcuts = getAllShortcuts();

  const groupedShortcuts = {};
  shortcuts.forEach(s => {
    const category = s.options?.category || 'General';
    if (!groupedShortcuts[category]) {
      groupedShortcuts[category] = [];
    }
    groupedShortcuts[category].push(s);
  });

  let shortcutsHTML = '';
  Object.entries(groupedShortcuts).forEach(([category, items]) => {
    shortcutsHTML += `<div class="manager-ui-shortcuts-group">
      <div class="manager-ui-shortcuts-group-title">${category}</div>
      ${items.map(s => `
        <div class="manager-ui-shortcuts-item">
          <span class="manager-ui-shortcuts-key">${s.key}</span>
          <span class="manager-ui-shortcuts-desc">${s.description}</span>
        </div>
      `).join('')}
    </div>`;
  });

  if (!shortcutsHTML) {
    shortcutsHTML = '<p class="manager-ui-empty">No shortcuts registered</p>';
  }

  popup.innerHTML = `
    <div class="manager-ui-popup-header">
      <span class="manager-ui-popup-title">
        <fa fa-command></fa>
        <span>Keyboard Shortcuts</span>
      </span>
    </div>
    <div class="manager-ui-popup-content">
      ${shortcutsHTML}
    </div>
  `;

  document.body.appendChild(popup);
  positionPopup(popup, button, 'header-dropdown');
  processIcons(popup);
  activeShortcutsPopup = popup;

  setTimeout(() => popup.classList.add('visible'), 10);

  setTimeout(() => {
    document.addEventListener('click', handleOutsideClick);
    document.addEventListener('keydown', handleEscapeKey);
  }, 0);
}

function hideShortcutsPopup(skipAnimation = false) {
  const clearState = () => {
    activeShortcutsPopup = null;
    if (activeShortcutsButton) {
      activeShortcutsButton.classList.remove('popup-active');
      activeShortcutsButton = null;
    }
    activeShortcutsTransitioning = false;
  };
  hidePopup(activeShortcutsPopup, clearState, skipAnimation);
}

// ===== Show/Hide Popup Helpers =====

/**
 * Generic show function that returns a standardized show handler
 * @param {Object} config - Configuration for the popup
 * @returns {Object} { show, hide } functions
 */
export function createPopupHandler(config) {
  const {
    popupClass = 'manager-ui-popup',
    position = 'header-dropdown',
    contentBuilder,
    onShow,
  } = config;

  let popup = null;
  let button = null;

  function show(btn) {
    button = btn;
    closeAllPopups(false);

    popup = document.createElement('div');
    popup.className = popupClass;
    popup.innerHTML = contentBuilder();

    document.body.appendChild(popup);
    positionPopup(popup, btn, position);

    button.classList.add('popup-active');

    setTimeout(() => {
      popup.classList.add('visible');
    }, 10);

    setTimeout(() => {
      document.addEventListener('click', handleOutsideClick);
      document.addEventListener('keydown', handleEscapeKey);
    }, 0);

    if (onShow) onShow(popup);
    processIcons(popup);
  }

  function hide() {
    // Basic hide implementation
    if (popup && popup.parentNode) {
      popup.classList.remove('visible');
      setTimeout(() => {
        if (popup && popup.parentNode) {
          popup.remove();
        }
        popup = null;
        button = null;
      }, getTransitionDuration(popup));
    }
  }

  function toggle(btn) {
    if (popup && popup.classList.contains('visible')) {
      hide();
    } else {
      show(btn);
    }
  }

  return { show, hide, toggle, get isVisible() { return popup && popup.classList.contains('visible'); } };
}

// ===== Tours Popup =====

export async function showToursPopup(button, managerId) {
  if (activeToursPopup) {
    hideToursPopup();
    return;
  }
  if (activeToursTransitioning) {
    return;
  }
  activeToursTransitioning = true;
  closeAllPopups(false);

  activeToursButton = button;
  button.classList.add('popup-active');

  const popup = document.createElement('div');
  popup.className = 'manager-ui-popup manager-footer-popup manager-ui-tours-popup';

  const tours = await getManagerTours(managerId);

  popup.innerHTML = `
    <div class="manager-ui-popup-header">
      <span class="manager-ui-popup-title">
        <button type="button" class="manager-ui-tours-all-btn" data-tour-action="all" title="Available Tours">
          <fa fa-signs-post></fa>
        </button>
        <span>Tour Suggestions</span>
      </span>
    </div>
    <div class="manager-ui-popup-content">
      ${tours.map(tour => `
        <button type="button" class="manager-ui-menu-item" data-tour-id="${tour.id}">
          ${tour.icon || '<fa fa-signs-post></fa>'}
          <span>${tour.label}</span>
        </button>
      `).join('')}
    </div>
  `;

  popup.querySelectorAll('[data-tour-id]').forEach(btn => {
    btn.addEventListener('click', async () => {
      const tourId = parseInt(btn.dataset.tourId, 10);
      const tour = tours.find(t => t.id === tourId);
      const api = window.lithiumApp?.api;
      if (tour && api) {
        if (isVideoTour(tour)) {
          await launchVideoTour(tour);
        } else {
          await launchTour(tourId, api);
        }
      }
      hideToursPopup();
    });
  });

  popup.querySelector('[data-tour-action="all"]')?.addEventListener('click', async () => {
    const api = window.lithiumApp?.api;
    if (api) {
      const allTours = await getTours(api);
      showTourList(allTours);
    }
    hideToursPopup();
  });

  document.body.appendChild(popup);
  positionPopup(popup, button, 'footer-riseup');
  processIcons(popup);
  activeToursPopup = popup;

  setTimeout(() => popup.classList.add('visible'), 10);

  setTimeout(() => {
    document.addEventListener('click', handleOutsideClick);
    document.addEventListener('keydown', handleEscapeKey);
  }, 0);

  // Listen for close-all-popups event from other popup systems
  const closeOnAllPopups = () => hideToursPopup();
  document.addEventListener('close-all-popups', closeOnAllPopups);
  popup._closeOnAllPopupsHandler = closeOnAllPopups;
}

// ===== Training Popup =====

export async function showTrainingPopup(button, _managerId) {
  if (activeTrainingPopup) {
    hideTrainingPopup();
    return;
  }
  if (activeTrainingTransitioning) {
    return;
  }
  activeTrainingTransitioning = true;
  closeAllPopups(false);

  activeTrainingButton = button;
  button.classList.add('popup-active');

  const popup = document.createElement('div');
  popup.className = 'manager-ui-popup manager-footer-popup manager-ui-training-popup';

  popup.innerHTML = `
    <div class="manager-ui-popup-header">
      <span class="manager-ui-popup-title">
        <fa fa-graduation-cap></fa>
        <span>Training Courses</span>
      </span>
    </div>
    <div class="manager-ui-popup-content">
      <p class="manager-ui-empty">Training coming soon...</p>
    </div>
  `;

  document.body.appendChild(popup);
  positionPopup(popup, button, 'footer-riseup');
  processIcons(popup);
  activeTrainingPopup = popup;

  setTimeout(() => popup.classList.add('visible'), 10);

  setTimeout(() => {
    document.addEventListener('click', handleOutsideClick);
    document.addEventListener('keydown', handleEscapeKey);
  }, 0);

  // Listen for close-all-popups event from other popup systems
  const closeOnAllPopups = () => hideTrainingPopup();
  document.addEventListener('close-all-popups', closeOnAllPopups);
  popup._closeOnAllPopupsHandler = closeOnAllPopups;
}

// Helper function to get manager tours (moved from manager-ui.js)
// Uses getToursForManager from tour.js which ONLY compares numeric IDs
// "003.Profile" matches "003.User Profile" because both are ID 3
async function getManagerTours(managerId) {
  // If already cached in managerTours Map, use that
  if (managerTours.has(managerId)) {
    return managerTours.get(managerId);
  }

  const api = window.lithiumApp?.api;
  if (!api) {
    log(Subsystems.MANAGER, Status.WARN, '[Popup] API not available for getManagerTours');
    return [];
  }

  try {
    // Convert numeric ID to "003.X" format for getToursForManager
    // The actual name doesn't matter - only the numeric ID is used for matching
    let managerIdString;
    if (String(managerId).includes('.')) {
      managerIdString = managerId;
    } else {
      managerIdString = `${String(parseInt(managerId, 10)).padStart(3, '0')}.Manager`;
    }

    log(Subsystems.MANAGER, Status.DEBUG, `[Popup] getManagerTours for: ${managerIdString} (raw: ${managerId})`);

    // getToursForManager ONLY compares numeric IDs from the manager strings
    const tours = await getToursForManager(api, managerIdString);

    const toursList = tours.map(t => ({
      id: t.id,
      label: t.name,
      icon: t.definition?.icon || '',
    }));

    // Cache in managerTours Map
    if (toursList.length > 0) {
      managerTours.set(managerId, toursList);
    }

    log(Subsystems.MANAGER, Status.DEBUG, `[Popup] Found ${toursList.length} tours for manager ${managerIdString}`);
    return toursList;
  } catch (err) {
    log(Subsystems.MANAGER, Status.ERROR, `[Popup] Failed to get tours: ${err.message}`);
    return [];
  }
}

function hideToursPopup(skipAnimation = false) {
  // Remove close-all-popups listener before clearing state
  if (activeToursPopup?._closeOnAllPopupsHandler) {
    document.removeEventListener('close-all-popups', activeToursPopup._closeOnAllPopupsHandler);
  }
  const clearState = () => {
    activeToursPopup = null;
    if (activeToursButton) {
      activeToursButton.classList.remove('popup-active');
      activeToursButton = null;
    }
    activeToursTransitioning = false;
  };
  hidePopup(activeToursPopup, clearState, skipAnimation);
}

export { hideToursPopup };

// ===== Training Popup =====

function hideTrainingPopup(skipAnimation = false) {
  // Remove close-all-popups listener before clearing state
  if (activeTrainingPopup?._closeOnAllPopupsHandler) {
    document.removeEventListener('close-all-popups', activeTrainingPopup._closeOnAllPopupsHandler);
  }
  const clearState = () => {
    activeTrainingPopup = null;
    if (activeTrainingButton) {
      activeTrainingButton.classList.remove('popup-active');
      activeTrainingButton = null;
    }
    activeTrainingTransitioning = false;
  };
  hidePopup(activeTrainingPopup, clearState, skipAnimation);
}

export { hideTrainingPopup };

// ===== Manager Menu Popup =====

function hideManagerMenuPopup(skipAnimation = false) {
  const clearState = () => {
    activeManagerMenuPopup = null;
    if (activeManagerMenuButton) {
      activeManagerMenuButton.classList.remove('popup-active');
      activeManagerMenuButton = null;
    }
  };
  hidePopup(activeManagerMenuPopup, clearState, skipAnimation);
}

export { hideManagerMenuPopup };

// ===== Export Popup =====

/**
 * Close the active export popup
 * @param {boolean} skipAnimation - If true, remove immediately
 */
export function closeExportPopup(skipAnimation = false) {
  if (activeExportPopup) {
    // Store reference before clearing state
    const popupToRemove = activeExportPopup;

    if (skipAnimation) {
      popupToRemove.remove();
    } else {
      popupToRemove.classList.remove('visible');
      const duration = getTransitionDuration(popupToRemove);
      setTimeout(() => {
        // Use the captured reference, not the global state
        if (popupToRemove.parentNode) {
          popupToRemove.remove();
        }
      }, duration);
    }

    if (popupToRemove._closeOnAllPopupsHandler) {
      document.removeEventListener('close-all-popups', popupToRemove._closeOnAllPopupsHandler);
    }

    activeExportPopup = null;
  }

  if (activeExportCloseHandler) {
    document.removeEventListener('click', activeExportCloseHandler);
    activeExportCloseHandler = null;
  }
}

/**
 * Show export popup
 * @param {HTMLElement} btn - Button element
 * @param {string} className - CSS class for popup
 * @param {string} content - HTML content
 * @param {Function} onSelect - Callback when item selected
 * @param {Object} options - Additional options
 */
export function showExportPopup(btn, className, content, onSelect, _options = {}) {
  closeExportPopup();
  closeAllPopups();

  const popup = document.createElement('div');
  popup.className = `manager-footer-export-popup manager-footer-popup ${className}`;
  popup.innerHTML = content;

  document.body.appendChild(popup);
  positionPopup(popup, btn, 'footer-riseup');

  setTimeout(() => {
    popup.classList.add('visible');
  }, 10);

  // Handle item clicks
  popup.querySelectorAll('[data-value]').forEach(item => {
    item.addEventListener('click', () => {
      const value = item.dataset.value;
      closeExportPopup();
      if (onSelect) onSelect(value, item.textContent.trim());
    });
  });

  // Outside click handler
  activeExportCloseHandler = (evt) => {
    if (!popup.contains(evt.target) && !btn.contains(evt.target)) {
      closeExportPopup();
    }
  };
  document.addEventListener('click', activeExportCloseHandler);

  // Listen for close-all-popups
  const closeOnAllPopups = () => closeExportPopup();
  document.addEventListener('close-all-popups', closeOnAllPopups);
  popup._closeOnAllPopupsHandler = closeOnAllPopups;

  activeExportPopup = popup;
  processIcons(popup);
}

// ===== Popup Factory =====

/**
 * Create a generic popup with header and content
 * @param {Object} config - Configuration
 * @returns {Object} { popup, show, hide }
 */
export function createPopup(config) {
  const {
    className = 'manager-ui-popup',
    headerContent = '',
    content = '',
    position = 'header-dropdown',
    onShow,
    onHide,
  } = config;

  let popup = null;
  let button = null;
  let isVisible = false;

  function buildContent() {
    let html = '';
    if (headerContent) {
      html += `<div class="manager-ui-popup-header">${headerContent}</div>`;
    }
    if (content) {
      html += `<div class="manager-ui-popup-content">${content}</div>`;
    }
    return html;
  }

  function show(btn) {
    button = btn;
    closeAllPopups();
    closeExportPopup();

    popup = document.createElement('div');
    popup.className = className;
    popup.innerHTML = buildContent();

    document.body.appendChild(popup);
    positionPopup(popup, btn, position);

    isVisible = true;
    btn.classList.add('popup-active');

    setTimeout(() => {
      popup.classList.add('visible');
    }, 10);

    setTimeout(() => {
      document.addEventListener('click', handleOutsideClick);
      document.addEventListener('keydown', handleEscapeKey);
    }, 0);

    if (onShow) onShow(popup);
    processIcons(popup);
  }

  function hide(skipAnimation = false) {
    if (!popup) return;

    isVisible = false;
    if (button) {
      button.classList.remove('popup-active');
      button = null;
    }

    if (skipAnimation || !popup.parentNode) {
      if (popup && popup.parentNode) popup.remove();
      popup = null;
      document.removeEventListener('click', handleOutsideClick);
      document.removeEventListener('keydown', handleEscapeKey);
      if (onHide) onHide();
      return;
    }

    popup.classList.remove('visible');
    const duration = getTransitionDuration(popup);

    setTimeout(() => {
      if (popup && popup.parentNode) {
        popup.remove();
      }
      popup = null;
      document.removeEventListener('click', handleOutsideClick);
      document.removeEventListener('keydown', handleEscapeKey);
      if (onHide) onHide();
    }, duration);
  }

  function toggle(btn) {
    if (isVisible) {
      hide();
    } else {
      show(btn);
    }
  }

  return { popup, show, hide, toggle, get isVisible() { return isVisible; } };
}

// ===== Exports =====

export const popupState = {
  get shortcuts() { return activeShortcutsPopup; },
  get tours() { return activeToursPopup; },
  get training() { return activeTrainingPopup; },
  get managerMenu() { return activeManagerMenuPopup; },
  get export() { return activeExportPopup; },
  get zoom() { return document.querySelector('.zoom-popup.visible'); },
};

/**
  * Check if any popup is currently visible
  * @returns {boolean}
  */
 export function isAnyPopupOpen() {
   return !!(activeShortcutsPopup || activeToursPopup || activeTrainingPopup || 
             activeManagerMenuPopup || activeExportPopup || 
             document.querySelector('.zoom-popup.visible'));
 }

 // ===== Consolidated Popup System =====

 /**
  * Unified popup state for use by consolidated functions
  */
 let activePopup = null;
 let activePopupButton = null;
 let activePopupOutsideHandler = null;
let activePopupEscapeHandler = null;
  let activePopupCloseAllHandler = null;
  let activePopupRepositionHandler = null;

 /**
  * Show a popup with standardized behavior
  * - If already open on the same button, toggles it closed
  * - Handles animation from scale(0.5) to scale(1)
  * - For footer-riseup: repositions on scroll/resize
  * - Sets up event listeners for outside click, escape key, and close-all-popups
  * 
  * @param {HTMLElement} btn - Button that toggles the popup
  * @param {string} className - CSS class for the popup
  * @param {string} content - Inner HTML content
  * @param {Object} options - Options
  * @param {string} options.position - 'header-dropdown' (default) or 'footer-riseup'
  * @param {string} options.title - Optional title text
  * @param {Function} options.onSelect - Callback when item selected (receives element)
  * @param {string} options.selector - CSS selector for clickable items (default: '[data-value]')
  * @returns {HTMLElement} The created popup element
  */
 export function showPopup(btn, className, content, options = {}) {
   const {
     position = 'header-dropdown',
     title,
     onSelect,
     selector = '[data-value]',
   } = options;

   // Toggle: if already open on same button, close it instead
   if (activePopup && activePopupButton === btn) {
     hideActivePopup();
     return null;
   }

   // Close any existing popup first
   hideActivePopup();
   closeAllPopups(false);

   // Create popup element
   const popup = document.createElement('div');
   popup.className = className;
   
   if (title) {
     popup.innerHTML = `
       <div class="manager-ui-popup-header">
         <span class="manager-ui-popup-title">${title}</span>
       </div>
       <div class="manager-ui-popup-content">${content}</div>
     `;
   } else {
     popup.innerHTML = content;
   }

   document.body.appendChild(popup);
   positionPopup(popup, btn, position);

   // Track state
   activePopup = popup;
   activePopupButton = btn;
   btn.classList.add('popup-active');

   // Animate in
   setTimeout(() => popup.classList.add('visible'), 10);

   // Handle item selections
   if (onSelect) {
     popup.querySelectorAll(selector).forEach(item => {
       item.addEventListener('click', () => {
         onSelect(item, item.textContent.trim());
         hideActivePopup();
       });
     });
   }

   // Set up close handlers
   activePopupOutsideHandler = (evt) => {
     if (!popup.contains(evt.target) && !btn.contains(evt.target)) {
       hideActivePopup();
     }
   };

   activePopupEscapeHandler = (evt) => {
     if (evt.key === 'Escape') {
       hideActivePopup();
     }
   };

   activePopupCloseAllHandler = () => hideActivePopup();

   // Reposition handler for footer-riseup popups (rises up from below)
   activePopupRepositionHandler = () => {
     positionPopup(popup, btn, position);
   };

   setTimeout(() => {
     document.addEventListener('click', activePopupOutsideHandler);
     document.addEventListener('keydown', activePopupEscapeHandler);
     document.addEventListener('close-all-popups', activePopupCloseAllHandler);
     // Add repositioning for footer-riseup (rises up from below)
     if (position === 'footer-riseup') {
       window.addEventListener('resize', activePopupRepositionHandler);
       document.addEventListener('scroll', activePopupRepositionHandler, true);
     }
   }, 0);

   return popup;
 }

/**
 * Hide the active popup with proper animation
 * @param {boolean} skipAnimation - If true, remove immediately
 */
export function hideActivePopup(skipAnimation = false) {
   if (!activePopup) {
     clearPopupState();
     return;
   }

   if (skipAnimation || !activePopup.parentNode) {
     if (activePopup && activePopup.parentNode) {
       activePopup.remove();
     }
     clearPopupState();
     return;
   }

   // Remove visible class to trigger reverse animation (scale down)
   activePopup.classList.remove('visible');

   const duration = getTransitionDuration(activePopup);
   setTimeout(() => {
     if (activePopup && activePopup.parentNode) {
       activePopup.remove();
     }
     clearPopupState();
   }, duration);
 }

 function clearPopupState() {
   if (activePopupButton) {
     activePopupButton.classList.remove('popup-active');
     activePopupButton = null;
   }
   if (activePopupOutsideHandler) {
     document.removeEventListener('click', activePopupOutsideHandler);
     activePopupOutsideHandler = null;
   }
   if (activePopupEscapeHandler) {
     document.removeEventListener('keydown', activePopupEscapeHandler);
     activePopupEscapeHandler = null;
   }
   if (activePopupCloseAllHandler) {
     document.removeEventListener('close-all-popups', activePopupCloseAllHandler);
     activePopupCloseAllHandler = null;
   }
   if (activePopupRepositionHandler) {
     window.removeEventListener('resize', activePopupRepositionHandler);
     document.removeEventListener('scroll', activePopupRepositionHandler, true);
     activePopupRepositionHandler = null;
   }
   activePopup = null;
 }

 export { hideShortcutsPopup };