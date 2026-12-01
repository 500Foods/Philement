/**
 * Manager Header/Footer Buttons
 *
 * Creates standard header and footer buttons for managers.
 * Includes: shortcuts, zoom, fullscreen, close, crimson,
 * notifications, concierge, annotations, tours, training, manager menu, terminal.
 */

 import { processIcons } from './icons.js';
import { eventBus } from './event-bus.js';
import { log, Subsystems, Status } from './log.js';
import { positionPopup, showToursPopup, showTrainingPopup } from './popup.js';
import { showShortcutsPopup } from './popup.js';
import { toggleFullscreen, updateFullscreenIcon } from './fullscreen.js';
import { showManagerMenuPopup } from './manager-menu.js';
import { createZoomButton as createZoomButtonImpl, toggleZoomPopup } from './zoom-control.js';

export { positionPopup };

// ===== Shortcuts Button =====

export function createShortcutsButton() {
  const button = document.createElement('button');
  button.type = 'button';
  button.className = 'subpanel-header-btn subpanel-header-close manager-ui-btn manager-ui-shortcuts-btn';
  button.title = 'Keyboard Shortcuts';
  button.innerHTML = '<fa fa-command></fa>';

  button.addEventListener('click', (e) => {
    e.stopPropagation();
    showShortcutsPopup(button);
  });

  return button;
}

// ===== Zoom Button =====

export async function createZoomButton() {
  return createZoomButtonImpl();
}

// ===== Fullscreen Button =====

export function createFullscreenButton() {
  const button = document.createElement('button');
  button.type = 'button';
  button.className = 'subpanel-header-btn subpanel-header-close manager-ui-btn manager-ui-fullscreen-btn';
  button.dataset.tooltip = 'Toggle Fullscreen';
  button.dataset.shortcutId = 'fullscreen';
  button.innerHTML = '<fa fa-maximize></fa>';

  button.addEventListener('click', (e) => {
    e.stopPropagation();
    toggleFullscreen();
  });

  const updateIcon = () => updateFullscreenIcon(button);
  document.addEventListener('fullscreenchange', updateIcon);
  document.addEventListener('webkitfullscreenchange', updateIcon);
  document.addEventListener('mozfullscreenchange', updateIcon);
  document.addEventListener('MSFullscreenChange', updateIcon);

  button._cleanupFullscreen = () => {
    document.removeEventListener('fullscreenchange', updateIcon);
    document.removeEventListener('webkitfullscreenchange', updateIcon);
    document.removeEventListener('mozfullscreenchange', updateIcon);
    document.removeEventListener('MSFullscreenChange', updateIcon);
  };

  return button;
}

// ===== Close Button =====

export function createCloseButton(onClose) {
  const button = document.createElement('button');
  button.type = 'button';
  button.className = 'subpanel-header-btn subpanel-header-close manager-ui-btn manager-ui-close-btn';
  button.title = 'Close';
  button.dataset.tooltip = 'Close';
  button.dataset.shortcutId = 'close';
  button.innerHTML = '<fa fa-xmark></fa>';

  button.addEventListener('click', (e) => {
    e.stopPropagation();
    if (onClose) onClose();
  });

  return button;
}

// ===== Crimson Button =====

export function createCrimsonButton() {
  const button = document.createElement('button');
  button.type = 'button';
  button.className = 'subpanel-header-btn subpanel-header-close manager-ui-btn manager-ui-crimson-btn slot-footer-anchor';
  button.dataset.tooltip = 'Chat with Crimson';
  button.dataset.shortcutId = 'crimson';
  button.innerHTML = '<i class="fa-kit-duotone fa-crimson"></i>';

  button.addEventListener('click', (e) => {
    e.stopPropagation();
    import('../managers/crimson/crimson.js').then(({ toggleCrimson }) => {
      toggleCrimson();
    });
  });

  return button;
}

// ===== Notifications Button =====

export function createNotificationsButton() {
  let count = 0;

  const button = document.createElement('button');
  button.type = 'button';
  button.className = 'subpanel-header-btn subpanel-header-close manager-ui-btn manager-ui-notifications-btn';
  button.title = 'Notifications';
  button.innerHTML = `
    <fa fa-bell></fa>
    <span class="btn-counter" data-counter="notifications" style="display: none;">0</span>
  `;

  const counterEl = button.querySelector('.btn-counter');

  const updateCount = (newCount) => {
    count = newCount;
    if (counterEl) {
      counterEl.textContent = String(count).padStart(3, '0');
      counterEl.style.display = count > 0 ? '' : 'none';
    }
  };

  button.addEventListener('click', (e) => {
    e.stopPropagation();
    eventBus.emit('notifications:open');
  });

  return { button, updateCount };
}

// ===== Concierge Button =====

export function createConciergeButton() {
  let count = 0;

  const button = document.createElement('button');
  button.type = 'button';
  button.className = 'subpanel-header-btn subpanel-header-close manager-ui-btn manager-ui-concierge-btn';
  button.title = 'Concierge';
  button.innerHTML = `
    <fa fa-bell-concierge></fa>
    <span class="btn-counter" data-counter="concierge" style="display: none;">0</span>
  `;

  const counterEl = button.querySelector('.btn-counter');

  const updateCount = (newCount) => {
    count = newCount;
    if (counterEl) {
      counterEl.textContent = String(count).padStart(3, '0');
      counterEl.style.display = count > 0 ? '' : 'none';
    }
  };

  button.addEventListener('click', (e) => {
    e.stopPropagation();
    eventBus.emit('concierge:open');
  });

  return { button, updateCount };
}

// ===== Annotations Button =====

export function createAnnotationsButton() {
  let count = 0;

  const button = document.createElement('button');
  button.type = 'button';
  button.className = 'subpanel-header-btn subpanel-header-close manager-ui-btn manager-ui-annotations-btn';
  button.title = 'Annotations';
  button.innerHTML = `
    <fa fa-note-sticky></fa>
    <span class="btn-counter" data-counter="annotations" style="display: none;">0</span>
  `;

  const counterEl = button.querySelector('.btn-counter');

  const updateCount = (newCount) => {
    count = newCount;
    if (counterEl) {
      counterEl.textContent = String(count).padStart(3, '0');
      counterEl.style.display = count > 0 ? '' : 'none';
    }
  };

  button.addEventListener('click', (e) => {
    e.stopPropagation();
    eventBus.emit('annotations:open');
  });

  return { button, updateCount };
}

// ===== Tours Button =====

export function createToursButton(managerId) {
  const button = document.createElement('button');
  button.type = 'button';
  button.className = 'subpanel-header-btn subpanel-header-close manager-ui-btn manager-ui-tours-btn';
  button.title = 'Tour Suggestions';
  button.innerHTML = '<fa fa-signs-post></fa>';

  button.addEventListener('click', (e) => {
    e.stopPropagation();
    showToursPopup(button, managerId);
  });

  return button;
}

// ===== Training Button =====

export function createTrainingButton(managerId) {
  const button = document.createElement('button');
  button.type = 'button';
  button.className = 'subpanel-header-btn subpanel-header-close manager-ui-btn manager-ui-training-btn';
  button.title = 'Training Courses';
  button.innerHTML = '<fa fa-graduation-cap fa-flip-horizontal></fa>';

  button.addEventListener('click', (e) => {
    e.stopPropagation();
    showTrainingPopup(button, managerId);
  });

  return button;
}

// ===== Manager Menu Button =====

export function createManagerMenuButton(managerId, api) {
  const button = document.createElement('button');
  button.type = 'button';
  button.className = 'subpanel-header-btn subpanel-header-close manager-ui-btn manager-ui-manager-menu-btn';
  button.title = 'Manager Menu';
  button.innerHTML = '<fa fa-gear-complex></fa>';

  button.addEventListener('click', (e) => {
    e.stopPropagation();
    showManagerMenuPopup(button, managerId, api);
  });

  return button;
}

// ===== Terminal Button =====

export function createTerminalButton() {
  const button = document.createElement('button');
  button.type = 'button';
  button.className = 'subpanel-header-btn subpanel-header-close manager-ui-btn manager-ui-terminal-btn';
  button.title = 'Terminal';
  button.innerHTML = '<fa fa-square-terminal></fa>';

  button.addEventListener('click', (e) => {
    e.stopPropagation();
    import('../managers/terminal/terminal.js').then(({ toggleTerminal }) => {
      toggleTerminal();
    });
  });

  return button;
}

// ===== Header Setup =====

export function setupHeaderButtons(slotId, managerId, options = {}) {
  const {
    showKeyboard = true,
    showZoom = true,
    showFullscreen = true,
    showClose = true,
    showManagerMenu = true,
    onClose,
    group,
    api,
  } = options;

  const headerGroup = group || document.querySelector(`#${slotId} .manager-slot-header .subpanel-header-group`);
  if (!headerGroup) {
    log(Subsystems.MANAGER, Status.ERROR, `[ManagerUI] Header group not found for slot: ${slotId}`);
    return;
  }

  const placeholder = headerGroup.querySelectorAll('.slot-header-placeholder');
  const lastPlaceholder = placeholder[placeholder.length - 1];

  const insertAfterPlaceholder = (btn) => {
    if (lastPlaceholder && headerGroup.contains(lastPlaceholder)) {
      headerGroup.insertBefore(btn, lastPlaceholder.nextSibling);
    } else {
      headerGroup.appendChild(btn);
    }
  };

  if (showClose && onClose) {
    const closeBtn = createCloseButton(onClose);
    insertAfterPlaceholder(closeBtn);
  }

  if (showFullscreen) {
    const fsBtn = createFullscreenButton();
    insertAfterPlaceholder(fsBtn);
  }

  if (showZoom) {
    const zoomBtn = document.createElement('button');
    zoomBtn.type = 'button';
    zoomBtn.className = 'subpanel-header-btn subpanel-header-close manager-ui-btn manager-ui-zoom-btn';
    zoomBtn.title = 'Zoom';
    zoomBtn.dataset.tooltip = 'Zoom';
    zoomBtn.dataset.shortcutId = 'zoom';
    zoomBtn.innerHTML = '<fa fa-aperture></fa>';
    zoomBtn.addEventListener('click', (e) => {
      e.stopPropagation();
      toggleZoomPopup(zoomBtn);
    });
    insertAfterPlaceholder(zoomBtn);
  }

  if (showKeyboard) {
    const kbBtn = createShortcutsButton();
    kbBtn.dataset.shortcutId = 'shortcuts';
    insertAfterPlaceholder(kbBtn);
  }

  const terminalBtn = createTerminalButton();
  insertAfterPlaceholder(terminalBtn);

  if (showManagerMenu && managerId) {
    const menuBtn = createManagerMenuButton(managerId, api);
    insertAfterPlaceholder(menuBtn);
  }

  processIcons(headerGroup);
}

// ===== Footer Setup =====

export function setupFooterButtons(slotId, managerId, options = {}) {
  const {
    showCrimson = true,
    showNotifications = true,
    showConcierge = true,
    showAnnotations = true,
    showTours = true,
    showTraining = true,
    group,
    afterPlaceholder,
  } = options;

  const footerGroup = group || document.querySelector(`#${slotId} .manager-slot-footer .subpanel-header-group`);
  if (!footerGroup) {
    log(Subsystems.MANAGER, Status.ERROR, `[ManagerUI] Footer group not found for slot: ${slotId}`);
    return {};
  }

  const counterButtons = {};

  const insertButton = (btn) => {
    if (afterPlaceholder && footerGroup.contains(afterPlaceholder)) {
      footerGroup.insertBefore(btn, afterPlaceholder.nextSibling);
    } else {
      footerGroup.appendChild(btn);
    }
  };

  if (showTraining) {
    const btn = createTrainingButton(managerId);
    insertButton(btn);
  }

  if (showTours) {
    const btn = createToursButton(managerId);
    insertButton(btn);
  }

  if (showAnnotations) {
    const { button, updateCount } = createAnnotationsButton();
    counterButtons.annotations = { button, updateCount };
    insertButton(button);
  }

  if (showConcierge) {
    const { button, updateCount } = createConciergeButton();
    counterButtons.concierge = { button, updateCount };
    insertButton(button);
  }

  if (showNotifications) {
    const { button, updateCount } = createNotificationsButton();
    counterButtons.notifications = { button, updateCount };
    insertButton(button);
  }

  if (showCrimson) {
    const btn = createCrimsonButton();
    insertButton(btn);
  }

  processIcons(footerGroup);

  return counterButtons;
}
