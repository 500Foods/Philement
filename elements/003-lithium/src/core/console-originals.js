/**
 * Console Originals - Shared reference to native console methods
 *
 * This module exports an object that console-capture.js populates with
 * the original console methods before overriding them. Other modules
 * (especially log.js) can import and use these to avoid infinite recursion
 * when console methods are wrapped.
 *
 * In test environments where console-capture.js is not loaded, these
 * remain null and modules should fall back to console.X directly.
 */

export const originalConsole = {
  log: null,
  error: null,
  warn: null,
  info: null,
  debug: null,
};
