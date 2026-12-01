/**
 * Lithium Toolbar
 *
 * Standardized toolbar component for managers.
 * Provides consistent toolbar styling with collapsible text support.
 */

import { processIcons } from './icons.js';
import { log, Subsystems, Status } from './log.js';
import { closeAllPopups } from './manager-popup-state.js';

// ===== LithiumToolbar Class =====

export class LithiumToolbar {
  constructor(options = {}) {
    this.container = options.container;
    this.onCollapseChange = options.onCollapseChange;
    this.collapsedText = false;
    this.buttons = new Map();
    this.resizeObserver = null;
    this.breakpoint = undefined;

    if (this.container) {
      this._init();
    }
  }

  _init() {
    if (!this.container.classList.contains('lithium-toolbar')) {
      this.container.classList.add('lithium-toolbar');
    }

    this.placeholder = this.container.querySelector('.lithium-toolbar-placeholder');

    if (!this.placeholder) {
      this.placeholder = document.createElement('div');
      this.placeholder.className = 'lithium-toolbar-placeholder';
      this.container.appendChild(this.placeholder);
    }

    this._setupResizeObserver();
  }

  _setupResizeObserver() {
    if (!window.ResizeObserver) return;

    this.resizeObserver = new ResizeObserver((entries) => {
      for (const entry of entries) {
        const width = entry.contentRect.width;
        this._updateCollapseState(width);
      }
    });

    this.resizeObserver.observe(this.container);
  }

  _calculateBreakpoint() {
    if (!this.container) return 200;

    const wasCollapsed = this.collapsedText;
    if (wasCollapsed) {
      this.container.classList.remove('collapsed-text');
    }

    let buttonsWidth = 0;
    const children = Array.from(this.container.children);

    for (const child of children) {
      if (child.classList.contains('lithium-toolbar-placeholder')) continue;
      const rect = child.getBoundingClientRect();
      buttonsWidth += rect.width;
    }

    const gap = parseFloat(getComputedStyle(this.container).gap) || 1;
    const numButtons = children.filter(c => !c.classList.contains('lithium-toolbar-placeholder')).length;
    const totalGapWidth = Math.max(0, numButtons - 1) * gap;

    if (wasCollapsed) {
      this.container.classList.add('collapsed-text');
    }

    return buttonsWidth + totalGapWidth + 100;
  }

  _updateCollapseState(containerWidth) {
    if (this.breakpoint === undefined) {
      this.breakpoint = this._calculateBreakpoint();
    }

    const shouldCollapse = containerWidth < this.breakpoint;

    if (shouldCollapse !== this.collapsedText) {
      this.collapsedText = shouldCollapse;

      if (shouldCollapse) {
        this.container.classList.add('collapsed-text');
      } else {
        this.container.classList.remove('collapsed-text');
      }

      if (this.onCollapseChange) {
        this.onCollapseChange(shouldCollapse);
      }
    }
  }

  addLeftButton(config) {
    const btn = this._createButton(config);
    this.container.insertBefore(btn, this.placeholder);
    return btn;
  }

  addRightButton(config) {
    const btn = this._createButton(config);
    if (this.placeholder.nextSibling) {
      this.container.insertBefore(btn, this.placeholder.nextSibling);
    } else {
      this.container.appendChild(btn);
    }
    return btn;
  }

  addTab(config) {
    const btn = document.createElement('button');
    btn.type = 'button';
    btn.className = 'lithium-toolbar-tab';
    if (config.active) btn.classList.add('active');
    if (config.collapsibleText) btn.dataset.collapsibleText = 'true';

    if (config.icon) {
      btn.innerHTML = `<fa ${config.icon}></fa>`;
    }
    if (config.label) {
      btn.innerHTML += `<span>${config.label}</span>`;
    }

    btn.addEventListener('click', (e) => {
      e.stopPropagation();
      config.onClick?.(btn);
    });

    this.container.insertBefore(btn, this.placeholder);
    processIcons(btn);
    return btn;
  }

  addStateButton(config) {
    const btn = document.createElement('button');
    btn.type = 'button';
    btn.className = 'lithium-toolbar-state-btn';
    if (config.active) btn.classList.add('active');
    if (config.isCss) btn.classList.add('css-state');
    btn.textContent = config.label;
    btn.dataset.state = config.state;

    btn.addEventListener('click', (e) => {
      e.stopPropagation();
      closeAllPopups();
      config.onClick?.(btn);
    });

    if (this.placeholder.nextSibling) {
      this.container.insertBefore(btn, this.placeholder.nextSibling);
    } else {
      this.container.appendChild(btn);
    }
    return btn;
  }

  addCollapseButton(config) {
    const btn = document.createElement('button');
    btn.type = 'button';
    btn.className = 'lithium-toolbar-btn lithium-collapse-btn';
    btn.dataset.collapseTarget = config.target;
    btn.innerHTML = `<fa fa-angles-left class="lithium-collapse-icon"></fa>`;
    if (config.title) btn.title = config.title;

    btn.addEventListener('click', (e) => {
      e.stopPropagation();
      config.onClick?.(btn);
    });

    this.container.insertBefore(btn, this.placeholder);
    processIcons(btn);
    return btn;
  }

  setTitle(title) {
    let titleEl = this.container.querySelector('.lithium-toolbar-title');
    if (!titleEl) {
      titleEl = document.createElement('span');
      titleEl.className = 'lithium-toolbar-title';
      this.container.insertBefore(titleEl, this.placeholder);
    }
    titleEl.textContent = title;
    return titleEl;
  }

  _createButton(config) {
    const btn = document.createElement('button');
    btn.type = 'button';
    btn.className = 'lithium-toolbar-btn';

    if (config.collapsibleText) {
      btn.dataset.collapsibleText = 'true';
    }

    if (config.active) btn.classList.add('active');
    if (config.primary) btn.classList.add('primary');

    let html = '';
    if (config.icon) {
      html += `<fa ${config.icon}></fa>`;
    }
    if (config.label) {
      html += `<span>${config.label}</span>`;
    }
    btn.innerHTML = html;

    if (config.title) btn.title = config.title;
    if (config.disabled) btn.disabled = true;

    if (config.onClick) {
      btn.addEventListener('click', (e) => {
        e.stopPropagation();
        config.onClick(btn);
      });
    }

    processIcons(btn);
    return btn;
  }

  setButtonActive(btn, active) {
    btn?.classList.toggle('active', active);
  }

  setButtonDisabled(btn, disabled) {
    if (btn) btn.disabled = disabled;
  }

  clear() {
    const children = Array.from(this.container.children);
    children.forEach(child => {
      if (!child.classList.contains('lithium-toolbar-placeholder')) {
        child.remove();
      }
    });
    this.buttons.clear();
  }

  isTextCollapsed() {
    return this.collapsedText;
  }

  setCollapsedText(collapsed) {
    this.collapsedText = collapsed;
    this.container.classList.toggle('collapsed-text', collapsed);
  }

  recalculateBreakpoint() {
    this.breakpoint = undefined;
    if (this.container) {
      const rect = this.container.getBoundingClientRect();
      this._updateCollapseState(rect.width);
    }
  }

  destroy() {
    if (this.resizeObserver) {
      this.resizeObserver.disconnect();
      this.resizeObserver = null;
    }
    this.buttons.clear();
  }
}

// ===== Factory Functions =====

export function createToolbar(container, options = {}) {
  return new LithiumToolbar({ ...options, container });
}

export function setupToolbar(container, options = {}) {
  const toolbar = new LithiumToolbar({ ...options, container });
  return toolbar;
}

// ===== Static Toolbar Functions =====

/**
 * Calculate the collapse breakpoint for a toolbar.
 * @param {HTMLElement} container - Toolbar container element
 * @returns {number} Breakpoint width in pixels
 */
function calculateToolbarBreakpoint(container) {
  const wasCollapsed = container.classList.contains('collapsed-text');
  if (wasCollapsed) {
    container.classList.remove('collapsed-text');
  }

  let buttonsWidth = 0;
  const children = Array.from(container.children);
  const gap = parseFloat(getComputedStyle(container).gap) || 1;
  let numButtons = 0;

  for (const child of children) {
    if (child.classList.contains('lithium-toolbar-placeholder')) continue;
    const rect = child.getBoundingClientRect();
    buttonsWidth += rect.width;
    numButtons++;
  }

  if (wasCollapsed) {
    container.classList.add('collapsed-text');
  }

  const totalGapWidth = (numButtons > 0 ? numButtons - 1 : 0) * gap;
  return Math.ceil(buttonsWidth + totalGapWidth + 100);
}

/**
 * Initialize all static toolbars on the page
 * @param {string} selector - CSS selector for toolbar containers (default: '.lithium-toolbar')
 */
export function initToolbars(selector = '.lithium-toolbar') {
  const toolbars = document.querySelectorAll(selector);
  toolbars.forEach((container) => {
    if (container.dataset.toolbarInitialized) return;
    container.dataset.toolbarInitialized = 'true';

    let placeholder = container.querySelector('.lithium-toolbar-placeholder');

    if (!placeholder) {
      placeholder = document.createElement('div');
      placeholder.className = 'lithium-toolbar-placeholder';
      container.appendChild(placeholder);
    }

    container.dataset.toolbarBreakpoint = calculateToolbarBreakpoint(container);

    if (window.ResizeObserver) {
      const resizeObserver = new ResizeObserver((entries) => {
        for (const entry of entries) {
          let breakpoint = parseFloat(container.dataset.toolbarBreakpoint) || 0;
          if (breakpoint <= 0) {
            breakpoint = calculateToolbarBreakpoint(container);
            container.dataset.toolbarBreakpoint = breakpoint;
          }
          const width = entry.contentRect.width;
          container.classList.toggle('collapsed-text', width < breakpoint);
        }
      });
      resizeObserver.observe(container);
    }
  });
}

/**
 * Recalculate the breakpoint for a specific static toolbar.
 * @param {HTMLElement|string} toolbar - Toolbar element or selector
 */
export function recalculateToolbarBreakpoint(toolbar) {
  const container = typeof toolbar === 'string'
    ? document.querySelector(toolbar)
    : toolbar;

  if (!container || !container.classList.contains('lithium-toolbar')) {
    log(Subsystems.MANAGER, Status.WARN, '[Toolbar] recalculateToolbarBreakpoint: Invalid toolbar element');
    return;
  }

  container.dataset.toolbarBreakpoint = '-1';

  const breakpoint = calculateToolbarBreakpoint(container);
  container.dataset.toolbarBreakpoint = breakpoint;
  const width = container.getBoundingClientRect().width;
  container.classList.toggle('collapsed-text', width < breakpoint);

  log(Subsystems.MANAGER, Status.DEBUG, `[Toolbar] Toolbar breakpoint recalculated: ${breakpoint}px`);
}
