/**
 * Manager Export
 *
 * Handles export popup and related functionality.
 */

import { processIcons } from './icons.js';
import { log, Subsystems, Status } from './log.js';
import { registerCloseCallback } from './manager-popup-state.js';
import { closeAllPopups } from './manager-popup-state.js';

// ===== Export Options =====

export const DEFAULT_EXPORT_OPTIONS = [
  { value: 'pdf', label: 'PDF', icon: 'fa-file-pdf fa-fw', enabled: true },
  { value: 'csv', label: 'CSV', icon: 'fa-file-csv fa-fw', enabled: true },
  { value: 'xls', label: 'XLS', icon: 'fa-file-excel fa-fw', enabled: true },
  { value: 'json', label: 'JSON', icon: 'fa-brackets-curly fa-fw', enabled: true },
  { value: 'html', label: 'HTML', icon: 'fa-file-html fa-fw', enabled: true },
  { value: 'markdown', label: 'Markdown', icon: 'fa-file-code fa-fw', enabled: true },
  { value: 'txt', label: 'Text', icon: 'fa-file-lines fa-fw', enabled: true },
];

const EXPORT_FORMAT_ICONS = {
  pdf: 'fa-file-pdf',
  csv: 'fa-file-csv',
  xls: 'fa-file-excel',
  json: 'fa-brackets-curly',
  html: 'fa-file-html',
  markdown: 'fa-file-code',
  txt: 'fa-file-lines',
};

// ===== Export Popup State =====

let activeExportPopup = null;
let activeExportButton = null;
let activeExportCloseHandler = null;

// ===== Export Button Format =====

/**
 * Set the export button icon based on the selected format
 * @param {HTMLElement} exportBtn - The export button element
 * @param {string} format - The export format value
 */
export function setExportButtonFormat(exportBtn, format) {
  if (!exportBtn) return;

  const icon = EXPORT_FORMAT_ICONS[format];
  if (icon) {
    exportBtn.innerHTML = `<fa ${icon}></fa>`;
    processIcons(exportBtn);
  }
}

// ===== Show Export Popup =====

/**
 * Create and show the export popup menu
 * @param {HTMLElement} btn - The export button element
 * @param {Array} exportOptions - Array of export option configs
 * @param {Function} onExportAction - Callback with (value, label) when option selected
 * @param {Object} extraOptions - Extra options like { versionSummary: { label, action } }
 * @param {Function} options.onFormatSelected - Callback when format is selected (for updating icon)
 */
export function showExportPopup(btn, exportOptions, onExportAction, extraOptions = {}, options = {}) {
  log(Subsystems.UI, Status.DEBUG, `[Export] showExportPopup called`);

  if (activeExportPopup && activeExportButton === btn) {
    closeExportPopup(false);
    return;
  }

  closeExportPopup(false);
  closeAllPopups(false);

  activeExportButton = btn;
  btn.classList.add('popup-active');

  const popup = document.createElement('div');
  popup.className = 'manager-footer-export-popup manager-footer-popup';
  popup.style.transition = 'opacity var(--transition-duration, 350ms) ease, transform var(--transition-duration, 350ms) ease, visibility var(--transition-duration, 350ms)';

  const opts = exportOptions || DEFAULT_EXPORT_OPTIONS;

  opts.forEach(opt => {
    const row = document.createElement('button');
    row.type = 'button';
    row.className = 'manager-footer-export-popup-item';
    row.dataset.value = opt.value;
    row.disabled = opt.enabled === false;

    const iconHtml = opt.icon ? `<fa class="manager-footer-export-icon ${opt.icon}"></fa>` : '';
    row.innerHTML = `${iconHtml}<span>${opt.label}</span>`;

    if (!row.disabled) {
      row.addEventListener('click', () => {
        closeExportPopup();
        if (options.onFormatSelected) {
          options.onFormatSelected(opt.value);
        }
        if (onExportAction) {
          onExportAction(opt.value, opt.label);
        }
      });
    }

    popup.appendChild(row);
  });

  if (extraOptions.versionSummary) {
    const sep = document.createElement('div');
    sep.className = 'manager-footer-export-popup-separator';
    popup.appendChild(sep);

    const vsRow = document.createElement('button');
    vsRow.type = 'button';
    vsRow.className = 'manager-footer-export-popup-item version-summary-item';
    vsRow.innerHTML = `<fa class="manager-footer-export-icon fa-list"></fa><span>${extraOptions.versionSummary.label}</span>`;
    vsRow.addEventListener('click', () => {
      closeExportPopup();
      extraOptions.versionSummary.action();
    });
    popup.appendChild(vsRow);
  }

  const btnRect = btn.getBoundingClientRect();
  document.body.appendChild(popup);

  requestAnimationFrame(() => {
    popup.style.position = 'fixed';
    popup.style.zIndex = '10001';
    popup.style.bottom = `${window.innerHeight - btnRect.top + 1}px`;
    popup.style.right = `${window.innerWidth - btnRect.right}px`;
    popup.style.top = 'auto';
    popup.style.left = 'auto';
  });

  requestAnimationFrame(() => {
    popup.classList.add('visible');
  });

  activeExportPopup = popup;

  const handleOutsideClick = (evt) => {
    if (!popup.contains(evt.target) && !btn.contains(evt.target)) {
      closeExportPopup(false);
    }
  };

  const handleEscapeKey = (evt) => {
    if (evt.key === 'Escape') {
      closeExportPopup(false);
    }
  };

  activeExportCloseHandler = handleOutsideClick;

  setTimeout(() => {
    document.addEventListener('click', handleOutsideClick);
    document.addEventListener('keydown', handleEscapeKey);
  }, 0);

  const closeOnAllPopups = () => closeExportPopup();
  document.addEventListener('close-all-popups', closeOnAllPopups);

  popup._closeOnAllPopupsHandler = closeOnAllPopups;

  processIcons(popup);
}

// ===== Close Export Popup =====

/**
 * Close the active export popup
 * @param {boolean} skipAnimation - If true, remove immediately without animation
 */
export function closeExportPopup(skipAnimation = false) {
  if (activeExportPopup) {
    if (skipAnimation) {
      activeExportPopup.remove();
      activeExportPopup = null;
    } else {
      activeExportPopup.classList.remove('visible');

      const transitionDuration = parseFloat(getComputedStyle(activeExportPopup).transitionDuration) * 1000 || 350;
      setTimeout(() => {
        if (activeExportPopup && activeExportPopup.parentNode) {
          activeExportPopup.remove();
        }
        activeExportPopup = null;
      }, transitionDuration);
    }
  }

  if (activeExportButton) {
    activeExportButton.classList.remove('popup-active');
    activeExportButton = null;
  }

  if (activeExportCloseHandler) {
    document.removeEventListener('click', activeExportCloseHandler);
    activeExportCloseHandler = null;
  }
  if (activeExportPopup && activeExportPopup._closeOnAllPopupsHandler) {
    document.removeEventListener('close-all-popups', activeExportPopup._closeOnAllPopupsHandler);
    activeExportPopup._closeOnAllPopupsHandler = null;
  }
}

// ===== Report Options =====

export const DEFAULT_REPORT_OPTIONS = [
  { value: 'user-profile', label: 'User Profile Report' },
  { value: 'view', label: 'View' },
  { value: 'data', label: 'Data' },
];

// ===== Footer Storage =====

const FOOTER_STORAGE_KEYS = {
  exportFormat: 'lithium_footer_export_format',
  reportSelection: 'lithium_footer_report_selection',
};

/**
 * Load saved export format from localStorage
 * @returns {string|null}
 */
function loadSavedExportFormat() {
  try {
    return localStorage.getItem(FOOTER_STORAGE_KEYS.exportFormat);
  } catch {
    return null;
  }
}

/**
 * Save export format to localStorage
 * @param {string} format
 */
function saveExportFormat(format) {
  try {
    localStorage.setItem(FOOTER_STORAGE_KEYS.exportFormat, format);
  } catch {
    // Ignore storage errors
  }
}

/**
 * Load saved report selection from localStorage
 * @returns {string|null}
 */
function loadSavedReportSelection() {
  try {
    return localStorage.getItem(FOOTER_STORAGE_KEYS.reportSelection);
  } catch {
    return null;
  }
}

/**
 * Save report selection to localStorage
 * @param {string} report
 */
function saveReportSelection(report) {
  try {
    localStorage.setItem(FOOTER_STORAGE_KEYS.reportSelection, report);
  } catch {
    // Ignore storage errors
  }
}

// ===== Setup Manager Footer Icons =====

/**
 * Setup common manager footer icons (Print, Email, Export, Reports select, Save/Cancel, Dummy).
 * @param {HTMLElement} footerGroup - The footer subpanel-header-group element
 * @param {Object} options - Configuration options
 * @returns {Object} References to created elements
 */
export function setupManagerFooterIcons(footerGroup, options = {}) {
  const {
    onPrint,
    onEmail,
    onDownload,
    onExport,
    reportOptions = DEFAULT_REPORT_OPTIONS,
    anchor,
    showSaveCancel = false,
    onSave,
    onCancel,
    exportOptions,
    extraExportOptions,
    showClipboard = false,
    onClipboard,
  } = options;

  if (!footerGroup) {
    log(Subsystems.MANAGER, Status.ERROR, '[Export] Footer group not provided to setupManagerFooterIcons');
    return {};
  }

  const elements = {};

  const makeBtn = (id, icon, tooltip, shortcutId) => {
    const btn = document.createElement('button');
    btn.type = 'button';
    btn.className = 'subpanel-header-btn subpanel-header-close';
    btn.id = id;
    btn.dataset.tooltip = tooltip;
    if (shortcutId) btn.dataset.shortcutId = shortcutId;
    btn.innerHTML = `<fa ${icon}></fa>`;
    return btn;
  };

  const makeReportSelect = (id, options) => {
    const select = document.createElement('select');
    select.id = id;
    select.title = 'Data Source';
    select.className = 'manager-footer-reports-select';
    select.innerHTML = options.map(opt =>
      `<option value="${opt.value}">${opt.label}</option>`
    ).join('');
    return select;
  };

  elements.printBtn = makeBtn('manager-footer-print', 'fa-print', 'Print', 'print');
  elements.clipboardBtn = makeBtn('manager-footer-clipboard', 'fa-clipboard', 'Copy to Clipboard');
  elements.emailBtn = makeBtn('manager-footer-email', 'fa-envelope', 'E-Mail');
  elements.downloadBtn = makeBtn('manager-footer-download', 'fa-square-down', 'Download');
  elements.exportBtn = makeBtn('manager-footer-export', 'fa-file-circle-question', 'Export Format');
  elements.exportBtn.classList.add('manager-ui-btn');
  elements.reportSelect = makeReportSelect('manager-footer-reports', reportOptions);

  const savedFormat = loadSavedExportFormat();
  const availableFormats = (exportOptions || DEFAULT_EXPORT_OPTIONS).map(o => o.value);
  let selectedExportFormat = savedFormat && availableFormats.includes(savedFormat)
    ? savedFormat
    : (exportOptions?.[0]?.value || 'pdf');
  elements.exportFormat = selectedExportFormat;

  setExportButtonFormat(elements.exportBtn, selectedExportFormat);

  const savedReport = loadSavedReportSelection();
  const availableReports = reportOptions.map(o => o.value);
  if (savedReport && availableReports.includes(savedReport)) {
    elements.reportSelect.value = savedReport;
  } else {
    elements.reportSelect.value = reportOptions[0]?.value || 'user-profile';
  }

  const insertBeforeAnchor = (el) => {
    if (anchor && footerGroup.contains(anchor)) {
      footerGroup.insertBefore(el, anchor);
    } else {
      footerGroup.appendChild(el);
    }
  };

  insertBeforeAnchor(elements.printBtn);
  if (showClipboard) {
    insertBeforeAnchor(elements.clipboardBtn);
  }
  insertBeforeAnchor(elements.emailBtn);
  insertBeforeAnchor(elements.downloadBtn);
  insertBeforeAnchor(elements.exportBtn);
  insertBeforeAnchor(elements.reportSelect);

  if (onPrint) {
    elements.printBtn.addEventListener('click', onPrint);
  }
  if (showClipboard && onClipboard) {
    elements.clipboardBtn.addEventListener('click', () => {
      onClipboard('clipboard', 'Clipboard');
    });
  }
  if (onEmail) {
    elements.emailBtn.addEventListener('click', onEmail);
  }
  if (onDownload) {
    elements.downloadBtn.addEventListener('click', onDownload);
  }
  if (onExport) {
    elements.exportBtn.addEventListener('click', (e) => {
      e.stopPropagation();
      const useCommonExport = exportOptions !== undefined || extraExportOptions !== undefined;

      if (useCommonExport) {
        const opts = exportOptions || DEFAULT_EXPORT_OPTIONS;
        showExportPopup(elements.exportBtn, opts, null, {}, {
          onFormatSelected: (format) => {
            selectedExportFormat = format;
            elements.exportFormat = format;
            setExportButtonFormat(elements.exportBtn, format);
            saveExportFormat(format);
          },
        });
      } else {
        onExport(e);
      }
    });
  }

  elements.reportSelect.addEventListener('change', () => {
    saveReportSelection(elements.reportSelect.value);
  });

  if (showSaveCancel) {
    elements.saveBtn = makeBtn('manager-footer-save', 'fa-square-full', 'Save');
    elements.saveBtn.classList.add('manager-footer-save-btn');
    elements.saveBtn.disabled = true;

    elements.cancelBtn = makeBtn('manager-footer-cancel', 'fa-octagon', 'Cancel');
    elements.cancelBtn.classList.add('manager-footer-cancel-btn');
    elements.cancelBtn.disabled = true;

    elements.dummyBtn = document.createElement('button');
    elements.dummyBtn.type = 'button';
    elements.dummyBtn.className = 'subpanel-header-btn subpanel-header-close manager-footer-dummy-btn';
    elements.dummyBtn.disabled = true;
    elements.dummyBtn.setAttribute('aria-hidden', 'true');
    elements.dummyBtn.setAttribute('tabindex', '-1');

    if (anchor && footerGroup.contains(anchor)) {
      footerGroup.insertBefore(elements.saveBtn, anchor.nextSibling);
      footerGroup.insertBefore(elements.cancelBtn, elements.saveBtn.nextSibling);
      footerGroup.insertBefore(elements.dummyBtn, elements.cancelBtn.nextSibling);
    } else {
      footerGroup.appendChild(elements.saveBtn);
      footerGroup.appendChild(elements.cancelBtn);
      footerGroup.appendChild(elements.dummyBtn);
    }

    if (onSave) {
      elements.saveBtn.addEventListener('click', onSave);
    }
    if (onCancel) {
      elements.cancelBtn.addEventListener('click', onCancel);
    }
  }

  processIcons(footerGroup);

  return elements;
}

// Register close callback for closeAllPopups
registerCloseCallback((skipAnimation) => {
  closeExportPopup(skipAnimation);
});
