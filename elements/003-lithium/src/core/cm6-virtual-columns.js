/**
 * Virtual Column Cursor Extension for CodeMirror 6
 *
 * This extension brings back the classic "Borland IDE / old-school editor" cursor behavior
 * that many people miss in modern editors.
 *
 * - When you press ↑ or ↓, the cursor tries to stay in the **same column**,
 *   even if the target line is shorter or completely empty.
 * - If the target line is too short, it **temporarily adds spaces** so the cursor
 *   can actually sit at your desired column.
 * - As soon as you leave that line (by moving up, down, or clicking elsewhere),
 *   the trailing spaces are **automatically trimmed**.
 *
 * This makes aligning comments, text, or code extremely easy in monospace fonts,
 * without permanently filling your files with trailing whitespace.
 *
 * It's the same idea as the "fake-virtual-space" plugins people use in VS Code.
 *
 * @module core/cm6-virtual-columns
 */

import {
  StateEffect,
  StateField,
  ViewPlugin,
  EditorSelection,
  keymap
} from './codemirror.js';

/**
 * Get the visual column position of a character position, accounting for tabs.
 * @param {EditorState} state - The editor state
 * @param {number} pos - The character position
 * @returns {number} The visual column (0-based)
 */
function getVisualColumn(state, pos) {
  const line = state.doc.lineAt(pos);
  const textBefore = line.text.slice(0, pos - line.from);
  let col = 0;
  const tabSize = state.tabSize;
  for (const ch of textBefore) {
    col += ch === '\t' ? tabSize - (col % tabSize) : 1;
  }
  return col;
}

/**
 * Get the padding string needed to reach the desired column.
 * @param {EditorState} state - The editor state
 * @param {number} lineLength - The current length of the line
 * @param {number} desiredColumn - The desired visual column
 * @returns {string} Spaces to pad the line
 */
function getPadding(state, lineLength, desiredColumn) {
  const needed = Math.max(0, desiredColumn - lineLength);
  return ' '.repeat(needed);
}

/**
 * Move the cursor vertically, maintaining virtual column position.
 * @param {EditorView} view - The editor view
 * @param {number} direction - Direction to move (-1 for up, 1 for down)
 * @param {boolean} extendSelection - Whether to extend the selection
 * @returns {boolean} Whether the move was successful
 */
function moveVertically(view, direction, extendSelection) {
  const state = view.state;
  const sel = state.selection.main;
  const currentLine = state.doc.lineAt(sel.head);
  const currentCol = getVisualColumn(state, sel.head);

  // Get or initialize desired column
  let desired = state.field(desiredColumnField, false);
  if (desired === null || Math.abs(currentCol - desired) > 2) {
    desired = currentCol;
    view.dispatch({ effects: setDesiredColumn.of(desired) });
  }

  const targetLineNumber = currentLine.number + direction;
  if (targetLineNumber < 1 || targetLineNumber > state.doc.lines) {
    return false;
  }

  const targetLine = state.doc.line(targetLineNumber);
  const padding = getPadding(state, targetLine.length, desired);
  const newPos = targetLine.from + targetLine.length + padding.length;

  const changes = padding.length > 0
    ? { from: targetLine.to, insert: padding }
    : undefined;

  const newSelection = extendSelection
    ? EditorSelection.range(sel.anchor, newPos)
    : EditorSelection.cursor(newPos, undefined, undefined, desired);

  view.dispatch({
    changes,
    selection: newSelection,
    scrollIntoView: true,
    userEvent: 'input.type',
  });

  return true;
}

// Custom commands
const cursorLineUpWithVirtual = (view) => moveVertically(view, -1, false);
const cursorLineDownWithVirtual = (view) => moveVertically(view, 1, false);
const selectLineUpWithVirtual = (view) => moveVertically(view, -1, true);
const selectLineDownWithVirtual = (view) => moveVertically(view, 1, true);

// State effect to set desired column
const setDesiredColumn = StateEffect.define();

/**
 * State field to remember the desired column across movements.
 */
const desiredColumnField = StateField.define({
  create: () => null,
  update(value, tr) {
    for (const e of tr.effects) {
      if (e.is(setDesiredColumn)) return e.value;
    }
    if (tr.selection && !tr.docChanged) {
      const head = tr.selection.main.head;
      return getVisualColumn(tr.startState, head);
    }
    return value;
  },
});

/**
 * ViewPlugin that trims trailing whitespace when cursor leaves a line.
 */
const trimOnLeavePlugin = ViewPlugin.fromClass(class {
  constructor() {
    this.prevLine = null;
  }

  update(update) {
    if (!update.selectionSet && !update.docChanged) return;
    if (update.transactions.some((tr) => tr.isUserEvent('trim.trailing'))) return;

    const sel = update.state.selection.main;
    const currentLine = update.state.doc.lineAt(sel.head).number;

    if (this.prevLine !== null && this.prevLine !== currentLine) {
      const leaving = this.prevLine;
      const view = update.view;
      // dispatch during update throws. Trim after this update finishes.
      window.queueMicrotask(() => this.trimTrailingWhitespace(view, leaving));
    }
    this.prevLine = currentLine;
  }

  /**
    * Trim trailing whitespace from a specific line.
    * @param {EditorView} view - The editor view
    * @param {number} lineNumber - The line number to trim
    */
  trimTrailingWhitespace(view, lineNumber) {
    if (!view.dom.isConnected) return;
    if (lineNumber < 1 || lineNumber > view.state.doc.lines) {
      return;
    }

    const line = view.state.doc.line(lineNumber);
    const text = line.text;
    const trimmed = text.replace(/\s+$/, '');

    if (trimmed.length !== text.length) {
      view.dispatch({
        changes: {
          from: line.from + trimmed.length,
          to: line.to,
          insert: '',
        },
        userEvent: 'trim.trailing',
      });
    }
  }
});

/**
 * Create the virtual column extension.
 * @returns {Extension[]} The CodeMirror extensions for virtual columns
 */
export function virtualColumns() {
  return [
    desiredColumnField,
    trimOnLeavePlugin,
    keymap.of([
      { key: 'ArrowUp', run: cursorLineUpWithVirtual, preventDefault: true },
      { key: 'ArrowDown', run: cursorLineDownWithVirtual, preventDefault: true },
      { key: 'Shift-ArrowUp', run: selectLineUpWithVirtual, preventDefault: true },
      { key: 'Shift-ArrowDown', run: selectLineDownWithVirtual, preventDefault: true },
    ]),
  ];
}