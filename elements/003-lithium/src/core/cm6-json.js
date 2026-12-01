/**
 * JSON key-order helpers shared by the collection editors.
 * @module core/cm6-json
 */

/**
 * Recursively sort the keys of JSON objects while preserving array order.
 * @param {*} data
 * @returns {*}
 */
export function sortJsonKeys(data) {
  if (data === null) return null;

  if (Array.isArray(data)) {
    return data.map((item) => sortJsonKeys(item));
  }

  if (typeof data === 'object' && data !== null) {
    const sorted = {};
    Object.keys(data)
      .sort((a, b) => a.localeCompare(b))
      .forEach((key) => {
        sorted[key] = sortJsonKeys(data[key]);
      });
    return sorted;
  }

  return data;
}

/**
 * Format JSON with sorted keys.
 * @param {*} data
 * @param {number} [space=2]
 * @returns {string}
 */
export function formatSortedJson(data, space = 2) {
  const sorted = sortJsonKeys(data);
  return JSON.stringify(sorted, null, space);
}

/**
 * Parse JSON and return it with sorted keys.
 * @param {string} jsonString
 * @param {number} [space=2]
 * @returns {string|null}
 */
export function parseAndSortJson(jsonString, space = 2) {
  try {
    const parsed = JSON.parse(jsonString);
    return formatSortedJson(parsed, space);
  } catch (e) {
    console.error('[codemirror-setup] Failed to parse JSON:', e);
    return null;
  }
}

/**
 * Compare two JSON strings, ignoring key order.
 * A value that does not parse falls back to string equality.
 * @param {string} jsonA
 * @param {string} jsonB
 * @returns {boolean}
 */
export function compareJsonIgnoringKeyOrder(jsonA, jsonB) {
  const sortedA = parseAndSortJson(jsonA, 0);
  const sortedB = parseAndSortJson(jsonB, 0);

  if (sortedA === null || sortedB === null) {
    return jsonA === jsonB;
  }

  return sortedA === sortedB;
}
