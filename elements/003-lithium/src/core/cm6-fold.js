/**
 * Fold helpers. Fold All asks `foldable` per syntax node and per line.
 * A fold service is defined on the line extent, which a token walk misses.
 * @module core/cm6-fold
 */

import {
  EditorState,
  foldAll,
  unfoldAll,
  foldCode,
  unfoldCode,
  foldEffect,
  foldable,
  syntaxTree,
} from './codemirror.js';

function addFold(effects, seen, fold) {
  if (!fold) return;
  const key = `${fold.from}:${fold.to}`;
  if (seen.has(key)) return;
  seen.add(key);
  effects.push(foldEffect.of(fold));
}

/**
 * Collapse every foldable region, including nested ones.
 * @param {import('@codemirror/view').EditorView} view
 */
export function foldAllInEditor(view) {
  if (!view) return;

  const { state } = view;
  const effects = [];
  const seen = new Set();

  syntaxTree(state).iterate({
    enter(node) {
      addFold(effects, seen, foldable(state, node.from, node.to));
    },
  });

  for (let n = 1; n <= state.doc.lines; n++) {
    const line = state.doc.line(n);
    addFold(effects, seen, foldable(state, line.from, line.to));
  }

  if (effects.length) {
    view.dispatch({ effects });
  }
}

/**
 * Expand all folded regions.
 * @param {import('@codemirror/view').EditorView} view
 */
export function unfoldAllInEditor(view) {
  if (!view) return;
  unfoldAll(view);
}

/**
 * Foldable regions with nesting depth.
 * @param {import('@codemirror/view').EditorView} view
 * @returns {Array<{from: number, to: number, depth: number}>}
 */
function getFoldableRegions(view) {
  if (!view) return [];

  const regions = [];
  const { state } = view;
  const tree = syntaxTree(state);

  tree.iterate({
    enter(node) {
      const foldRange = view.state.languageDataAt('foldRange', node.from)[0];

      if (foldRange) {
        const range = foldRange(state, node.from, node.to);
        if (range) {
          regions.push({
            from: range.from,
            to: range.to,
            depth: 0,
          });
        }
      }
    },
  });

  regions.forEach((region) => {
    region.depth = regions.filter(
      (r) => r.from < region.from && r.to > region.to,
    ).length;
  });

  return regions;
}

/**
 * Fold regions deeper than `targetLevel`.
 * Level 0 folds everything. Level 1 leaves the first level open.
 * @param {import('@codemirror/view').EditorView} view
 * @param {number} [targetLevel=1]
 */
export function foldToLevel(view, targetLevel = 1) {
  if (!view) return;

  unfoldAll(view);

  const regions = getFoldableRegions(view);
  if (regions.length === 0) return;

  regions.forEach((region) => {
    if (region.depth >= targetLevel) {
      foldCode(view, region.from);
    }
  });
}

/**
 * Collapse every top-level foldable range.
 * @param {import('@codemirror/view').EditorView} view
 */
export function foldAllRegions(view) {
  if (!view) return;
  foldAll(view);
}

/**
 * Unfold every folded range.
 * @param {import('@codemirror/view').EditorView} view
 */
export function unfoldAllRegions(view) {
  if (!view) return;
  unfoldAll(view);
}

/**
 * Expand only the outermost folded regions.
 * @param {import('@codemirror/view').EditorView} view
 */
export function unfoldOneLevel(view) {
  if (!view) return;

  const { state } = view;
  const foldedRanges = [];

  state.facet(EditorState.folded).forEach((range) => {
    foldedRanges.push({ from: range.from, to: range.to });
  });

  if (foldedRanges.length === 0) return;

  const outermostFolds = foldedRanges.filter((range) => {
    return !foldedRanges.some(
      (other) => other.from < range.from && other.to > range.to,
    );
  });

  outermostFolds.forEach((range) => {
    unfoldCode(view, range.from);
  });
}
