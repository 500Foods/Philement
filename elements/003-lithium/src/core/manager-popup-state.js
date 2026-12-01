/**
 * Manager Popup State
 *
 * Centralized state management for popups.
 * Uses callback registry to avoid circular dependencies.
 */

// ===== State =====

export let activeShortcutsButton = null;
export let activeToursButton = null;
export let activeTrainingButton = null;
export let activeManagerMenuButton = null;

// ===== Close Callbacks =====

const closeCallbacks = [];

/**
 * Register a callback to be called when closeAllPopups is called.
 * @param {Function} callback - Function that closes a popup (receives skipAnimation boolean)
 */
export function registerCloseCallback(callback) {
  closeCallbacks.push(callback);
}

// ===== Close All Popups =====

/**
 * Close all active popups
 * @param {boolean} skipAnimation - If true, skip animation (default: false)
 */
export function closeAllPopups(skipAnimation = false) {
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

  // Call registered close callbacks
  closeCallbacks.forEach(cb => cb(skipAnimation));

  // Dispatch event for other popup systems to close
  document.dispatchEvent(new CustomEvent('close-all-popups'));
}
