/**
 * Indent string facet, tab-to-spaces filter, and Tab / Enter keys.
 * @module core/cm6-indent
 */

import { EditorState, Facet } from './codemirror.js';

/** Facet storing the indent string (a tab or a run of spaces). */
export const indentStringFacet = Facet.define({
  combine: (values) => values[0] || '\t',
});

/**
 * When the indent string is spaces, replace inserted tab characters with it.
 * A tab indent string leaves tab characters alone.
 * @returns {import('@codemirror/state').Extension}
 */
export function indentTabFilter() {
  return EditorState.transactionFilter.of((tr) => {
    if (!tr.docChanged) return tr;
    const indentString = tr.startState.facet(indentStringFacet);
    if (indentString === '\t') return tr;

    let hasTab = false;
    tr.changes.iterChanges((_fromA, _toA, _fromB, _toB, inserted) => {
      const text = inserted.sliceString(0, inserted.length, '\n');
      if (text.includes('\t')) hasTab = true;
    });
    if (!hasTab) return tr;

    const newChanges = [];
    tr.changes.iterChanges((fromA, toA, _fromB, _toB, inserted) => {
      const text = inserted.sliceString(0, inserted.length, '\n');
      const replaced = text.replace(/\t/g, indentString);
      newChanges.push({ from: fromA, to: toA, insert: replaced });
    });

    return [tr.startState.update({
      changes: newChanges,
      selection: tr.selection,
      effects: tr.effects,
      annotations: tr.annotations,
    })];
  });
}

function insertIndent(view) {
  if (view.state.readOnly) return true;

  const currentIndent = view.state.facet(indentStringFacet);
  const changes = [];
  const { state } = view;

  state.selection.ranges.forEach((range) => {
    if (range.empty) {
      changes.push({ from: range.from, to: range.to, insert: currentIndent });
    } else {
      const fromLine = state.doc.lineAt(range.from).number;
      const toLine = state.doc.lineAt(range.to).number;
      for (let lineNo = fromLine; lineNo <= toLine; lineNo++) {
        const line = state.doc.line(lineNo);
        changes.push({ from: line.from, to: line.from, insert: currentIndent });
      }
    }
  });

  view.dispatch({ changes });
  return true;
}

function insertNewlineWithIndent(view) {
  if (view.state.readOnly) return false;

  const currentIndent = view.state.facet(indentStringFacet);
  const changes = [];
  view.state.selection.ranges.forEach((range) => {
    changes.push({ from: range.from, to: range.to, insert: `\n${currentIndent}` });
  });

  view.dispatch({ changes });
  return true;
}

/** Tab inserts the indent string. Enter inserts a newline plus that string. */
export function indentKeymapBindings() {
  return [
    { key: 'Tab', run: insertIndent },
    { key: 'Enter', run: insertNewlineWithIndent },
  ];
}
