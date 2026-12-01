/**
 * Shared CodeMirror 6 Setup
 *
 * Provides a consistent set of extensions for all CodeMirror instances across
 * managers.  Every editor gets:
 *   1) 4-digit zero-padded line numbers
 *   2) Fold gutter + code folding for the active language
 *   3) A per-language background tint (via CSS variable --edit-lang-*)
 *   4) oneDark theme
 *   5) Highlight active line / active line gutter
 *   6) Draw selection, special chars, history, keymaps
 *   7) A Compartment for readonly state that can be toggled at runtime
 *   8) Custom scrollbars (replaces native browser scrollbars)
 *
 * Fold, indent, the newline marker, and JSON key sorting live in
 * `cm6-fold.js`, `cm6-indent.js`, `cm6-newline.js`, and `cm6-json.js`.
 * This module re-exports them and keeps `buildEditorExtensions`.
 *   - Language-background CSS class constant (`LANG_CLASS_PREFIX`)
 *
 * Usage:
 *   import { buildEditorExtensions, createReadOnlyCompartment, setEditorEditable }
 *     from '../../core/codemirror-setup.js';
 *
 *   const roCompartment = createReadOnlyCompartment();
 *   const extensions = buildEditorExtensions({
 *     language: 'sql',          // 'sql' | 'json' | 'css' | 'markdown' | 'javascript' | 'html' | 'lua' | 'log' | 'plain'
 *     readOnlyCompartment: roCompartment,
 *     readOnly: true,
 *     fontSize: 14,
 *     onUpdate: (update) => { ... },
 *     onEscape: () => { ... },  // Called when Escape is pressed
 *     onSave: () => { ... },    // Called when Ctrl+Enter is pressed
 *   });
 *
 * @module core/codemirror-setup
 */

import {
  EditorState,
  Compartment,
  Transaction,
  EditorView,
  keymap,
  lineNumbers,
  highlightActiveLineGutter,
  highlightSpecialChars,
  drawSelection,
  highlightActiveLine,
  defaultKeymap,
  history,
  historyKeymap,
  undoDepth,
  redoDepth,
  foldGutter,
  foldKeymap,
  bracketMatching,
  indentOnInput,
  sql,
  json,
  css,
  markdown,
  javascript,
  html,
  oneDark,
  toggleLineComment,
  toggleBlockComment,
  highlightSelectionMatches,
  highlightWhitespace,
  lua,
} from './codemirror.js';
import { customScrollbars } from './cm6-custom-scrollbars.js';
import { virtualColumns } from './cm6-virtual-columns.js';
import { newlinePlugin } from './cm6-newline.js';
import { indentStringFacet, indentTabFilter, indentKeymapBindings } from './cm6-indent.js';

export { indentStringFacet } from './cm6-indent.js';
export {
  sortJsonKeys,
  formatSortedJson,
  parseAndSortJson,
  compareJsonIgnoringKeyOrder,
} from './cm6-json.js';
export {
  foldAllInEditor,
  unfoldAllInEditor,
  foldToLevel,
  foldAllRegions,
  unfoldAllRegions,
  unfoldOneLevel,
} from './cm6-fold.js';

// ── Selection Highlight ─────────────────────────────────────────────────────

/**
 * Create a Compartment for selection highlight state.
 * @returns {Compartment}
 */
export function createSelectionHighlightCompartment() {
  return new Compartment();
}

/**
 * Toggle selection highlight on a CodeMirror editor.
 * @param {EditorView} view - The EditorView
 * @param {Compartment} compartment - Selection highlight compartment
 * @param {boolean} enabled - Whether to enable selection highlighting
 */
export function toggleSelectionHighlight(view, compartment, enabled) {
  if (!view || !compartment) return;
  view.dispatch({
    effects: compartment.reconfigure(enabled ? highlightSelectionMatches() : []),
  });
  const container = view.dom.parentElement;
  if (container) {
    container.classList.toggle(SELECTION_HIGHLIGHT_CLASS, enabled);
  }
}

// ── Comment Continuation ────────────────────────────────────────────────────

/**
 * Create a Compartment for comment continuation state.
 * @returns {Compartment}
 */
export function createCommentContinuationCompartment() {
  return new Compartment();
}

/**
 * Toggle comment continuation on a CodeMirror editor.
 * @param {EditorView} view - The EditorView
 * @param {Compartment} compartment - Comment continuation compartment
 * @param {boolean} enabled - Whether to enable comment continuation
 */
export function toggleCommentContinuation(view, compartment, enabled) {
  if (!view || !compartment) return;
  const commentKeymap = enabled ? [
    { key: "Mod-/", run: toggleLineComment },
    { key: "Shift-Mod-a", run: toggleBlockComment },
  ] : [];
  view.dispatch({
    effects: compartment.reconfigure(keymap.of(commentKeymap)),
  });
  const container = view.dom.parentElement;
  if (container) {
    container.classList.toggle(COMMENT_CONTINUATION_CLASS, enabled);
  }
}

// ── Whitespace Rendering ─────────────────────────────────────────────────────

/**
 * Create a Compartment for whitespace rendering state.
 * @returns {Compartment}
 */
export function createWhitespaceCompartment() {
  return new Compartment();
}

export function createIndentUnitCompartment() {
  return new Compartment();
}

// ── Virtual Columns ──────────────────────────────────────────────────────────

/**
 * Create a Compartment for virtual columns state.
 * @returns {Compartment}
 */
export function createVirtualColumnsCompartment() {
  return new Compartment();
}

/**
 * Toggle whitespace rendering on a CodeMirror editor.
 * @param {EditorView} view - The EditorView
 * @param {Compartment} compartment - Whitespace compartment
 * @param {boolean} enabled - Whether to enable whitespace rendering
 */
export function toggleWhitespace(view, compartment, enabled) {
  if (!view || !compartment) return;
  view.dispatch({
    effects: compartment.reconfigure(enabled ? [highlightWhitespace(), newlinePlugin] : []),
  });
  const container = view.dom.parentElement;
  if (container) {
    container.classList.toggle('lithium-cm-show-whitespace', enabled);
  }
  // Force a redraw to ensure newline markers appear immediately
  if (enabled) {
    // Use requestAnimationFrame to ensure the compartment change is processed first
    requestAnimationFrame(() => {
      // Dispatch an empty transaction to trigger plugin updates
      view.dispatch({ changes: [] });
    });
  }
}

/**
 * Toggle virtual columns on a CodeMirror editor.
 * @param {EditorView} view - The EditorView
 * @param {Compartment} compartment - Virtual columns compartment
 * @param {boolean} enabled - Whether to enable virtual columns
 */
export function toggleVirtualColumns(view, compartment, enabled) {
  if (!view || !compartment) return;
  view.dispatch({
    effects: compartment.reconfigure(enabled ? virtualColumns() : []),
  });
  const container = view.dom.parentElement;
  if (container) {
    container.classList.toggle('lithium-cm-virtual-columns', enabled);
  }
}


// ── Constants ─────────────────────────────────────────────────────────────

/** CSS class prefix applied to the EditorView wrapper for language-based theming */
export const LANG_CLASS_PREFIX = 'lithium-cm-lang-';

/** CSS class applied to the EditorView wrapper when the editor is in edit mode */
export const EDIT_MODE_CLASS = 'lithium-cm-editable';

/** CSS class applied to the EditorView wrapper when the editor is readonly */
export const READONLY_CLASS = 'lithium-cm-readonly';

/** CSS class applied to the EditorView wrapper when word wrap is enabled */
export const WORD_WRAP_CLASS = 'lithium-cm-wordwrap';

/** CSS class applied to the EditorView wrapper when bracket matching is enabled */
export const BRACKET_MATCH_CLASS = 'lithium-cm-bracketmatch';

/** CSS class applied to the EditorView wrapper when selection highlighting is enabled */
export const SELECTION_HIGHLIGHT_CLASS = 'lithium-cm-selection-highlight';

/** CSS class applied to the EditorView wrapper when comment continuation is enabled */
export const COMMENT_CONTINUATION_CLASS = 'lithium-cm-comment-continuation';

/** CSS class applied to the EditorView wrapper when whitespace rendering is enabled */
export const WHITESPACE_CLASS = 'lithium-cm-show-whitespace';





// ── Language Resolution ───────────────────────────────────────────────────

const LANGUAGE_MAP = {
  sql: () => sql(),
  json: () => json(),
  css: () => css(),
  markdown: () => markdown(),
  javascript: () => javascript(),
  html: () => html(),
  lua: () => lua(),
  log: () => sql(),       // Logs use SQL highlighting for query snippets
  plain: () => [],        // Aligned text. No syntax colors, so columns stay put.
};

/**
 * Get the CodeMirror language extension for a language string.
 * @param {string} lang
 * @returns {Extension}
 */
function getLanguageExtension(lang) {
  const factory = LANGUAGE_MAP[lang] || LANGUAGE_MAP.sql;
  return factory();
}

// ── Compartment Factory ───────────────────────────────────────────────────

/**
 * Create a fresh `Compartment` for toggling readonly state.
 * @returns {Compartment}
 */
export function createReadOnlyCompartment() {
  return new Compartment();
}

// ── Extension Builder ─────────────────────────────────────────────────────

/**
 * Build the standard set of CodeMirror extensions.
 *
 * @param {Object} options
 * @param {string}       options.language             - Language key (sql, json, css, markdown, javascript, html, lua, log)
 * @param {Compartment}  options.readOnlyCompartment  - Compartment for toggling readonly
 * @param {boolean}      [options.readOnly=true]      - Initial readonly state
 * @param {number}       [options.fontSize=14]        - Font size in px
 * @param {string}       [options.fontFamily]         - CSS font-family string
 * @param {Function}     [options.onUpdate]           - EditorView.updateListener callback
 * @param {boolean}      [options.lineNumbersEnabled=true] - Show line numbers
 * @param {Function}     [options.onEscape]           - Callback when Escape is pressed
 * @param {Function}     [options.onSave]             - Callback when Ctrl+Enter is pressed
 * @param {Compartment}  [options.bracketMatchCompartment] - Compartment for bracket matching toggle
 * @param {boolean}      [options.bracketMatch=true]  - Initial bracket matching state
 * @param {Compartment}  [options.wordWrapCompartment] - Compartment for word wrap toggle
 * @param {boolean}      [options.wordWrap=false]     - Initial word wrap state
 * @param {Compartment}  [options.whitespaceCompartment] - Compartment for whitespace rendering toggle
 * @param {boolean}      [options.showWhitespace=false] - Show whitespace characters (spaces as dots, tabs as arrows)
 * @param {Compartment}  [options.virtualColumnsCompartment] - Compartment for virtual columns toggle
 * @param {boolean}      [options.virtualColumns=true] - Enable virtual column cursor behavior
 * @param {Compartment}  [options.indentUnitCompartment] - Compartment for indent string (tab/spaces)
 * @param {string}       [options.initialIndentString='\t'] - Initial indent string (tab or spaces)
 * @param {number}       [options.indentUnitValue=1] - Initial indent unit (number for language auto-indent)
 * @returns {Extension[]}
 */
export function buildEditorExtensions(options = {}) {
  const {
    language = 'sql',
    readOnlyCompartment,
    readOnly = true,
    fontSize = 14,
    fontFamily = '"Vanadium Mono", var(--font-mono, monospace)',
    onUpdate,
    lineNumbersEnabled = true,
    onEscape,
    onSave,
    bracketMatchCompartment,
    bracketMatch = true,
    wordWrapCompartment,
    wordWrap = false,
    selectionHighlightCompartment,
    selectionHighlight = false,
    commentContinuationCompartment,
    commentContinuation = false,
    whitespaceCompartment,
    showWhitespace = false,
    virtualColumnsCompartment,
    virtualColumns: enableVirtualColumns = true,
    indentUnitCompartment,
    initialIndentString = '\t',
  } = options;

   const langCssVar = `var(--edit-lang-${language}, var(--edit-lang-default))`;

   const extensions = [];

   // 1) Line numbers with 4-digit zero-padded format
   if (lineNumbersEnabled) {
     extensions.push(
       lineNumbers({ formatNumber: (n) => String(n).padStart(4, '0') }),
     );
   }

   // 2) Code folding — gutter markers + keyboard shortcuts
   extensions.push(
     foldGutter({
       openText: '\u25BC',   // ▼ (down - shows when expanded to collapse)
       closedText: '\u25B6', // ▶ (right - shows when collapsed to expand)
     }),
     keymap.of(foldKeymap),
   );

   // 3) Visual chrome
    extensions.push(
      highlightActiveLineGutter(),
      highlightSpecialChars(),
      drawSelection(),
      highlightActiveLine(),
      indentOnInput(),
    );

    // 4) Tabs become the indent string when that string is spaces
    extensions.push(indentTabFilter());

   // 4) History + keymaps
   const customKeymap = [];

   // Add Escape key handler for canceling edit mode
   if (onEscape) {
     customKeymap.push({
       key: 'Escape',
       run: () => {
         onEscape();
         return true; // Prevent default CodeMirror behavior
       },
     });
   }

   // Add Ctrl+Enter handler for saving
   if (onSave) {
     customKeymap.push({
       key: 'Ctrl-Enter',
       run: () => {
         onSave();
         return true; // Prevent default CodeMirror behavior
       },
     });
   }

   customKeymap.push(...indentKeymapBindings());

   extensions.push(
     history(),
     keymap.of([...customKeymap, ...defaultKeymap, ...historyKeymap]),
   );

   // 5) Language
   extensions.push(getLanguageExtension(language));

   // 6) Theme (oneDark as base, then our per-language overrides)
   extensions.push(oneDark);

   extensions.push(
     EditorView.theme({
       '&': {
         height: '100%',
         fontSize: `${fontSize}px`,
         background: langCssVar,
       },
       '.cm-scroller': {
         overflow: 'auto',
         fontFamily,
       },
       '.cm-content': {
         fontFamily,
         caretColor: 'var(--accent-primary, #5C6BC0)',
       },
       '.cm-gutters': {
         background: 'var(--edit-gutter-bg, var(--bg-tertiary))',
         borderRight: '1px solid var(--border-color)',
         fontFamily,
         transition: 'background var(--transition-duration, 350ms) ease',
       },
       '.cm-lineNumbers .cm-gutterElement': {
         minWidth: '3.5ch',
         paddingLeft: '4px',
         paddingRight: '8px',
         color: 'var(--text-secondary)',
       },
       // Fold gutter markers
       '.cm-foldGutter .cm-gutterElement:hover': {
         color: 'var(--text-primary)',
       },
     }),
   );

   // 6.5) Indent string (tab or spaces) - configurable
   if (indentUnitCompartment) {
     extensions.push(indentUnitCompartment.of(indentStringFacet.of(initialIndentString)));
   } else {
     extensions.push(indentStringFacet.of(initialIndentString));
   }

   // 7) Readonly compartment
   if (readOnlyCompartment) {
     extensions.push(
       readOnlyCompartment.of(EditorState.readOnly.of(readOnly)),
     );
   }

   // 8) Bracket matching compartment
   if (bracketMatchCompartment) {
     extensions.push(
       bracketMatchCompartment.of(bracketMatch ? bracketMatching() : []),
     );
   }

   // 9) Word wrap compartment
   if (wordWrapCompartment) {
     extensions.push(
       wordWrapCompartment.of(wordWrap ? EditorView.lineWrapping : []),
     );
   }

   // 10) Whitespace rendering compartment
   if (whitespaceCompartment) {
     extensions.push(
       whitespaceCompartment.of(showWhitespace ? [highlightWhitespace(), newlinePlugin] : []),
     );
   }

   // 11) Virtual columns. The compartment owns the extension when it is present.
   if (virtualColumnsCompartment) {
     extensions.push(
       virtualColumnsCompartment.of(enableVirtualColumns ? virtualColumns() : []),
     );
   } else if (enableVirtualColumns) {
     extensions.push(...virtualColumns());
   }

   // 13) Selection highlight compartment
   if (selectionHighlightCompartment) {
     extensions.push(
       selectionHighlightCompartment.of(selectionHighlight ? highlightSelectionMatches() : []),
     );
   }

   // 14) Comment continuation compartment
   if (commentContinuationCompartment) {
     const commentKeymap = commentContinuation ? [
       { key: "Mod-/", run: toggleLineComment },
       { key: "Shift-Mod-a", run: toggleBlockComment },
     ] : [];
     extensions.push(
       commentContinuationCompartment.of(keymap.of(commentKeymap)),
     );
   }

   // 13) Update listener (for dirty tracking, etc.)
   if (onUpdate) {
     extensions.push(EditorView.updateListener.of(onUpdate));
   }

   // 15) Custom scrollbars
   extensions.push(customScrollbars());

    return extensions;
  }

  // ── Editor State Helpers ──────────────────────────────────────────────────

/**
 * Toggle a CodeMirror editor between readonly and editable.
 *
 * Handles:
 *   - Compartment reconfiguration (CM6 readOnly state)
 *   - contentEditable toggle on .cm-content DOM element
 *   - CSS class for visual styling (gutter color change)
 *
 * @param {EditorView}  view          - The CM6 EditorView
 * @param {Compartment} compartment   - The readonly compartment
 * @param {boolean}     editable      - true = editable, false = readonly
 * @param {HTMLElement}  [container]   - Optional container element for CSS class toggling
 */
export function setEditorEditable(view, compartment, editable, container) {
  if (!view || !compartment) return;

  // 1) Reconfigure the readonly compartment
  view.dispatch({
    effects: compartment.reconfigure(EditorState.readOnly.of(!editable)),
  });

  // 2) Toggle contentEditable on .cm-content
  const contentEl = view.dom.querySelector('.cm-content');
  if (contentEl) contentEl.contentEditable = editable ? 'true' : 'false';

  // 3) Toggle CSS classes on the container (or the editor DOM)
  const target = container || view.dom.parentElement;
  if (target) {
    target.classList.toggle(EDIT_MODE_CLASS, editable);
    target.classList.toggle(READONLY_CLASS, !editable);
  }
}

// ── Programmatic Content (No History) ────────────────────────────────────

/**
 * Replace the full content of a CodeMirror editor WITHOUT adding to
 * the undo history.  Use this for programmatic content loads (row
 * selection, cancel restore) so that undo only covers user edits.
 *
 * @param {EditorView} view     - The CodeMirror EditorView
 * @param {string}     content  - New document content
 */
export function setEditorContentNoHistory(view, content) {
  if (!view) return;
  view.dispatch({
    changes: { from: 0, to: view.state.doc.length, insert: content },
    annotations: Transaction.addToHistory.of(false),
  });
}

// ── Undo/Redo Button State ───────────────────────────────────────────────

/**
 * Update the enabled/disabled state of undo/redo toolbar buttons based on
 * the active editor's history depth and whether the manager is in edit mode.
 *
 * This is the shared implementation used by all managers with CodeMirror
 * editors and undo/redo toolbar buttons.  Call it from:
 *   - Each editor's `onUpdate` listener (after every transaction)
 *   - `editHelper.onAfterEditModeChange` (entering/exiting edit mode)
 *   - Tab switching (the active editor may have a different history)
 *
 * @param {Object} options
 * @param {HTMLElement}   options.undoBtn   - The undo button element
 * @param {HTMLElement}   options.redoBtn   - The redo button element
 * @param {EditorView|null} options.view    - The currently active CodeMirror EditorView (null = no editor)
 * @param {boolean}       options.isEditing - Whether the manager is in edit mode
 */
export function updateUndoRedoButtons({ undoBtn, redoBtn, view, isEditing }) {
  if (!undoBtn || !redoBtn) return;

  if (!isEditing || !view) {
    undoBtn.disabled = true;
    redoBtn.disabled = true;
    return;
  }

  undoBtn.disabled = undoDepth(view.state) === 0;
  redoBtn.disabled = redoDepth(view.state) === 0;
}

// ── Word Wrap Compartment ─────────────────────────────────────────────

/**
 * Create a Compartment for word wrap state.
 * @returns {Compartment}
 */
export function createWordWrapCompartment() {
  return new Compartment();
}

/**
 * Toggle word wrap on a CodeMirror editor.
 * @param {EditorView} view - The EditorView
 * @param {Compartment} compartment - Word wrap compartment
 * @param {boolean} enabled - Whether to enable word wrap
 */
export function toggleWordWrap(view, compartment, enabled) {
  if (!view || !compartment) return;
  view.dispatch({
    effects: compartment.reconfigure(enabled ? EditorView.lineWrapping : []),
  });
  const container = view.dom.parentElement;
  if (container) {
    container.classList.toggle(WORD_WRAP_CLASS, enabled);
  }
}

// ── Bracket Matching Compartment ─────────────────────────────────────────

/**
 * Create a Compartment for bracket matching state.
 * @returns {Compartment}
 */
export function createBracketMatchCompartment() {
  return new Compartment();
}

/**
 * Toggle bracket matching on a CodeMirror editor.
 * @param {EditorView} view - The EditorView
 * @param {Compartment} compartment - Bracket match compartment
 * @param {boolean} enabled - Whether to enable bracket matching
 */
export function toggleBracketMatch(view, compartment, enabled) {
  if (!view || !compartment) return;
  view.dispatch({
    effects: compartment.reconfigure(enabled ? bracketMatching() : []),
  });
  const container = view.dom.parentElement;
  if (container) {
    container.classList.toggle(BRACKET_MATCH_CLASS, enabled);
  }
}






