/**
 * Centralized CodeMirror 6 Module
 *
 * This module provides a single source of truth for all CodeMirror imports.
 * By importing all CodeMirror modules here and re-exporting them, we ensure
 * that all managers use the same module instances, preventing the
 * "multiple instances of @codemirror/state" error.
 *
 * Usage:
 *   import { EditorState, EditorView, ... } from '../core/codemirror.js';
 */

// State module
export {
  EditorState,
  Compartment,
  StateEffect,
  StateField,
  Transaction,
  Text,
  EditorSelection,
  Facet,
} from '@codemirror/state';

// View module
export {
  EditorView,
  ViewPlugin,
  Decoration,
  WidgetType,
  keymap,
  lineNumbers,
  highlightActiveLineGutter,
  highlightSpecialChars,
  drawSelection,
  highlightActiveLine,
  rectangularSelection,
  crosshairCursor,
  placeholder,
  highlightWhitespace
} from '@codemirror/view';

// Commands module
export {
  defaultKeymap,
  history,
  historyKeymap,
  indentWithTab,
  undo,
  redo,
  redoDepth,
  undoDepth,
  historyField
} from '@codemirror/commands';

// Language support (folding, bracket matching, etc.)
export {
  foldGutter,
  foldAll,
  unfoldAll,
  foldCode,
  unfoldCode,
  foldEffect,
  foldable,
  foldKeymap,
  syntaxHighlighting,
  indentOnInput,
  bracketMatching,
  defaultHighlightStyle,
  syntaxTree,
  indentUnit,
} from '@codemirror/language';



// Comment support
export {
  toggleComment,
  toggleLineComment,
  toggleBlockComment,
  commentKeymap,
  lineComment,
  blockComment,
} from '@codemirror/comment';

// Search and selection
export {
  highlightSelectionMatches,
} from '@codemirror/search';

// Language modules
export { sql } from '@codemirror/lang-sql';
export { json } from '@codemirror/lang-json';
export { css } from '@codemirror/lang-css';
export { markdown } from '@codemirror/lang-markdown';
export { javascript } from '@codemirror/lang-javascript';
export { html } from '@codemirror/lang-html';

export { lua, luaFoldRanges } from './lua-mode.js';

// Theme
export { oneDark } from '@codemirror/theme-one-dark';
