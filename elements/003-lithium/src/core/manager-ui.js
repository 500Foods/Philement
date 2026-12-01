/**
 * Manager UI - Main Entry Point
 *
 * Re-exports from all manager UI sub-modules.
 * This file replaces the original monolithic manager-ui.js (2490 lines)
 * which has been split into smaller, more maintainable modules.
 */

// ===== Imports =====

import { eventBus } from './event-bus.js';
import { log, Subsystems, Status } from './log.js';
import { getAllShortcuts as shortcutsGetAll, matchingShortcut, visibleManagerId } from './shortcuts.js';
import { registerShortcut } from './shortcuts-manager.js';
import { toggleFullscreen } from './fullscreen.js';

// ===== Re-exports from sub-modules =====

export { registerShortcut, unregisterShortcut, unregisterManagerShortcuts, getAllShortcuts, getManagerShortcuts } from './shortcuts-manager.js';
export { setManagerTours, getManagerTours, loadManagerTours, setManagerTraining, getManagerTraining, defaultTraining } from './tours-manager.js';
export { isFullscreen, toggleFullscreen, updateFullscreenIcon } from './fullscreen.js';
export { closeAllPopups } from './manager-popup-state.js';
export { positionPopup } from './manager-header-buttons.js';
export { createPopup, popupState, showShortcutsPopup, hideShortcutsPopup } from './popup.js';

export {
  createShortcutsButton,
  createZoomButton,
  createFullscreenButton,
  createCloseButton,
  createCrimsonButton,
  createNotificationsButton,
  createConciergeButton,
  createAnnotationsButton,
  createToursButton,
  createTrainingButton,
  createManagerMenuButton,
  createTerminalButton,
  setupHeaderButtons,
  setupFooterButtons,
} from './manager-header-buttons.js';

export { LithiumEditorFooter } from './editor-footer.js';
export { showManagerMenuPopup, hideManagerMenuPopup, openUserProfileSection } from './manager-menu.js';
export { showExportPopup, closeExportPopup, setExportButtonFormat, DEFAULT_EXPORT_OPTIONS, DEFAULT_REPORT_OPTIONS, setupManagerFooterIcons } from './manager-export.js';
export { LithiumToolbar, createToolbar, setupToolbar, initToolbars, recalculateToolbarBreakpoint } from './toolbar.js';
export { extractFontsFromStylesheets, createFontPopup } from './font-popup.js';

// ===== Initialization =====

/**
 * Initialize global keyboard shortcut handler
 */
function initGlobalShortcuts() {
  document.addEventListener('keydown', (e) => {
    const match = matchingShortcut(shortcutsGetAll(), e, visibleManagerId(document));
    if (!match) return;
    const activeElement = document.activeElement;
    const isTyping = activeElement && (
      activeElement.tagName === 'INPUT' ||
      activeElement.tagName === 'TEXTAREA' ||
      activeElement.isContentEditable
    );
    if (isTyping) return;
    e.preventDefault();
    e.stopPropagation();
    match.handler();
  });
}

// Initialize on module load
initGlobalShortcuts();

// Register default global shortcuts
registerShortcut('logout', 'Ctrl+Shift+L', 'Open logout panel', () => {
  eventBus.emit('logout:show');
});

registerShortcut('reload', 'Ctrl+Shift+R', 'Reload page', () => {
  window.location.reload(true);
});

registerShortcut('editsave', 'Ctrl+Enter', 'Save changes', () => {
  eventBus.emit('edit:save');
});

registerShortcut('editcancel', 'Esc', 'Cancel changes', () => {
  eventBus.emit('edit:cancel');
});

registerShortcut('fullscreen', 'F11', 'Toggle fullscreen', () => {
  toggleFullscreen();
});

registerShortcut('shortcuts', 'Ctrl+Shift+?', 'Show shortcuts', () => {
  eventBus.emit('shortcuts');
});

log(Subsystems.MANAGER, Status.INFO, '[ManagerUI] Initialized');
