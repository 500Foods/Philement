/**
 * Shortcuts Manager
 *
 * Wrapper functions for keyboard shortcut registration.
 * These functions integrate with the tooltip system to display shortcuts.
 */

import { getTip, _registerShortcutKey, _unregisterShortcutKey } from './tooltip-api.js';
import { log, Subsystems, Status } from './log.js';
import { registerShortcut as shortcutsRegister, unregisterShortcut as shortcutsUnregister, getAllShortcuts as shortcutsGetAll } from './shortcuts.js';

// ===== Tooltip Update Helper =====

/**
 * Update tooltips for elements associated with a shortcut.
 * Finds elements with data-shortcut-id matching the shortcut id
 * and appends the key combo to their tooltip content.
 */
function _updateTooltipForShortcut(id, key) {
  document.querySelectorAll(`[data-shortcut-id="${id}"]`).forEach((el) => {
    if (!el.dataset.tooltipOriginal) {
      el.dataset.tooltipOriginal = el.getAttribute('data-tooltip') || '';
    }
    const original = el.dataset.tooltipOriginal;
    if (!original) return;

    const newContent = `${original}<br><span class="li-tip-kbd">${key}</span>`;
    el.setAttribute('data-tooltip', newContent);

    const t = getTip(el);
    if (t) t.updateContent(newContent);
  });
}

// ===== Keyboard Shortcuts =====

/**
 * Register a keyboard shortcut
 * @param {string} id - Unique identifier for the shortcut
 * @param {string} key - Key combination (e.g., 'Ctrl+S', 'F1')
 * @param {string} description - Human-readable description
 * @param {Function} handler - Function to call when shortcut is triggered
 * @param {Object} options - Additional options
 * @param {string} options.managerId - Optional manager ID this shortcut belongs to
 */
export function registerShortcut(id, key, description, handler, options = {}) {
  shortcutsRegister(id, { key, description, handler, options });
  _registerShortcutKey(id, key);
  _updateTooltipForShortcut(id, key);
  log(Subsystems.MANAGER, Status.INFO, `[Shortcuts] Registered shortcut: ${id} (${key})`);
}

/**
 * Unregister a keyboard shortcut
 * @param {string} id - Shortcut identifier
 */
export function unregisterShortcut(id) {
  if (shortcutsGetAll().some(s => s.id === id)) {
    shortcutsUnregister(id);
    _unregisterShortcutKey(id);
    document.querySelectorAll(`[data-shortcut-id="${id}"]`).forEach((el) => {
      const original = el.dataset.tooltipOriginal;
      if (original) {
        el.setAttribute('data-tooltip', original);
        delete el.dataset.tooltipOriginal;
        const t = getTip(el);
        if (t) t.updateContent(original);
      }
    });
    log(Subsystems.MANAGER, Status.INFO, `[Shortcuts] Unregistered shortcut: ${id}`);
  }
}

/**
 * Unregister all shortcuts for a specific manager
 * @param {string} managerId - Manager ID
 */
export function unregisterManagerShortcuts(managerId) {
  shortcutsGetAll().forEach(s => {
    if (s.options?.managerId === managerId) {
      shortcutsUnregister(s.id);
      _unregisterShortcutKey(s.id);
    }
  });
}

/**
 * Get all registered shortcuts
 * @returns {Array} Array of shortcut objects
 */
export function getAllShortcuts() {
  return shortcutsGetAll();
}

/**
 * Get shortcuts for a specific manager
 * @param {string} managerId - Manager ID
 * @returns {Array} Array of shortcut objects
 */
export function getManagerShortcuts(managerId) {
  return shortcutsGetAll().filter(s => s.options?.managerId === managerId);
}
