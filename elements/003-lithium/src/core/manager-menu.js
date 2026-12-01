/**
 * Manager Menu
 *
 * Handles the manager menu popup (toolbox icon) with profile navigation.
 */

import { processIcons } from './icons.js';
import { eventBus } from './event-bus.js';
import { log, Subsystems, Status } from './log.js';
import { showPopup, hideActivePopup } from './popup.js';
import { closeAllPopups, registerCloseCallback } from './manager-popup-state.js';
import { authQuery } from '../shared/conduit.js';
import { getMenu, buildManagerIconsRegistry } from '../shared/menu.js';

// ===== State =====

let activeManagerMenuPopup = null;
let activeManagerMenuButton = null;
let menuDataCache = null;

// ===== Profile Menu Items =====

/**
 * Get profile menu items for a manager
 * @param {string|number} managerId - The manager ID
 * @param {Object} api - API client
 * @returns {string} HTML content for menu items
 */
async function getManagerProfileMenuItems(managerId, api) {
  try {
    if (menuDataCache) {
      log(Subsystems.MANAGER, Status.DEBUG, `[ManagerMenu] Using cached menu data for manager ${managerId}`);
      const cached = menuDataCache[managerId];
      if (cached) {
        return cached.html;
      }
    }

    log(Subsystems.MANAGER, Status.INFO, `[ManagerMenu] Fetching profile menu items for manager ${managerId}`);

    const allLookupRows = await authQuery(api, 26, {
      INTEGER: { LOOKUPID: 60 }
    });

    const menuData = allLookupRows?.find(row => row.key_idx === 1);

    if (!menuData) {
      log(Subsystems.MANAGER, Status.WARN, `[ManagerMenu] No data for Lookup 60 key_idx 1`);
      return '';
    }
    if (!menuData.collection) {
      log(Subsystems.MANAGER, Status.WARN, `[ManagerMenu] No collection in menuData`);
      return '';
    }

    let menuObject;
    try {
      menuObject = JSON.parse(menuData.collection);
    } catch (_e) {
      log(Subsystems.MANAGER, Status.WARN, `[ManagerMenu] Invalid JSON in Lookup 60 key_idx 1`);
      return '';
    }

    if (!menuObject || typeof menuObject !== 'object') {
      log(Subsystems.MANAGER, Status.WARN, `[ManagerMenu] menuObject is not an object`);
      return '';
    }

    const managerKey = String(managerId).padStart(3, '0');
    const menuArray = menuObject[managerKey];

    if (!Array.isArray(menuArray) || menuArray.length < 2) {
      log(Subsystems.MANAGER, Status.WARN, `[ManagerMenu] Invalid menu array for manager ${managerKey}`);
      return '';
    }

    const sectionIndices = menuArray.slice(1);

    const mainMenuData = await getMenu(api);
    const managerIcons = buildManagerIconsRegistry(mainMenuData);

    const sectionRows = allLookupRows?.filter(row => row.key_idx !== 1 && row.collection) || [];

    const sectionMap = new Map();
    sectionRows.forEach(row => {
      try {
        const sectionData = JSON.parse(row.collection);
        if (Array.isArray(sectionData) && sectionData.length >= 3) {
          const [, icon, label] = sectionData;
          sectionMap.set(row.key_idx, { icon, label });
        }
      } catch (_e) {
        // Ignore invalid rows
      }
    });

    const defaultSections = [
      { index: -1, icon: '<fa fa-id-card></fa>', label: 'Account' },
      { index: -2, icon: '<fa fa-id-badge></fa>', label: 'Names' },
      { index: -3, icon: '<fa fa-address-book></fa>', label: 'Addresses' },
      { index: -4, icon: '<fa fa-at></fa>', label: 'E-Mail' },
      { index: -5, icon: '<fa fa-phone></fa>', label: 'Phone' },
      { index: -6, icon: '<fa fa-key></fa>', label: 'Authentication' },
      { index: -7, icon: '<fa fa-user-key></fa>', label: 'Tokens' },
      { index: -8, icon: '<fa fa-globe></fa>', label: 'Language' },
      { index: -9, icon: '<fa fa-calendar></fa>', label: 'Date Formats' },
      { index: -10, icon: '<fa fa-00></fa>', label: 'Number Formats' },
      { index: -11, icon: '<fa fa-atom-simple></fa>', label: 'Startup' },
      { index: -12, icon: '<fa fa-bell></fa>', label: 'Notifications' },
      { index: -13, icon: '<fa fa-bell-concierge></fa>', label: 'Concierge' },
      { index: -14, icon: '<fa fa-note-sticky></fa>', label: 'Annotations' },
      { index: -15, icon: '<fa fa-signs-post></fa>', label: 'Tours' },
      { index: -16, icon: '<fa fa-graduation-cap></fa>', label: 'Training' },
      { index: -17, icon: '<fa fa-receipt></fa>', label: 'Login History' },
    ];

    defaultSections.forEach(def => {
      if (!sectionMap.has(def.index)) {
        sectionMap.set(def.index, { icon: def.icon, label: def.label });
      }
    });

    Object.entries(managerIcons).forEach(([id, info]) => {
      const managerId = parseInt(id, 10);
      if (sectionMap.has(managerId)) {
        sectionMap.set(managerId, {
          icon: info.iconHtml || sectionMap.get(managerId).icon,
          label: info.name || sectionMap.get(managerId).label
        });
      } else {
        sectionMap.set(managerId, { icon: info.iconHtml || '<fa fa-cube></fa>', label: info.name || `Manager ${id}` });
      }
    });

    let html = '';
    sectionIndices.forEach(index => {
      const section = sectionMap.get(index);
      if (section) {
        html += `
          <button type="button" class="manager-ui-menu-item" data-value="profile:${index}">
            ${section.icon}
            <span>${section.label}</span>
          </button>
        `;
      }
    });

    if (!menuDataCache) menuDataCache = {};
    menuDataCache[managerId] = { html };

    return html;
  } catch (error) {
    log(Subsystems.MANAGER, Status.ERROR, `[ManagerMenu] Error loading profile menu items:`, error);
    return '';
  }
}

// ===== Show/Hide Manager Menu Popup =====

/**
 * Show manager menu popup
 * @param {HTMLElement} button - The button that triggered the popup
 * @param {string|number} managerId - The manager ID
 * @param {Object} api - API client
 */
async function showManagerMenuPopup(button, managerId, api) {
  closeAllPopups();

  let content = `
    <button type="button" class="manager-ui-menu-item" data-value="refresh">
      <fa fa-sync></fa>
      <span>Refresh Manager</span>
    </button>
  `;

  if (managerId && api) {
    try {
      const profileItems = await getManagerProfileMenuItems(managerId, api);
      content += profileItems;
    } catch (error) {
      log(Subsystems.MANAGER, Status.WARN, `[ManagerMenu] Failed to load profile menu items:`, error);
    }
  }

  activeManagerMenuPopup = showPopup(button, 'manager-ui-popup manager-header-popup', content, {
    position: 'header-dropdown',
    title: 'Manager Menu',
    onSelect: (item) => {
      const action = item.dataset.value;
      if (action === 'refresh') {
        eventBus.emit('manager:refresh');
      } else if (action.startsWith('profile:')) {
        const sectionIndex = parseInt(action.replace('profile:', ''), 10);
        openUserProfileSection(sectionIndex);
      }
      hideActivePopup();
    },
  });

  if (activeManagerMenuPopup) {
    processIcons(activeManagerMenuPopup);
  }
}

/**
 * Open User Profile Manager and select a specific section
 * @param {number} sectionIndex - The section index to select
 */
function openUserProfileSection(sectionIndex) {
  log(Subsystems.MANAGER, Status.INFO, `[ManagerMenu] Opening User Profile Manager for section ${sectionIndex}`);

  if (window.lithiumApp) {
    window.lithiumApp.loadUtilityManager('user-profile').then(() => {
      const loadedEntry = window.lithiumApp.loadedManagers.get('utility:user-profile');
      const manager = loadedEntry?.instance;
      if (manager && manager.selectSection) {
        manager.selectSection(sectionIndex);
      } else {
        log(Subsystems.MANAGER, Status.ERROR, `[ManagerMenu] Profile Manager not found or selectSection not available`);
      }
    }).catch(error => {
      log(Subsystems.MANAGER, Status.ERROR, `[ManagerMenu] Failed to open User Profile Manager: ${error?.message || error}`);
    });
  } else {
    log(Subsystems.MANAGER, Status.ERROR, `[ManagerMenu] window.lithiumApp not available`);
  }
}

/**
 * Hide manager menu popup
 * @param {boolean} skipAnimation - If true, remove immediately without animation
 */
function hideManagerMenuPopup(skipAnimation = false) {
  if (activeManagerMenuPopup) {
    hideActivePopup(skipAnimation);
    activeManagerMenuPopup = null;
  }
  if (activeManagerMenuButton) {
    activeManagerMenuButton.classList.remove('popup-active');
    activeManagerMenuButton = null;
  }
}

export { showManagerMenuPopup, hideManagerMenuPopup, openUserProfileSection };

// Register close callback for closeAllPopups
registerCloseCallback((skipAnimation) => {
  hideManagerMenuPopup(skipAnimation);
});
