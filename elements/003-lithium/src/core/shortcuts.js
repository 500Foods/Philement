/**
 * Shortcuts Registry
 *
 * Simple module to store global keyboard shortcuts.
 * Separated from manager-ui.js to avoid circular dependencies.
 *
 * @module core/shortcuts
 */

// Global keyboard shortcuts registry
const globalShortcuts = new Map();

/**
 * Register a keyboard shortcut
 * @param {string} id - Shortcut ID
 * @param {Object} data - Shortcut data { key, description, options }
 */
export function registerShortcut(id, data) {
  globalShortcuts.set(id, data);
}

/**
 * Unregister a keyboard shortcut
 * @param {string} id - Shortcut ID
 */
export function unregisterShortcut(id) {
  globalShortcuts.delete(id);
}

/**
 * Get all registered shortcuts
 * @returns {Array} Array of shortcut objects
 */
export function getAllShortcuts() {
  return Array.from(globalShortcuts.entries()).map(([id, data]) => ({
    id,
    ...data,
  }));
}

/**
 * Get shortcuts for a specific manager
 * @param {string} managerId - Manager ID
 * @returns {Array} Array of shortcut objects
 */
export function getManagerShortcuts(managerId) {
  return getAllShortcuts().filter(s => s.options?.managerId === managerId);
}

/**
 * Key combo for a keydown event. A one-character key is uppercased
 * so Ctrl+Z matches the event key `z`. Cmd is recorded as Ctrl.
 * @param {KeyboardEvent|{ ctrlKey?: boolean, metaKey?: boolean, shiftKey?: boolean, altKey?: boolean, key?: string }} event
 * @returns {string}
 */
export function shortcutCombo(event) {
  const parts = [];
  if (event.ctrlKey || event.metaKey) parts.push('Ctrl');
  if (event.shiftKey) parts.push('Shift');
  if (event.altKey) parts.push('Alt');
  let name = typeof event.key === 'string' ? event.key : '';
  if (name.length === 1) name = name.toUpperCase();
  parts.push(name);
  return parts.join('+');
}

/**
 * Id of the visible manager slot, or '' when none is showing.
 * @param {ParentNode} root
 * @returns {string}
 */
export function visibleManagerId(root) {
  const slot = root && root.querySelector
    ? root.querySelector('.manager-slot.slot-visible')
    : null;
  if (!slot || !slot.id.startsWith('manager-slot-')) return '';
  return slot.id.slice('manager-slot-'.length);
}

/**
 * The shortcut this event should run. A manager-owned shortcut runs
 * only while that manager's slot is visible. The first match wins.
 * @param {Array<{ key: string, options?: { managerId?: string } }>} shortcuts
 * @param {Parameters<typeof shortcutCombo>[0]} event
 * @param {string} visibleId
 * @returns {object|null}
 */
export function matchingShortcut(shortcuts, event, visibleId) {
  const combo = shortcutCombo(event);
  for (const shortcut of shortcuts) {
    if (shortcut.key !== combo) continue;
    const owner = shortcut.options && shortcut.options.managerId;
    if (owner === undefined || owner === null || owner === '') return shortcut;
    if (String(owner) === String(visibleId)) return shortcut;
  }
  return null;
}

/**
 * Unregister all shortcuts for a specific manager
 * @param {string} managerId - Manager ID
 */
export function unregisterManagerShortcuts(managerId) {
  for (const [id, shortcut] of globalShortcuts.entries()) {
    if (shortcut.options?.managerId === managerId) {
      globalShortcuts.delete(id);
    }
  }
}