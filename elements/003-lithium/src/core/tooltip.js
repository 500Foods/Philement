import { computePosition, flip, shift, offset, arrow, autoUpdate } from '@floating-ui/dom';
import { _trackShow, _trackHide } from './tooltip-api.js';

/* Track keyboard navigation — focus only triggers tooltips after Tab/arrow key */
let isKeyboardNav = false;
document.addEventListener('keydown', (e) => {
  if (e.key === 'Tab' || e.key.startsWith('Arrow')) isKeyboardNav = true;
});
document.addEventListener('mousedown', () => { isKeyboardNav = false; });

/**
 * Get or create the tooltip container element
 * @returns {HTMLElement} The tooltip container
 */
function getTooltipContainer() {
  let container = document.getElementById('tooltip-container');
  if (!container) {
    container = document.createElement('div');
    container.id = 'tooltip-container';
    container.className = 'tooltip-container';
    document.body.appendChild(container);
  }
  return container;
}

/** Shift padding. A result inside this corner has no anchor. */
export const TOOLTIP_ORIGIN_LIMIT = 8;

const TOOLTIP_DEFAULTS = {
  placement: 'top',
  offsetDistance: 8,
  arrow: true,
  theme: 'default',
  trigger: 'hover',
  delay: { show: 1500, hide: 100 },
  maxDuration: 5000,
  maxWidth: 320,
  interactive: false,
};

/**
 * A tooltip this close to both window edges is sitting on the origin.
 * @param {number} x
 * @param {number} y
 * @returns {boolean}
 */
export function tooltipPositionUsable(x, y) {
  return Number.isFinite(x)
    && Number.isFinite(y)
    && (x > TOOLTIP_ORIGIN_LIMIT || y > TOOLTIP_ORIGIN_LIMIT);
}

/**
 * @param {Element} trigger
 * @returns {boolean}
 */
function anchorHasBox(trigger) {
  const rect = trigger.getBoundingClientRect();
  return rect.width > 0 && rect.height > 0;
}

export class Tooltip {
  constructor(triggerEl, content, options = {}) {
    this.trigger = triggerEl;
    this.content = content;
    this.options = { ...TOOLTIP_DEFAULTS, ...options };
    this.tooltipEl = null;
    this.arrowEl = null;
    this.cleanup = null;
    this.showTimeout = null;
    this.hideTimeout = null;
    this.isVisible = false;
    this._onDocKeydown = this._onDocKeydown.bind(this);
  }

  init() {
    this._createElement();
    this._bindTriggerEvents();
    return this;
  }

  _createElement() {
    this.tooltipEl = document.createElement('div');
    this.tooltipEl.className = `li-tooltip li-tooltip--${this.options.theme}`;
    this.tooltipEl.setAttribute('role', 'tooltip');
    this.tooltipEl.setAttribute('aria-hidden', 'true');
    this.tooltipEl.style.maxWidth = `${this.options.maxWidth}px`;

    const contentEl = document.createElement('div');
    contentEl.className = 'li-tooltip__content';
    contentEl.innerHTML = this.content;
    this.tooltipEl.appendChild(contentEl);

    if (this.options.arrow) {
      this.arrowEl = document.createElement('div');
      this.arrowEl.className = 'li-tooltip__arrow';
      this.tooltipEl.appendChild(this.arrowEl);
    }

    getTooltipContainer().appendChild(this.tooltipEl);

    if (this.options.interactive) {
      this.tooltipEl.addEventListener('mouseenter', () => {
        clearTimeout(this.hideTimeout);
      });
      this.tooltipEl.addEventListener('mouseleave', () => {
        this._scheduleHide();
      });
    }
  }

  _bindTriggerEvents() {
    if (this.options.trigger === 'hover') {
      this.trigger.addEventListener('mouseenter', () => this._scheduleShow());
      this.trigger.addEventListener('mouseleave', () => this._scheduleHide());
      this.trigger.addEventListener('focus', () => {
        if (isKeyboardNav) this._scheduleShow();
      });
      this.trigger.addEventListener('blur', () => this._scheduleHide());
    } else if (this.options.trigger === 'click') {
      this.trigger.addEventListener('click', (e) => {
        e.stopPropagation();
        this.toggle();
      });
      this._clickOutsideHandler = (e) => {
        if (this.tooltipEl && !this.tooltipEl.contains(e.target) && !this.trigger.contains(e.target)) {
          this.hide();
        }
      };
      document.addEventListener('click', this._clickOutsideHandler);
    }
  }

  _scheduleShow() {
    clearTimeout(this.hideTimeout);
    this.showTimeout = setTimeout(() => this.show(), this.options.delay.show);
  }

  _scheduleHide() {
    clearTimeout(this.showTimeout);
    this.hideTimeout = setTimeout(() => this.hide(), this.options.delay.hide);
  }

  show() {
    if (this.isVisible) return;
    // Check conditional — don't show if condition fails
    if (this.options.condition && !this.options.condition()) return;
    if (!this.trigger?.isConnected || !anchorHasBox(this.trigger)) return;
    this.isVisible = true;
    document.addEventListener('keydown', this._onDocKeydown);
    _trackShow(this);

    if (this.options.maxDuration > 0) {
      this.maxDurationTimeout = setTimeout(() => this.hide(), this.options.maxDuration);
    }

    this.cleanup = autoUpdate(this.trigger, this.tooltipEl, () => {
      this._updatePosition();
    });
    this._updatePosition();
  }

  hide() {
    if (!this.isVisible) return;
    this.isVisible = false;
    this.tooltipEl.setAttribute('aria-hidden', 'true');
    this.tooltipEl.classList.remove('li-tooltip--visible');
    document.removeEventListener('keydown', this._onDocKeydown);
    _trackHide(this);

    clearTimeout(this.maxDurationTimeout);
    this.maxDurationTimeout = null;

    if (this.cleanup) {
      this.cleanup();
      this.cleanup = null;
    }
  }

  toggle() {
    this.isVisible ? this.hide() : this.show();
  }

  async _updatePosition() {
    if (!this.isVisible || !this.tooltipEl) return;
    if (!this.trigger?.isConnected || !anchorHasBox(this.trigger)) {
      this.hide();
      return;
    }

    const middleware = [
      offset(this.options.offsetDistance),
      flip({ fallbackAxisSideAssignment: 'start' }),
      shift({ padding: TOOLTIP_ORIGIN_LIMIT }),
    ];

    if (this.options.arrow && this.arrowEl) {
      middleware.push(arrow({ element: this.arrowEl, padding: 4 }));
    }

    const { x, y, placement, middlewareData } = await computePosition(
      this.trigger,
      this.tooltipEl,
      {
        placement: this.options.placement,
        strategy: 'fixed',
        middleware,
      }
    );

    if (!this.isVisible || !this.tooltipEl) return;
    if (!this.trigger?.isConnected || !anchorHasBox(this.trigger) || !tooltipPositionUsable(x, y)) {
      this.hide();
      return;
    }

    Object.assign(this.tooltipEl.style, {
      left: `${x}px`,
      top: `${y}px`,
    });
    this.tooltipEl.setAttribute('aria-hidden', 'false');
    this.tooltipEl.classList.add('li-tooltip--visible');

    this.tooltipEl.setAttribute('data-placement', placement.split('-')[0]);

    if (this.options.arrow && this.arrowEl && middlewareData.arrow) {
      const { x: arrowX, y: arrowY } = middlewareData.arrow;
      const side = placement.split('-')[0];
      const staticSide = { top: 'bottom', right: 'left', bottom: 'top', left: 'right' }[side];

      Object.assign(this.arrowEl.style, {
        left: arrowX != null ? `${arrowX}px` : '',
        top: arrowY != null ? `${arrowY}px` : '',
        right: '',
        bottom: '',
        [staticSide]: '-6px',
      });
    }
  }

  _onDocKeydown(e) {
    if (e.key === 'Escape') {
      this.hide();
    }
  }

  updateContent(newContent) {
    this.content = newContent;
    const contentEl = this.tooltipEl?.querySelector('.li-tooltip__content');
    if (contentEl) contentEl.innerHTML = newContent;
  }

  destroy() {
    this.hide();
    clearTimeout(this.showTimeout);
    clearTimeout(this.hideTimeout);
    clearTimeout(this.maxDurationTimeout);
    if (this._clickOutsideHandler) {
      document.removeEventListener('click', this._clickOutsideHandler);
    }
    this.tooltipEl?.remove();
    this.tooltipEl = null;
    this.arrowEl = null;
  }
}
