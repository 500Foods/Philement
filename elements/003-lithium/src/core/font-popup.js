 /**
 * Font Popup

/**
 * Extract unique font families from all loaded stylesheets
 * @returns {Array<{name: string, value: string}>}
 */
export function extractFontsFromStylesheets() {
  const fontMap = new Map();

  fontMap.set('monospace', { name: 'Monospace', value: 'monospace' });
  fontMap.set('sans-serif', { name: 'Sans Serif', value: 'sans-serif' });
  fontMap.set('serif', { name: 'Serif', value: 'serif' });

  const FONT_FACE_RULE = 5;

  try {
    for (const sheet of document.styleSheets) {
      try {
        for (const rule of sheet.cssRules || []) {
          if (rule.type === FONT_FACE_RULE) {
            const family = rule.style.getPropertyValue('font-family');
            if (family) {
              const cleanName = family.replace(/['"]/g, '').trim();
              const key = cleanName.toLowerCase();
              if (!fontMap.has(key)) {
                fontMap.set(key, { name: cleanName, value: family.trim() });
              }
            }
          }
        }
      } catch {
        // Cross-origin stylesheets will throw, skip them
      }
    }
  } catch {
    // Fallback to defaults if something goes wrong
  }

  return Array.from(fontMap.values());
}

// ===== Font Popup Creation =====

/**
 * Create a reusable font settings popup.
 * @param {Object} options
 * @returns {{ popup: HTMLElement, toggle: Function, show: Function, hide: Function, getState: Function, setState: Function }}
 */
export function createFontPopup(options) {
  const {
    anchor,
    fontSize: initialFontSize = 14,
    fontFamily: initialFontFamily = 'var(--font-sans)',
    fontWeight: initialFontWeight = 'normal',
    onPreview,
    onSave,
    onCancel,
    onReset,
  } = options;

  let originalFontSize = initialFontSize;
  let originalFontFamily = initialFontFamily;
  let originalFontWeight = initialFontWeight;

  let fontSize = initialFontSize;
  let fontFamily = initialFontFamily;
  let fontWeight = initialFontWeight;

  const popup = document.createElement('div');
  popup.className = 'manager-font-popup';

  const fontSizeValue = parseInt(String(fontSize), 10) || 14;

  const fonts = [
    { name: 'Vanadium Sans', value: '"Vanadium Sans", sans-serif' },
    { name: 'Vanadium Mono', value: '"Vanadium Mono", monospace' },
    { name: 'Vanadium Sans Fancy', value: '"Vanadium Sans Fancy", cursive' },
    { name: 'Vanadium Mono Fancy', value: '"Vanadium Mono Fancy", monospace' },
    { name: 'Monospace', value: 'monospace' },
    { name: 'Serif', value: 'serif' },
    { name: 'Sans Serif', value: 'sans-serif' },
  ];
  const fontOptions = fonts.map(f =>
    `<option value="${f.value}" ${fontFamily === f.value ? 'selected' : ''}>${f.name}</option>`
  ).join('\n        ');

  popup.innerHTML = `
    <div class="manager-font-popup-row">
      <label class="manager-font-popup-label">Size</label>
      <input type="number" class="manager-font-popup-input" data-fp="size" value="${fontSizeValue}" min="8" max="32">
    </div>
    <div class="manager-font-popup-row">
      <label class="manager-font-popup-label">Family</label>
      <select class="manager-font-popup-select" data-fp="family">
        ${fontOptions}
      </select>
    </div>
    <div class="manager-font-popup-row">
      <label class="manager-font-popup-label">Style</label>
      <div class="manager-font-popup-styles">
        <button type="button" class="manager-font-popup-style-btn ${fontWeight === 'normal' ? 'active' : ''}" data-fp="style" data-style="normal">Normal</button>
        <button type="button" class="manager-font-popup-style-btn ${fontWeight === 'bold' ? 'active' : ''}" data-fp="style" data-style="bold">Bold</button>
      </div>
    </div>
    <div class="manager-font-popup-preview" data-fp="preview">
      <span class="manager-font-popup-preview-text">The quick brown fox jumps over the lazy dog.<br>0123456789 - !&#64;#$%^&amp;*()[]{};':" ,./&lt;&gt;?~\`|</span>
    </div>
    <div class="manager-font-popup-actions">
      <button type="button" class="manager-font-popup-action-btn manager-font-popup-save-btn" data-fp="save">Save</button>
      <button type="button" class="manager-font-popup-action-btn manager-font-popup-cancel-btn" data-fp="cancel">Cancel</button>
      <button type="button" class="manager-font-popup-action-btn manager-font-popup-reset-btn" data-fp="reset">Default</button>
    </div>
  `;

  const sizeInput = popup.querySelector('[data-fp="size"]');
  const familySelect = popup.querySelector('[data-fp="family"]');
  const styleBtns = popup.querySelectorAll('[data-fp="style"]');
  const preview = popup.querySelector('[data-fp="preview"]');
  const previewText = preview?.querySelector('.manager-font-popup-preview-text');

  const updatePreview = () => {
    if (previewText) {
      const size = parseInt(String(fontSize), 10) || 14;
      previewText.style.fontSize = `${size}px`;
      previewText.style.fontFamily = fontFamily;
      previewText.style.fontWeight = fontWeight;
    }
  };

  const emitPreview = () => {
    updatePreview();
    if (typeof onPreview === 'function') {
      onPreview({ fontSize, fontFamily, fontWeight });
    }
  };

  sizeInput.addEventListener('change', (e) => {
    fontSize = `${e.target.value}px`;
    emitPreview();
  });

  familySelect.addEventListener('change', (e) => {
    fontFamily = e.target.value;
    emitPreview();
  });

  styleBtns.forEach(btn => {
    btn.addEventListener('click', () => {
      styleBtns.forEach(b => b.classList.remove('active'));
      btn.classList.add('active');
      fontWeight = btn.dataset.style;
      emitPreview();
    });
  });

  const saveBtn = popup.querySelector('[data-fp="save"]');
  saveBtn?.addEventListener('click', () => {
    originalFontSize = fontSize;
    originalFontFamily = fontFamily;
    originalFontWeight = fontWeight;
    if (typeof onSave === 'function') {
      onSave({ fontSize, fontFamily, fontWeight });
    }
    hide();
  });

  const cancelBtn = popup.querySelector('[data-fp="cancel"]');
  cancelBtn?.addEventListener('click', () => {
    fontSize = originalFontSize;
    fontFamily = originalFontFamily;
    fontWeight = originalFontWeight;
    const num = parseInt(String(fontSize), 10);
    if (!isNaN(num)) sizeInput.value = num;
    familySelect.value = fontFamily;
    styleBtns.forEach(b => b.classList.toggle('active', b.dataset.style === fontWeight));
    updatePreview();
    if (typeof onCancel === 'function') {
      onCancel();
    }
    hide();
  });

  const resetBtn = popup.querySelector('[data-fp="reset"]');
  resetBtn?.addEventListener('click', () => {
    if (typeof onReset === 'function') {
      const result = onReset();
      if (result && result.fontSize !== undefined) {
        fontSize = result.fontSize;
        fontFamily = result.fontFamily;
        fontWeight = result.fontWeight;
        const num = parseInt(String(fontSize), 10);
        if (!isNaN(num)) sizeInput.value = num;
        familySelect.value = fontFamily;
        styleBtns.forEach(b => b.classList.toggle('active', b.dataset.style === fontWeight));
        updatePreview();
      }
    }
  });

  updatePreview();

  const positionPopup = () => {
    if (!anchor) return;
    const rect = anchor.getBoundingClientRect();
    popup.style.setProperty('position', 'fixed', 'important');
    popup.style.setProperty('top', `${rect.bottom}px`, 'important');
    popup.style.setProperty('right', `${window.innerWidth - rect.right}px`, 'important');
    popup.style.setProperty('left', 'auto', 'important');
    popup.style.setProperty('z-index', '10001', 'important');
  };

  const toggle = (e) => {
    if (e) e.stopPropagation();
    const willShow = !popup.classList.contains('visible');
    if (willShow) {
      document.dispatchEvent(new CustomEvent('close-all-popups'));
      positionPopup();
      popup.classList.add('visible');
      if (anchor) anchor.classList.add('active');
    } else {
      popup.classList.remove('visible');
      if (anchor) anchor.classList.remove('active');
    }
  };

  const show = () => {
    document.dispatchEvent(new CustomEvent('close-all-popups'));
    positionPopup();
    popup.classList.add('visible');
    if (anchor) anchor.classList.add('active');
  };

  const hide = () => {
    popup.classList.remove('visible');
    if (anchor) anchor.classList.remove('active');
  };

  document.body.appendChild(popup);

  const outsideHandler = (e) => {
    if (popup.classList.contains('visible') &&
        !popup.contains(e.target) &&
        anchor && !anchor.contains(e.target)) {
      hide();
    }
  };
  document.addEventListener('click', outsideHandler);

  const closeAllHandler = () => {
    if (popup.classList.contains('visible')) {
      hide();
    }
  };
  document.addEventListener('close-all-popups', closeAllHandler);

  const getState = () => ({ fontSize, fontFamily, fontWeight });
  const setState = (patch) => {
    if (patch.fontSize !== undefined) {
      fontSize = patch.fontSize;
      originalFontSize = patch.fontSize;
      const num = parseInt(String(fontSize), 10);
      if (!isNaN(num)) sizeInput.value = num;
    }
    if (patch.fontFamily !== undefined) {
      fontFamily = patch.fontFamily;
      originalFontFamily = patch.fontFamily;
      familySelect.value = fontFamily;
    }
    if (patch.fontWeight !== undefined) {
      fontWeight = patch.fontWeight;
      originalFontWeight = patch.fontWeight;
      styleBtns.forEach(b => b.classList.toggle('active', b.dataset.style === fontWeight));
    }
    updatePreview();
  };

  const destroy = () => {
    document.removeEventListener('click', outsideHandler);
    document.removeEventListener('close-all-popups', closeAllHandler);
    if (popup && popup.parentNode) {
      popup.parentNode.removeChild(popup);
    }
  };

  return { popup, toggle, show, hide, getState, setState, destroy };
}
