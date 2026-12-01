/**
 * Newline marker drawn when whitespace rendering is on.
 * @module core/cm6-newline
 */

import { ViewPlugin, Decoration, WidgetType } from './codemirror.js';

class NewlineWidget extends WidgetType {
  toDOM() {
    const span = document.createElement('span');
    span.textContent = '¶';
    span.className = 'cm-newline-marker';
    return span;
  }
}

export const newlinePlugin = ViewPlugin.fromClass(class {
  decorations = Decoration.none;

  update(update) {
    this.decorations = this.compute(update.view);
  }

  compute(view) {
    const decorations = [];
    for (let i = 1; i <= view.state.doc.lines; i++) {
      const line = view.state.doc.line(i);
      if (i < view.state.doc.lines) {
        decorations.push(
          Decoration.widget({
            widget: new NewlineWidget(),
            block: false,
          }).range(line.to, line.to),
        );
      }
    }
    return Decoration.set(decorations);
  }
}, {
  decorations: (v) => v.decorations,
});
