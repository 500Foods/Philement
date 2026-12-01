/**
 * Tours and Training Manager
 *
 * Manages tours and training courses for managers.
 */

import { log, Subsystems, Status } from './log.js';
import { getToursForManager } from '../managers/tour/tour.js';

// ===== State =====

// Default training courses
const defaultTraining = [
  { id: 'welcome', label: 'Course: Welcome to Lithium', url: 'https://canvas.500courses.com/courses/801' },
];

// Manager-specific tours/training
const managerTours = new Map();
const managerTraining = new Map();

// ===== Tours =====

/**
 * Set tours for a specific manager
 * @param {string} managerId - Manager ID
 * @param {Array} tours - Array of tour objects { id, label, action }
 */
export function setManagerTours(managerId, tours) {
  managerTours.set(managerId, tours);
}

/**
 * Get tours for a manager (loads from Lookup #43 if not cached)
 * @param {string|number} managerId - Manager ID
 * @returns {Array} Array of tour objects
 */
export async function getManagerTours(managerId) {
  if (managerTours.has(managerId)) {
    return managerTours.get(managerId);
  }

  await loadManagerTours(managerId);
  return managerTours.get(managerId) || [];
}

/**
 * Load tours from Lookup #43 for a specific manager and populate managerTours
 * ONLY compares numeric IDs - "003.Profile" matches "003.User Profile" because both are ID 3
 * @param {string|number} managerId - Manager ID (numeric like 29, string key like 'user-profile', or formatted like "029.Query Manager")
 */
export async function loadManagerTours(managerId) {
  const api = window.lithiumApp?.api;
  if (!api) {
    log(Subsystems.MANAGER, Status.ERROR, '[Tours] API not available for loading tours');
    return;
  }

  let managerIdString;
  if (String(managerId).includes('.')) {
    managerIdString = managerId;
  } else if (/^\d+$/.test(String(managerId))) {
    managerIdString = `${String(parseInt(managerId, 10)).padStart(3, '0')}.Manager`;
  } else {
    const app = window.lithiumApp;
    const utilityDef = app?.utilityManagerRegistry?.[managerId];
    if (utilityDef) {
      managerIdString = `${String(utilityDef.id).padStart(3, '0')}.Manager`;
    } else {
      log(Subsystems.MANAGER, Status.WARN, `[Tours] Utility manager not found for key: ${managerId}`);
      return;
    }
  }

  log(Subsystems.MANAGER, Status.DEBUG, `[Tours] Loading tours for: ${managerIdString} (raw: ${managerId})`);

  try {
    const tours = await getToursForManager(api, managerIdString);

    const managerToursList = tours.map(t => ({
      id: t.id,
      label: t.name,
      icon: t.definition?.icon || '',
    }));

    log(Subsystems.MANAGER, Status.DEBUG, `[Tours] Manager: ${managerIdString} (raw: ${managerId}), tours with matching manager: ${managerToursList.length}`);

    if (managerToursList.length > 0) {
      setManagerTours(managerId, managerToursList);
      log(Subsystems.MANAGER, Status.INFO, `[Tours] Loaded ${managerToursList.length} tours for ${managerId}`);
    }
  } catch (error) {
    log(Subsystems.MANAGER, Status.ERROR, `[Tours] Failed to load tours: ${error.message}`);
  }
}

// ===== Training =====

/**
 * Set training courses for a specific manager
 * @param {string} managerId - Manager ID
 * @param {Array} courses - Array of course objects { id, label, url }
 */
export function setManagerTraining(managerId, courses) {
  managerTraining.set(managerId, courses);
}

/**
 * Get training courses for a manager (returns default if none set)
 * @param {string} managerId - Manager ID
 * @returns {Array} Array of course objects
 */
export function getManagerTraining(managerId) {
  return managerTraining.get(managerId) || defaultTraining;
}

export { defaultTraining };
