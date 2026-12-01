/**
 * ManagerEditHelper
 *
 * Consolidates all edit mode / dirty tracking / save-cancel button logic
 * that was previously duplicated across every Manager class.
 *
 * Usage:
 *   // In your Manager constructor:
 *   this.editHelper = new ManagerEditHelper({ name: 'Style' });
 *
 *   // After creating LithiumTable instances, register them:
 *   this.editHelper.registerTable(this.lookupTable);
 *   this.editHelper.registerTable(this.sectionsTable);
 *
 *   // Register external editors (CodeMirror, SunEditor, JSON tree, etc.):
 *   this.editHelper.registerEditor('css', {
 *     getContent:   () => this.cssEditor?.state.doc.toString() || '',
 *     setEditable:  (editable) => { ... },
 *     boundTable:   this.lookupTable,  // which table this editor relates to
 *   });
 *
 *   // After setupManagerFooterIcons, wire the buttons:
 *   this.editHelper.wireFooterButtons(saveBtn, cancelBtn, dummyBtn);
 *
 *   // From editor change listeners (CodeMirror updateListener, SunEditor onChange):
 *   this.editHelper.checkDirtyState();
 *
 * The helper handles:
 *   - onEditModeChange / onDirtyChange callbacks (auto-wired on registerTable)
 *   - activeEditingTable tracking
 *   - Snapshot-based dirty comparison (table rows + registered editors)
 *   - Footer save/cancel button state (disabled → green/red on dirty)
 *   - Editor enable/disable on edit mode transitions
 *
 * @module core/manager-edit-helper
 */

import { log, Subsystems, Status } from './log.js';

export class ManagerEditHelper {
  /**
   * @param {Object} options
   * @param {string} options.name - Manager name for logging (e.g. 'Style', 'Queries')
   * @param {Function} [options.onAfterEditModeChange] - Called after edit mode changes: (isEditing, rowData) => void
   */
  constructor(options = {}) {
    this.name = options.name || 'Manager';
    this.onAfterEditModeChange = options.onAfterEditModeChange || null;

    // Registered LithiumTable instances
    this.tables = new Map();

    // Registered external editors { name → { getContent, setEditable, boundTable } }
    this.editors = new Map();

    // Which LithiumTable is currently in edit mode (at most one)
    this.activeEditingTable = null;

    // Footer button references
    this.footerSaveBtn = null;
    this.footerCancelBtn = null;
    this.footerDummyBtn = null;

    // Snapshot for dirty detection
    this.editModeSnapshot = null;
    this._isFormDirty = false;
    this._dirtyCheckScheduled = false;
  }

  // ── Table Registration ──────────────────────────────────────────────────

  /**
   * Register a LithiumTable and auto-wire its onEditModeChange / onDirtyChange.
   *
   * @param {LithiumTable} lithiumTable - The table instance
   */
  registerTable(lithiumTable) {
    if (!lithiumTable) return;

    const key = lithiumTable.storageKey || lithiumTable.cssPrefix || String(this.tables.size);
    this.tables.set(key, lithiumTable);

    // Back-reference so handleCancel() can call restoreEditorSnapshots()
    lithiumTable._editHelper = this;

    // Auto-wire callbacks — these replace any previously assigned callbacks
    lithiumTable.onEditModeChange = (isEditing, rowData) =>
      this._handleEditModeChange(lithiumTable, isEditing, rowData);

    lithiumTable.onDirtyChange = (isDirty, rowData) =>
      this._handleDirtyChange(lithiumTable, isDirty, rowData);

    log(Subsystems.MANAGER, Status.DEBUG,
      `[${this.name}] EditHelper: registered table "${key}"`);
  }

  // ── Editor Registration ─────────────────────────────────────────────────

  /**
   * Register an external editor (CodeMirror, SunEditor, JSON tree, etc.)
   *
   * @param {string} name - Unique name for this editor (e.g. 'sql', 'css', 'json')
   * @param {Object} descriptor
   * @param {Function} descriptor.getContent    - Returns current content as a string
   * @param {Function} descriptor.setEditable   - Called with (boolean) on edit mode change
   * @param {Function} [descriptor.setContent]  - Called with (string) to restore content on cancel
   * @param {LithiumTable} descriptor.boundTable - The table this editor is associated with
   */
  registerEditor(name, descriptor) {
    this.editors.set(name, descriptor);
    log(Subsystems.MANAGER, Status.DEBUG,
      `[${this.name}] EditHelper: registered editor "${name}"`);
  }

  /**
   * Unregister an editor (e.g. when it's destroyed and recreated).
   * @param {string} name
   */
  unregisterEditor(name) {
    this.editors.delete(name);
  }

  // ── CodeMirror Keymap Helpers ───────────────────────────────────────────

  /**
   * Get keymap options for CodeMirror to handle Escape and Ctrl+Enter.
   * These allow keyboard control of edit mode from within CodeMirror editors.
   *
   * Usage:
   *   const extensions = buildEditorExtensions({
   *     language: 'sql',
   *     ...this.editHelper.getCodeMirrorKeymapOptions(),
   *   });
   *
   * @returns {{ onEscape: Function, onSave: Function }}
   */
  getCodeMirrorKeymapOptions() {
    return {
      onEscape: () => {
        if (this.activeEditingTable?.handleCancel) {
          this.activeEditingTable.handleCancel();
        }
      },
      onSave: () => {
        if (this.activeEditingTable?.handleSave) {
          this.activeEditingTable.handleSave();
        }
      },
    };
  }

  // ── Footer Button Wiring ────────────────────────────────────────────────

  /**
   * Wire footer save/cancel/dummy buttons produced by setupManagerFooterIcons().
   *
   * @param {HTMLElement} saveBtn
   * @param {HTMLElement} cancelBtn
   * @param {HTMLElement} dummyBtn
   */
  wireFooterButtons(saveBtn, cancelBtn, dummyBtn) {
    this.footerSaveBtn = saveBtn;
    this.footerCancelBtn = cancelBtn;
    this.footerDummyBtn = dummyBtn;

    if (this.footerSaveBtn) {
      this.footerSaveBtn.addEventListener('click', () => {
        if (this.activeEditingTable?.handleSave) {
          this.activeEditingTable.handleSave();
        }
      });
    }

    if (this.footerCancelBtn) {
      this.footerCancelBtn.addEventListener('click', () => {
        if (this.activeEditingTable?.handleCancel) {
          this.activeEditingTable.handleCancel();
        }
      });
    }

    // Start with buttons visible but disabled
    this.updateFooterSaveCancelState(true, false);
  }

  // ── Edit Mode Change (auto-wired via registerTable) ─────────────────────

  /**
   * Called when any registered LithiumTable fires onEditModeChange.
   * Handles the "only one table in edit mode at a time" rule, enables/disables
   * external editors, captures/clears snapshot, and updates button state.
   *
   * @param {LithiumTable} lithiumTable
   * @param {boolean} isEditing
   * @param {Object|null} rowData
   */
  _handleEditModeChange(lithiumTable, isEditing, rowData) {
    if (isEditing) {
      // Only one table in edit mode — cancel the other if active
      if (this.activeEditingTable && this.activeEditingTable !== lithiumTable) {
        this.activeEditingTable.exitEditMode('cancel');
      }
      this.activeEditingTable = lithiumTable;

      // Enable external editors bound to this table
      for (const [, editor] of this.editors) {
        if (editor.boundTable === lithiumTable && editor.setEditable) {
          editor.setEditable(true);
        }
      }

      // Snapshot AFTER editors are enabled (so we capture their current state)
      this._takeSnapshot();

      // Buttons start disabled — only enable once dirty
      this.updateFooterSaveCancelState(true, false);

      log(Subsystems.MANAGER, Status.INFO,
        `[${this.name}] Edit mode entered`);

      if (this.onAfterEditModeChange) {
        this.onAfterEditModeChange(true, rowData);
      }
    } else {
      // Exiting edit mode
      if (this.activeEditingTable === lithiumTable) {
        this.activeEditingTable = null;
      }

      // Disable external editors bound to this table
      for (const [, editor] of this.editors) {
        if (editor.boundTable === lithiumTable && editor.setEditable) {
          editor.setEditable(false);
        }
      }

      // Clear snapshot + dirty state
      this._clearSnapshot();

      this.updateFooterSaveCancelState(true, false);

      log(Subsystems.MANAGER, Status.INFO,
        `[${this.name}] Edit mode exited`);

      if (this.onAfterEditModeChange) {
        this.onAfterEditModeChange(false, null);
      }
    }
  }

  // ── Dirty Change (auto-wired via registerTable) ─────────────────────────

  /**
   * Called when any registered LithiumTable fires onDirtyChange (table cell edits).
   * Triggers a full dirty comparison against the snapshot.
   *
   * @param {LithiumTable} lithiumTable
   * @param {boolean} isDirty
   * @param {Object|null} rowData
   */
  _handleDirtyChange(lithiumTable, _isDirty, _rowData) {
    if (this.activeEditingTable === lithiumTable) {
      this.checkDirtyState();
    }
  }

  // ── Snapshot-Based Dirty Tracking ───────────────────────────────────────

  /**
   * Take a snapshot of all editable content.
   * Captures data in "database format" — exactly what we'd send to the server.
   * Change events are merely TRIGGERS to regenerate and compare.
   */
  _takeSnapshot() {
    // Use getEditingRow() to ensure we capture the row being edited,
    // not just the currently selected row (which might differ during transitions)
    const editingRow = this.activeEditingTable?.getEditingRow?.() || null;
    const rowData = editingRow?.getData?.() || null;

    // Log what row we're snapshotting
    const pkField = this.activeEditingTable?.primaryKeyField;
    const pkValue = pkField && rowData ? (Array.isArray(pkField) ? pkField.map(f => rowData[f]).join(',') : rowData[pkField]) : 'none';

    const snapshot = {
      tableRowData: rowData ? JSON.parse(JSON.stringify(rowData)) : null,
      editors: {},
      timestamp: Date.now(),
    };

    // Capture content from every registered editor bound to the active table
    for (const [name, editor] of this.editors) {
      if (editor.boundTable === this.activeEditingTable && editor.getContent) {
        snapshot.editors[name] = editor.getContent();
      }
    }

    this.editModeSnapshot = snapshot;
    this._isFormDirty = false;

    // DEBUG: Log the snapshot query_id
    const snapshotQueryId = rowData?.query_id ?? rowData?.id ?? 'none';
    log(Subsystems.MANAGER, Status.DEBUG,
      `[${this.name}] Snapshot taken for row ${pkValue} (editors: ${Object.keys(snapshot.editors).join(', ') || 'none'})`);
    log(Subsystems.MANAGER, Status.DEBUG,
      `[${this.name}] Snapshot query_id=${snapshotQueryId} (type: ${typeof snapshotQueryId})`);
  }

  /**
   * Clear the snapshot when exiting edit mode.
   */
  _clearSnapshot() {
    this.editModeSnapshot = null;
    this._isFormDirty = false;
  }

  /**
   * Restore all registered editors to their snapshot content.
   * Called during cancel to revert CodeMirror, SunEditor, etc. changes.
   * Table row data is reverted by LithiumTable's handleCancel() — this only
   * handles external editors.
   */
  restoreEditorSnapshots() {
    if (!this.editModeSnapshot) return;

    for (const [name, editor] of this.editors) {
      if (editor.boundTable !== this.activeEditingTable) continue;
      if (!editor.setContent) continue;

      const snapshotContent = this.editModeSnapshot.editors[name];
      if (snapshotContent == null) continue;

      try {
        editor.setContent(snapshotContent);
      } catch (err) {
        log(Subsystems.MANAGER, Status.WARN,
          `[${this.name}] Failed to restore editor "${name}": ${err.message}`);
      }
    }

    log(Subsystems.MANAGER, Status.DEBUG,
      `[${this.name}] Editor snapshots restored`);
  }

  /**
   * Compare current state to the snapshot.
   * Returns true if ANY editable content differs from the snapshot.
   */
  isAnythingDirty() {
    if (!this.editModeSnapshot) return false;

    // ── 0. Verify we're comparing the same row ───────────────────────────
    // IMPORTANT: Use getEditingRow() not getSelectedDataRow() because when
    // switching rows, the new row is already selected before dirty check runs.
    if (this.activeEditingTable && this.editModeSnapshot.tableRowData) {
      const pkFields = this.activeEditingTable.primaryKeyField;
      const snapshotData = this.editModeSnapshot.tableRowData;
      const editingRow = this.activeEditingTable.getEditingRow?.();
      const currentData = editingRow?.getData?.();

      if (pkFields && snapshotData && currentData) {
        const pkFieldArray = Array.isArray(pkFields) ? pkFields : [pkFields];
        const snapshotPk = pkFieldArray.map(f => snapshotData[f]).join(',');
        const currentPk = pkFieldArray.map(f => currentData[f]).join(',');

        if (snapshotPk !== currentPk) {
          log(Subsystems.MANAGER, Status.WARN,
            `[${this.name}] ROW MISMATCH! Snapshot for row ${snapshotPk}, but editing row is ${currentPk}`);
          // Still continue with comparison as the data might still be relevant
        }
      }
    }

    // ── 1. Compare table row data ────────────────────────────────────────
    // IMPORTANT: Use getEditingRow() not getSelectedDataRow() because when
    // switching rows, the new row is already selected before dirty check runs.
    if (this.activeEditingTable && this.editModeSnapshot.tableRowData) {
      const editingRow = this.activeEditingTable.getEditingRow?.();
      const currentData = editingRow?.getData?.();
      const snapshotData = this.editModeSnapshot.tableRowData;

      // DEBUG: Log current query_id
      const currentQueryId = currentData?.query_id ?? currentData?.id ?? 'none';
      log(Subsystems.MANAGER, Status.DEBUG,
        `[${this.name}] isAnythingDirty check: editing query_id=${currentQueryId} (type: ${typeof currentQueryId})`);

      if (currentData) {
        // Note: Primary key (which may be compound) is included in dirty check
        // since PK changes are valid in our system
        const pkFields = this.activeEditingTable.primaryKeyField;
        const pkFieldArray = Array.isArray(pkFields) ? pkFields : (pkFields ? [pkFields] : []);

        for (const key in snapshotData) {
          if (key.startsWith('_') || key === 'tabulator') continue;
          if (!(key in currentData)) continue;

          const snapshotVal = snapshotData[key];
          const currentVal = currentData[key];

          // DEBUG: Log comparison for primary key fields specifically
          if (pkFieldArray.includes(key)) {
            log(Subsystems.MANAGER, Status.DEBUG,
              `[${this.name}] Comparing PK field ${key}: snapshot="${snapshotVal}" (${typeof snapshotVal}) vs current="${currentVal}" (${typeof currentVal}), equal=${snapshotVal == currentVal}`);
          }

          // Special handling for null/undefined/empty - treat them as equivalent
          const isEmptySnapshot = snapshotVal == null || snapshotVal === '';
          const isEmptyCurrent = currentVal == null || currentVal === '';
          if (isEmptySnapshot && isEmptyCurrent) continue;

          // Compare with type coercion for primitives, strict for objects
          const isChanged = (typeof snapshotVal === 'object' || typeof currentVal === 'object')
            ? JSON.stringify(snapshotVal) !== JSON.stringify(currentVal)
            : snapshotVal != currentVal; // Use != for loose comparison (handles "431" vs 431)

          if (isChanged) {
            log(Subsystems.MANAGER, Status.DEBUG,
              `[${this.name}] Dirty detected: table row field "${key}" changed from "${snapshotVal}" (${typeof snapshotVal}) to "${currentVal}" (${typeof currentVal})`);
            return true;
          }
        }
      }
    }

    // ── 2. Compare registered editors bound to the active table ──────────
    for (const [name, editor] of this.editors) {
      if (editor.boundTable !== this.activeEditingTable) continue;
      if (!editor.getContent) continue;

      const snapshotContent = this.editModeSnapshot.editors[name];
      if (snapshotContent == null) continue;  // Editor wasn't captured

      const currentContent = editor.getContent();
      if (currentContent !== snapshotContent) {
        // Log the difference for debugging (truncated for readability)
        const snapPreview = snapshotContent.substring(0, 50);
        const currPreview = currentContent.substring(0, 50);
        log(Subsystems.MANAGER, Status.DEBUG,
          `[${this.name}] Dirty detected: editor "${name}" changed`);
        log(Subsystems.MANAGER, Status.DEBUG,
          `  Snapshot: "${snapPreview}"...`);
        log(Subsystems.MANAGER, Status.DEBUG,
          `  Current:  "${currPreview}"...`);
        return true;
      }
    }

    return false;
  }

  /**
   * Recompute dirty state and update button state accordingly.
   * Call this from every editor change listener.
   *
   * When called from CodeMirror's updateListener the call is synchronous
   * inside CM's update cycle.  DOM mutations here (e.g. toggling `disabled`
   * on footer buttons) can interfere with CM's focus management and cause
   * the editor to lose focus mid-keystroke.
   *
   * To avoid this, the actual comparison + DOM update is deferred to the
   * next animation frame via `requestAnimationFrame`.  Multiple calls
   * within the same frame are coalesced (only one comparison runs).
   */
  checkDirtyState() {
    if (this._dirtyCheckScheduled) return;
    this._dirtyCheckScheduled = true;

    requestAnimationFrame(() => {
      this._dirtyCheckScheduled = false;
      this._executeCheckDirtyState();
    });
  }

  /**
   * Internal: perform the dirty comparison and update buttons.
   * Separated from checkDirtyState() so the logic can be tested directly.
   */
  _executeCheckDirtyState() {
    const isDirty = this.isAnythingDirty();

    if (this.activeEditingTable) {
      // Sync the table's isDirty flag so its handleSave() will proceed
      this.activeEditingTable.isDirty = isDirty;
      this.updateFooterSaveCancelState(true, isDirty);

      if (this._isFormDirty !== isDirty) {
        log(Subsystems.MANAGER, Status.DEBUG,
          `[${this.name}] Dirty state: ${isDirty}`);
        this._isFormDirty = isDirty;
      }
    }
  }

  // ── Footer Button State ─────────────────────────────────────────────────

  /**
   * Show/hide and enable/disable the footer save/cancel buttons.
   *
   * @param {boolean} visible  - Whether the buttons should be visible
   * @param {boolean} enabled  - Whether the buttons should be clickable (requires visible)
   */
  updateFooterSaveCancelState(visible, enabled) {
    if (this.footerSaveBtn) {
      this.footerSaveBtn.style.display = visible ? '' : 'none';
      this.footerSaveBtn.disabled = !visible || !enabled;
    }
    if (this.footerCancelBtn) {
      this.footerCancelBtn.style.display = visible ? '' : 'none';
      this.footerCancelBtn.disabled = !visible || !enabled;
    }
    if (this.footerDummyBtn) {
      this.footerDummyBtn.style.display = visible ? '' : 'none';
    }
  }

  // ── Convenience Getters ─────────────────────────────────────────────────

  /** @returns {boolean} Whether any table is currently in edit mode */
  isEditing() {
    return this.activeEditingTable != null;
  }

  /** @returns {LithiumTable|null} The table currently in edit mode */
  getActiveTable() {
    return this.activeEditingTable;
  }

  // ── Cleanup ─────────────────────────────────────────────────────────────

  destroy() {
    this.tables.clear();
    this.editors.clear();
    this.activeEditingTable = null;
    this.editModeSnapshot = null;
    this._dirtyCheckScheduled = false;
    this.footerSaveBtn = null;
    this.footerCancelBtn = null;
    this.footerDummyBtn = null;
  }
}

export default ManagerEditHelper;
