import { Tooltip } from './tooltip.js';

const tooltipRegistry = new Map();
const activeTooltips = new Set();

let observer = null;
let pendingNodes = [];
let flushScheduled = false;

/** Called by Tooltip instances when they show/hide */
export function _trackShow(tooltip) { activeTooltips.add(tooltip); }
export function _trackHide(tooltip) { activeTooltips.delete(tooltip); }

/**
 * Shortcut ID → key combo registry (populated by manager-ui via registerShortcut)
 * Avoids circular dependency between tooltip-api and manager-ui.
 */
const shortcutKeyMap = new Map();

export function _registerShortcutKey(id, key) {
  shortcutKeyMap.set(id, key);
}

export function _unregisterShortcutKey(id) {
  shortcutKeyMap.delete(id);
}

/**
 * Attach a tooltip to an element. Returns the Tooltip instance for manual control.
 * Destroys any existing tooltip on the element.
 */
export function tip(triggerEl, content, options = {}) {
  const existing = tooltipRegistry.get(triggerEl);
  if (existing) existing.destroy();

  const t = new Tooltip(triggerEl, content, options).init();
  tooltipRegistry.set(triggerEl, t);
  return t;
}

/**
 * Remove tooltip from element and clean up.
 */
export function untip(triggerEl) {
  const existing = tooltipRegistry.get(triggerEl);
  if (existing) {
    existing.destroy();
    tooltipRegistry.delete(triggerEl);
  }
}

/**
 * Get existing tooltip instance for an element.
 */
export function getTip(triggerEl) {
  return tooltipRegistry.get(triggerEl) || null;
}

/**
 * Initialize all elements with data-tooltip or title attributes.
 * data-tooltip takes precedence over title. When title is used, the
 * attribute is removed to prevent the native browser tooltip.
 * Reads options from data-tip-* attributes.
 * Starts a MutationObserver on first call to auto-initialize dynamically added elements.
 */
export function initTooltips(root = document) {
  if (root === document) _startObserver();

  root.querySelectorAll('[data-tooltip], [title]').forEach((el) => {
    _initElement(el);
  });
}

function _initElement(el) {
  if (!el.isConnected || tooltipRegistry.has(el)) return;

  // data-tooltip takes precedence over title
  let content = el.getAttribute('data-tooltip');
  if (!content) {
    content = el.getAttribute('title');
    if (!content) return;
    // Remove title to prevent native browser tooltip
    el.removeAttribute('title');
  }

  // If element has data-shortcut-id, append the key combo to the tooltip
  const shortcutId = el.getAttribute('data-shortcut-id');
  if (shortcutId) {
    const key = shortcutKeyMap.get(shortcutId);
    if (key) {
      content = `${content}<br><span class="li-tip-kbd">${key}</span>`;
      el.setAttribute('data-tooltip', content);
      el.dataset.tooltipOriginal = el.getAttribute('data-tooltip')?.replace(/<br><span class='li-tip-kbd'>.*<\/span>$/, '') || content;
    }
  }

  const options = {};
  const placement = el.getAttribute('data-tip-placement');
  const theme = el.getAttribute('data-tip-theme');
  const trigger = el.getAttribute('data-tip-trigger');
  const interactive = el.hasAttribute('data-tip-interactive');
  const maxWidth = el.getAttribute('data-tip-max-width');
  const tipWhen = el.getAttribute('data-tip-when');

  if (placement) options.placement = placement;
  if (theme) options.theme = theme;
  if (trigger) options.trigger = trigger;
  if (interactive) options.interactive = true;
  if (maxWidth) options.maxWidth = parseInt(maxWidth, 10);

  // Conditional tooltip — only show when condition is met
  if (tipWhen) {
    options.condition = _parseCondition(tipWhen);
  }

  tip(el, content, options);
}

function _parseCondition(expr) {
  // Supports: "collapsed" (sidebar collapsed), "not:collapsed" (sidebar not collapsed)
  if (expr === 'collapsed') {
    return () => document.querySelector('.main-sidebar.collapsed') !== null;
  }
  if (expr === 'not:collapsed') {
    return () => document.querySelector('.main-sidebar.collapsed') === null;
  }
  // Default: always show
  return null;
}

function _startObserver() {
  if (observer) return;

  // Hide tooltips on mousedown to prevent stale tooltips after clicks
  document.addEventListener('mousedown', () => {
    for (const t of activeTooltips) t.hide();
  }, { capture: true });

  observer = new MutationObserver((mutations) => {
    for (const mutation of mutations) {
      for (const node of mutation.removedNodes) {
        if (node.nodeType !== Node.ELEMENT_NODE) continue;
        _releaseTree(node);
      }
      for (const node of mutation.addedNodes) {
        if (node.nodeType !== Node.ELEMENT_NODE) continue;
        pendingNodes.push(node);
      }
    }
    if (pendingNodes.length > 0 && !flushScheduled) {
      flushScheduled = true;
      requestAnimationFrame(_flushPending);
    }
  });

  observer.observe(document.body, { childList: true, subtree: true });
}

function _releaseTree(node) {
  const drop = [];
  for (const el of tooltipRegistry.keys()) {
    if (el === node || node.contains(el)) drop.push(el);
  }
  for (const el of drop) untip(el);
}

function _flushPending() {
  flushScheduled = false;
  const nodes = pendingNodes;
  pendingNodes = [];

  for (const node of nodes) {
    if (node.matches?.('[data-tooltip], [title]')) {
      _initElement(node);
    }
    node.querySelectorAll?.('[data-tooltip], [title]').forEach(_initElement);
  }
}

function _stopObserver() {
  if (observer) {
    observer.disconnect();
    observer = null;
  }
  pendingNodes = [];
  flushScheduled = false;
}

/**
 * Batch update tooltip content for all elements matching selector.
 */
export function updateTooltipContent(selector, newContent) {
  document.querySelectorAll(selector).forEach((el) => {
    const t = tooltipRegistry.get(el);
    if (t) t.updateContent(newContent);
  });
}

/**
 * Destroy all tooltips and stop the MutationObserver.
 */
export function destroyAllTooltips() {
  _stopObserver();
  document.querySelectorAll('.li-tooltip').forEach((el) => el.remove());
  tooltipRegistry.clear();
}
