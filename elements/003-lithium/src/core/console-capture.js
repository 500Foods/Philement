/**
 * Console Capture - Intercept console methods and global errors
 *
 * Captures all console output (log, error, warn, info, debug) and unhandled
 * errors/rejections into the Lithium session log for comprehensive debugging.
 *
 * This module should be imported as early as possible (first import in app.js)
 * to capture as much console activity as possible.
 */

import { log, Subsystems, Status } from './log.js';
import { originalConsole } from './console-originals.js';

// Save original console methods to shared reference BEFORE overriding
originalConsole.log = console.log;
originalConsole.error = console.error;
originalConsole.warn = console.warn;
originalConsole.info = console.info;
originalConsole.debug = console.debug;

// Map console method to status level
const _methodStatusMap = {
  log: Status.INFO,
  info: Status.INFO,
  debug: Status.DEBUG,
  warn: Status.WARN,
  error: Status.ERROR,
};

// Format arguments into a readable string
function _formatArgs(args) {
  return Array.from(args).map(arg => {
    if (arg instanceof Error) {
      return arg.stack || arg.message;
    }
    if (typeof arg === 'object' && arg !== null) {
      try {
        return JSON.stringify(arg);
      } catch (_e) {
        return String(arg);
      }
    }
    return String(arg);
  }).join(' ');
}

// Create handler that logs to session and calls original
function _createHandler(method) {
  return function (...args) {
    // Call original console method first to preserve normal output
    if (originalConsole[method]) {
      originalConsole[method].apply(console, args);
    }

    // Log to session logger
    try {
      const message = _formatArgs(args);
      const status = _methodStatusMap[method] || Status.INFO;
      log(Subsystems.CONSOLE, status, `[${method.toUpperCase()}] ${message}`, 0);
    } catch (_e) {
      // Never throw from console override
    }
  };
}

// Override console methods
console.log = _createHandler('log');
console.error = _createHandler('error');
console.warn = _createHandler('warn');
console.info = _createHandler('info');
console.debug = _createHandler('debug');

// Global uncaught error handler
window.onerror = function (message, source, lineno, colno, error) {
  try {
    let logMessage = `Uncaught Error: ${message}`;
    if (source) {
      logMessage += ` at ${source}:${lineno}:${colno}`;
    }
    if (error && error.stack) {
      logMessage += `\nStack: ${error.stack}`;
    }
    log(Subsystems.CONSOLE, Status.ERROR, logMessage, 0);
  } catch (_e) {
    // Ignore errors in error handler
  }
  // Return false to allow default browser error handling as well
  return false;
};

// Global unhandled promise rejection handler
window.addEventListener('unhandledrejection', function (event) {
  try {
    const reason = event.reason;
    let logMessage = 'Unhandled Promise Rejection: ';
    if (reason instanceof Error) {
      logMessage += reason.message;
      if (reason.stack) {
        logMessage += `\nStack: ${reason.stack}`;
      }
    } else {
      logMessage += String(reason);
    }
    log(Subsystems.CONSOLE, Status.ERROR, logMessage, 0);
  } catch (_e) {
    // Ignore errors in rejection handler
  }
  // Do not prevent default - let it still appear in console
});

log(Subsystems.CONSOLE, Status.INFO, 'Console capture initialized - all console output will be logged to session', 0);
