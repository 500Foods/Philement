/**
 * Macro Expansion Utility
 *
 * Provides text expansion for {variable} placeholders using values
 * from the macros lookup (QueryRef 046).
 *
 * Usage:
 *   import { expandMacros } from './macro-expansion.js';
 *   const expanded = expandMacros('Welcome to {APP_NAME}!');
 */

import { getMacros } from '../shared/lookups.js';
import { log, Subsystems, Status } from './log.js';

/**
 * Expand {variable} placeholders in text with macro values
 *
 * @param {string} text - Text containing {VAR} placeholders
 * @param {Object} options - Expansion options
 * @param {Object} options.fallbacks - Additional fallback values not in macros lookup
 * @param {boolean} options.keepUnknown - Keep {VAR} if macro not found (default: true)
 * @param {string} options.unknownPlaceholder - Replace unknown vars with this (if keepUnknown is false)
 * @returns {string} Text with macros expanded
 */
export function expandMacros(text, options = {}) {
  if (!text || typeof text !== 'string') {
    return text;
  }

  const {
    fallbacks = {},
    keepUnknown = true,
    unknownPlaceholder = '',
    debug = false
  } = options;

  // Get macros from lookup cache
  const macros = getMacros() || {};
  const macroKeys = Object.keys(macros);

  // DEBUG: Log what we have
  if (debug || macroKeys.length > 0) {
    log(Subsystems.UTILS, Status.DEBUG, `[MacroExpansion] Expanding text with ${macroKeys.length} macros available: ${macroKeys.join(', ')}`);
  }

  // Combine macros with fallbacks (fallbacks take precedence)
  const allMacros = { ...macros, ...fallbacks };

  // Replace {VAR} patterns
  // Matches {VAR_NAME} where VAR_NAME can contain letters, numbers, underscores, hyphens, dots
  // Note: Must include dots to match macros like {ACZ.CLIENT}
  const result = text.replace(/\{([a-zA-Z_][a-zA-Z0-9_.-]*)\}/g, (match, varName) => {
    const value = allMacros[varName];

    if (value !== undefined) {
      if (debug) {
        log(Subsystems.UTILS, Status.DEBUG, `[MacroExpansion] Replaced {${varName}} with "${value}"`);
      }
      return String(value);
    }

    // Macro not found
    if (debug) {
      log(Subsystems.UTILS, Status.WARN, `[MacroExpansion] Macro not found: {${varName}}`);
    }
    if (keepUnknown) {
      return match; // Keep the original {VAR}
    }

    return unknownPlaceholder;
  });

  return result;
}

/**
 * Check if text contains any macro placeholders
 *
 * @param {string} text - Text to check
 * @returns {boolean} True if text contains {VAR} patterns
 */
export function hasMacros(text) {
  if (!text || typeof text !== 'string') {
    return false;
  }
  // Match {VAR} including dots for macros like {ACZ.CLIENT}
  return /\{[a-zA-Z_][a-zA-Z0-9_.-]*\}/.test(text);
}

/**
 * Extract all macro variable names from text
 *
 * @param {string} text - Text to parse
 * @returns {string[]} Array of unique variable names (without braces)
 */
export function extractMacroNames(text) {
  if (!text || typeof text !== 'string') {
    return [];
  }

  const names = new Set();
  // Match {VAR} including dots for macros like {ACZ.CLIENT}
  const matches = text.matchAll(/\{([a-zA-Z_][a-zA-Z0-9_.-]*)\}/g);

  for (const match of matches) {
    names.add(match[1]);
  }

  return Array.from(names);
}

/**
 * Expand macros in an object's string properties (deep)
 *
 * @param {Object} obj - Object to process
 * @param {Object} options - Expansion options (same as expandMacros)
 * @returns {Object} New object with macros expanded
 */
export function expandMacrosInObject(obj, options = {}) {
  if (!obj || typeof obj !== 'object') {
    return obj;
  }

  if (Array.isArray(obj)) {
    return obj.map(item => expandMacrosInObject(item, options));
  }

  const result = {};

  for (const [key, value] of Object.entries(obj)) {
    if (typeof value === 'string') {
      result[key] = expandMacros(value, options);
    } else if (typeof value === 'object' && value !== null) {
      result[key] = expandMacrosInObject(value, options);
    } else {
      result[key] = value;
    }
  }

  return result;
}

/**
 * Create a pre-bound expander with specific fallbacks
 *
 * @param {Object} fallbacks - Default values for specific macros
 * @returns {Function} Bound expandMacros function
 */
export function createMacroExpander(fallbacks = {}) {
  return (text, options = {}) => {
    return expandMacros(text, {
      ...options,
      fallbacks: { ...fallbacks, ...options.fallbacks }
    });
  };
}

/**
 * Debug helper - log which macros are missing
 *
 * @param {string} text - Text to check
 * @param {string} context - Context identifier for logging
 */
export function logMissingMacros(text, context = 'unknown') {
  if (!text || typeof text !== 'string') {
    return;
  }

  const macros = getMacros() || {};
  const names = extractMacroNames(text);
  const missing = names.filter(name => macros[name] === undefined);

  if (missing.length > 0) {
    log(Subsystems.UTILS, Status.WARN, `[MacroExpansion] Missing macros in ${context}: ${missing.join(', ')}`);
  }
}
