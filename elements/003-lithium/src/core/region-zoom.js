/**
 * Regional zoom.
 *
 * The toolbar Zoom in zoom-control.js scales the whole layout. Each region
 * here multiplies on top of that scale. Ctrl+wheel over a region steps that
 * region by five percent.
 *
 * The values live in localStorage under lithium_zoom_regions. They stay in
 * this browser for the current sign-in. They are not written through
 * lithiumSettings, because that blob is copied to the account (QueryRefs
 * 73, 74, and 75) and would follow the user to another machine. A new
 * login starts every configured level at 100%. A reload while that
 * sign-in is still valid keeps the levels. Public and global logout
 * clear all localStorage, which clears this key along with the toolbar zoom.
 */

export const REGION_ZOOM_STORAGE_KEY = 'lithium_zoom_regions';

export const REGION_ZOOM_MIN = 0.05;
export const REGION_ZOOM_MAX = 5;
export const REGION_ZOOM_STEP = 0.05;

/** One mouse notch. Smaller trackpad deltas add up until they reach this. */
export const WHEEL_NOTCH_PX = 100;

/**
 * Regions in list order. A group prints a heading in Zoom Levels when
 * the name changes, so each module's levels stay together. exact keeps
 * hundredths, which is how Fit and the PDF viewer already report a scale.
 * The other levels snap to five percent.
 */
export const REGION_LEVELS = [
  { key: 'menu', label: 'Main Menu', group: 'Application', variable: '--li-zoom-menu' },
  { key: 'mainToolbars', label: 'Main Toolbars', group: 'Application', variable: '--li-zoom-main-toolbars' },
  { key: 'secondaryToolbars', label: 'Secondary toolbars', group: 'Application', variable: '--li-zoom-secondary-toolbars' },
  { key: 'tableContent', label: 'Table Content', group: 'Application', variable: '--li-zoom-table-content' },
  { key: 'tableNavigators', label: 'Table Navigators', group: 'Application', variable: '--li-zoom-table-navigators' },
  {
    key: 'reportEditor',
    label: 'Main editor',
    group: 'Reporting',
    variable: '--li-zoom-report-editor',
    exact: true,
    min: 0.1,
    max: 4,
  },
  {
    key: 'reportHtml',
    label: 'HTML Preview',
    group: 'Reporting',
    variable: '--li-zoom-report-html',
  },
  {
    key: 'reportPdf',
    label: 'PDF preview',
    group: 'Reporting',
    variable: '--li-zoom-report-pdf',
    exact: true,
    min: 0.1,
    max: 8,
  },
];

/** Profile navigator row. Index -18. The lookup packet is acuranzo_1519.lua. */
export const ZOOM_LEVELS_PAGE = {
  section: 'User Interface',
  icon: '<fa fa-magnifying-glass-plus></fa>',
  label: 'Zoom Levels',
  index: -18,
  search: 'zoom menu toolbar table navigator report editor preview pdf html',
};

const HITS = [
  { selector: '#reports-page-html', key: 'reportHtml' },
  { selector: '.lithium-nav-popup', key: 'tableNavigators' },
  { selector: '.lithium-navigator-container', key: 'tableNavigators' },
  { selector: '.tabulator', key: 'tableContent' },
  { selector: '.lithium-toolbar', key: 'secondaryToolbars' },
  { selector: '.manager-slot-header', key: 'mainToolbars' },
  { selector: '#sidebar-menu', key: 'menu' },
];

/**
 * The editor stage and the PDF stack zoom through their own toolbar
 * and wheel, and those controls write the same levels. The photo
 * editor keeps its own wheel.
 */
const SKIP = ['#reports-stage', '#reports-pdf-stack', '#photo-editor'];

/**
 * 100% on every region. Scroll up zooms in.
 * @returns {{ menu: number, mainToolbars: number, secondaryToolbars: number, tableContent: number, tableNavigators: number, wheel: string }}
 */
export function defaultRegionZoom() {
  const state = { wheel: 'away' };
  for (const level of REGION_LEVELS) state[level.key] = 1;
  return state;
}

/**
 * Snap a scale onto the five-percent grid, inside 5%–500%.
 * A missing or non-numeric value is 100%.
 * @param {unknown} value
 * @returns {number}
 */
export function snapRegionZoom(value) {
  const number = Number(value);
  if (!Number.isFinite(number)) return 1;
  const clamped = Math.min(REGION_ZOOM_MAX, Math.max(REGION_ZOOM_MIN, number));
  const steps = Math.round((clamped - REGION_ZOOM_MIN) / REGION_ZOOM_STEP);
  return Math.round((REGION_ZOOM_MIN + steps * REGION_ZOOM_STEP) * 1000) / 1000;
}

/**
 * Slider limits for one row. A level can narrow them.
 * @param {{ min?: number, max?: number, step?: number }} level
 * @returns {{ min: number, max: number, step: number }}
 */
export function regionLevelBounds(level) {
  return {
    min: level?.min ?? REGION_ZOOM_MIN,
    max: level?.max ?? REGION_ZOOM_MAX,
    step: level?.step ?? REGION_ZOOM_STEP,
  };
}

/**
 * Value stored for one level. exact keeps hundredths and does not
 * pull a fit ratio onto the five-percent grid.
 * @param {{ key?: string, exact?: boolean }} level
 * @param {unknown} value
 * @returns {number}
 */
export function storedRegionLevel(level, value) {
  if (level?.exact) {
    const number = Number(value);
    if (!Number.isFinite(number) || !(number > 0)) return 1;
    return Math.round(number * 100) / 100;
  }
  return snapRegionZoom(value);
}

/**
 * Headings and rows in list order. A blank group prints no heading.
 * @param {typeof REGION_LEVELS} [levels]
 * @returns {Array<{ type: 'group', label: string }|{ type: 'level', level: object }>}
 */
export function zoomLevelBlocks(levels = REGION_LEVELS) {
  const blocks = [];
  let group = '';
  for (const level of levels) {
    const name = level.group || '';
    if (name !== group) {
      group = name;
      if (name) blocks.push({ type: 'group', label: name });
    }
    blocks.push({ type: 'level', level });
  }
  return blocks;
}

/**
 * Percent label. 1 is "100%". The number is already stored.
 * @param {number} scale
 * @returns {string}
 */
export function regionZoomLabel(scale) {
  const number = Number(scale);
  if (!Number.isFinite(number)) return '100%';
  return `${Math.round(number * 100)}%`;
}

/**
 * Read the browser store. Unknown keys are dropped. A bad blob is 100%.
 * @param {Storage} [storage]
 * @returns {ReturnType<typeof defaultRegionZoom>}
 */
export function readRegionZoom(storage) {
  const store = storage || globalThis.localStorage;
  const state = defaultRegionZoom();
  let raw;
  try {
    raw = store.getItem(REGION_ZOOM_STORAGE_KEY);
  } catch (_error) {
    return state;
  }
  if (!raw) return state;
  let parsed;
  try {
    parsed = JSON.parse(raw);
  } catch (_error) {
    return state;
  }
  if (!parsed || typeof parsed !== 'object') return state;
  for (const level of REGION_LEVELS) {
    if (Object.prototype.hasOwnProperty.call(parsed, level.key)) {
      state[level.key] = storedRegionLevel(level, parsed[level.key]);
    }
  }
  state.wheel = parsed.wheel === 'toward' ? 'toward' : 'away';
  return state;
}

/**
 * Write the browser store. The object is snapped before it is stored.
 * @param {object} state
 * @param {Storage} [storage]
 * @returns {ReturnType<typeof defaultRegionZoom>}
 */
export function writeRegionZoom(state, storage) {
  const store = storage || globalThis.localStorage;
  const clean = defaultRegionZoom();
  for (const level of REGION_LEVELS) clean[level.key] = storedRegionLevel(level, state?.[level.key]);
  clean.wheel = state?.wheel === 'toward' ? 'toward' : 'away';
  store.setItem(REGION_ZOOM_STORAGE_KEY, JSON.stringify(clean));
  return clean;
}

/**
 * Paint the scales as custom properties. Stylesheets apply zoom.
 * @param {object} state
 * @param {HTMLElement} [root]
 */
export function applyRegionZoom(state, root) {
  const node = root || (typeof document !== 'undefined' ? document.documentElement : null);
  if (!node?.style?.setProperty) return;
  for (const level of REGION_LEVELS) {
    node.style.setProperty(level.variable, String(storedRegionLevel(level, state?.[level.key])));
  }
}

/**
 * Add the Zoom Levels row when the profile lookup does not list it yet.
 * A lookup that already has index -18 is left alone.
 * @param {object[]} rows
 * @returns {object[]}
 */
export function ensureZoomLevelsSection(rows) {
  if (!Array.isArray(rows)) return [];
  if (rows.some((row) => Number(row?.index) === ZOOM_LEVELS_PAGE.index)) return rows;
  return [...rows, {
    key_idx: rows.length + 1,
    ...ZOOM_LEVELS_PAGE,
    status_a1: 1,
  }];
}

function elementOf(target) {
  if (!target) return null;
  if (target.nodeType === 1) return target;
  return target.parentElement || null;
}

/**
 * Region under the pointer. The innermost match wins.
 * The editor stage, the PDF stack, and the photo editor return ''.
 * @param {EventTarget|null} target
 * @returns {string}
 */
export function regionKeyAt(target) {
  const element = elementOf(target);
  if (!element?.closest) return '';
  for (const selector of SKIP) {
    if (element.closest(selector)) return '';
  }
  let best = '';
  let bestDepth = Infinity;
  for (const hit of HITS) {
    const node = element.closest(hit.selector);
    if (!node) continue;
    let depth = 0;
    let cursor = element;
    while (cursor && cursor !== node) {
      cursor = cursor.parentElement;
      depth += 1;
    }
    if (depth < bestDepth) {
      bestDepth = depth;
      best = hit.key;
    }
  }
  return best;
}

/**
 * How many five-percent steps one wheel event is.
 * A line or a page mode is one step from its sign. Pixel deltas under one
 * notch accumulate, so a trackpad flick is not one step per event.
 * @param {number} deltaY
 * @param {number} [deltaMode]
 * @param {number} [remainder]
 * @returns {{ steps: number, remainder: number }}
 */
export function wheelNotchSteps(deltaY, deltaMode = 0, remainder = 0) {
  const delta = Number(deltaY);
  let rest = Number(remainder) || 0;
  if (!Number.isFinite(delta) || delta === 0) return { steps: 0, remainder: rest };
  if (deltaMode) return { steps: delta > 0 ? 1 : -1, remainder: 0 };
  if (Math.abs(delta) >= WHEEL_NOTCH_PX) return { steps: delta > 0 ? 1 : -1, remainder: 0 };
  rest += delta;
  if (Math.abs(rest) < WHEEL_NOTCH_PX) return { steps: 0, remainder: rest };
  const steps = rest > 0 ? 1 : -1;
  return { steps, remainder: rest - steps * WHEEL_NOTCH_PX };
}

/**
 * Apply one Ctrl+wheel event to a zoom state.
 * deltaY > 0 rolls toward the user. "away" zooms in when deltaY is negative.
 * @param {{ ctrlKey?: boolean, deltaY?: number, deltaMode?: number, target?: EventTarget }|null} event
 * @param {object} state
 * @param {number} [wheelRemainder]
 * @returns {{ state: object, remainder: number, handled: boolean, changed: boolean, key: string }}
 */
export function consumeWheel(event, state, wheelRemainder = 0) {
  const base = state || defaultRegionZoom();
  const idle = { state: base, remainder: wheelRemainder, handled: false, changed: false, key: '' };
  if (!event?.ctrlKey) return idle;
  const key = regionKeyAt(event.target);
  if (!key) return idle;
  const notch = wheelNotchSteps(event.deltaY, event.deltaMode, wheelRemainder);
  if (!notch.steps) {
    return { state: base, remainder: notch.remainder, handled: true, changed: false, key };
  }
  const direction = base.wheel === 'toward' ? 1 : -1;
  const nextValue = snapRegionZoom(base[key] + direction * notch.steps * REGION_ZOOM_STEP);
  return {
    state: { ...base, [key]: nextValue },
    remainder: notch.remainder,
    handled: true,
    changed: nextValue !== base[key],
    key,
  };
}

let current = defaultRegionZoom();
let remainder = 0;
let listening = false;
const listeners = new Set();

function publish() {
  const snapshot = getRegionZoom();
  listeners.forEach((listener) => {
    try {
      listener(snapshot);
    } catch (_error) {
      // A profile page can fail without stopping the wheel.
    }
  });
}

/**
 * The scales currently in memory.
 * @returns {ReturnType<typeof defaultRegionZoom>}
 */
export function getRegionZoom() {
  return { ...current };
}

/**
 * Hear about slider and wheel changes. The callback receives a snapshot.
 * @param {(state: object) => void} listener
 * @returns {() => void}
 */
export function subscribeRegionZoom(listener) {
  listeners.add(listener);
  return () => listeners.delete(listener);
}

/**
 * Replace the in-memory scales, write this browser, and paint.
 * @param {object} state
 * @param {Storage} [storage]
 * @returns {ReturnType<typeof defaultRegionZoom>}
 */
export function commitRegionZoom(state, storage) {
  current = writeRegionZoom(state, storage);
  applyRegionZoom(current);
  publish();
  return getRegionZoom();
}

/**
 * Set one region. An unknown key is ignored.
 * @param {string} key
 * @param {unknown} value
 * @param {Storage} [storage]
 * @returns {ReturnType<typeof defaultRegionZoom>}
 */
export function setRegionLevel(key, value, storage) {
  if (!REGION_LEVELS.some((level) => level.key === key)) return getRegionZoom();
  return commitRegionZoom({ ...current, [key]: value }, storage);
}

/**
 * Wheel direction. Anything other than "toward" is "away".
 * @param {string} wheel
 * @param {Storage} [storage]
 * @returns {ReturnType<typeof defaultRegionZoom>}
 */
export function setRegionWheel(wheel, storage) {
  return commitRegionZoom({ ...current, wheel }, storage);
}

/**
 * Start of a sign-in. Every configured level returns to 100%.
 * The wheel direction is left as this browser last had it.
 * @param {Storage} [storage]
 * @returns {ReturnType<typeof defaultRegionZoom>}
 */
export function beginRegionZoomSession(storage) {
  const next = defaultRegionZoom();
  next.wheel = readRegionZoom(storage).wheel;
  return commitRegionZoom(next, storage);
}

function onRegionWheel(event) {
  const result = consumeWheel(event, current, remainder);
  if (!result.handled) return;
  event.preventDefault();
  remainder = result.remainder;
  if (result.changed) commitRegionZoom(result.state);
}

/**
 * Load this browser's scales and listen for Ctrl+wheel.
 * A second call reloads the store and does not add another listener.
 * @param {Storage} [storage]
 * @returns {ReturnType<typeof defaultRegionZoom>}
 */
export function initRegionZoom(storage) {
  current = readRegionZoom(storage);
  remainder = 0;
  applyRegionZoom(current);
  if (!listening && typeof document !== 'undefined') {
    document.addEventListener('wheel', onRegionWheel, { passive: false, capture: true });
    listening = true;
  }
  return getRegionZoom();
}

/**
 * Drop the in-memory scales. Tests use this between cases.
 * The document listener stays if initRegionZoom already bound it.
 */
export function resetRegionZoomForTests() {
  current = defaultRegionZoom();
  remainder = 0;
}
