/**
 * Fullscreen Manager
 */

import { processIcons } from './icons.js';
import { log, Subsystems, Status } from './log.js';

// ===== Fullscreen =====

/**
 * Check if fullscreen is active
 * @returns {boolean}
 */
export function isFullscreen() {
  return !!(document.fullscreenElement ||
    document.webkitFullscreenElement ||
    document.mozFullScreenElement ||
    document.msFullscreenElement);
}

/**
 * Toggle fullscreen mode
 * @param {HTMLElement} element - Element to fullscreen (defaults to document.documentElement)
 */
export async function toggleFullscreen(element = document.documentElement) {
  try {
    if (isFullscreen()) {
      if (document.exitFullscreen) {
        await document.exitFullscreen();
      } else if (document.webkitExitFullscreen) {
        await document.webkitExitFullscreen();
      } else if (document.mozCancelFullScreen) {
        await document.mozCancelFullScreen();
      } else if (document.msExitFullscreen) {
        await document.msExitFullscreen();
      }
    } else {
      if (element.requestFullscreen) {
        await element.requestFullscreen();
      } else if (element.webkitRequestFullscreen) {
        await element.webkitRequestFullscreen();
      } else if (element.mozRequestFullScreen) {
        await element.mozRequestFullScreen();
      } else if (element.msRequestFullscreen) {
        await element.msRequestFullscreen();
      }
    }
  } catch (error) {
    log(Subsystems.MANAGER, Status.ERROR, `[Fullscreen] Error: ${error.message}`);
  }
}

/**
 * Update fullscreen button icon
 * @param {HTMLButtonElement} btn - The fullscreen button
 */
export function updateFullscreenIcon(btn) {
  const icon = isFullscreen() ? 'fa-minimize' : 'fa-maximize';
  btn.innerHTML = `<fa ${icon}></fa>`;
  processIcons(btn);
}
