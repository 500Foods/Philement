/**
 * Lua stream language for the scripting editor.
 *
 * Statement blocks fold through a fold service. Stream tokens are flat,
 * so a node prop on `keyword` cannot span `function` … `end`.
 * The hidden range starts at the end of the opening line and stops at
 * the start of the closing line, so the header stays visible.
 *
 * `for` and `while` take a `do` that is not its own block. A bare `do`
 * … `end` is. Keywords inside strings and comments are not openers.
 *
 * @module core/lua-mode
 */

import { StateField } from '@codemirror/state';
import { StreamLanguage, StringStream, foldService } from '@codemirror/language';

const luaKeywords = /\b(?:and|break|do|else|elseif|end|false|for|function|goto|if|in|local|nil|not|or|repeat|return|then|true|until|while)\b/;
const luaBuiltins = /\b(?:assert|collectgarbage|dofile|error|getmetatable|ipairs|load|loadfile|next|pairs|pcall|print|rawequal|rawget|rawlen|rawset|select|setmetatable|tonumber|tostring|type|unpack|xpcall|coroutine|debug|io|math|os|package|string|table|utf8)\b/;

function luaStartState() {
  return { longSep: null, longKind: null };
}

// `stream.match` is the method. The matched text is its return value.
// A long bracket is `[` + equals + `[`, closed by `]` + the same equals + `]`.
function consumeLongBracket(stream, state, sep, kind) {
  const close = `]${sep}]`;
  if (stream.skipTo(close)) {
    stream.match(close);
    state.longSep = null;
    state.longKind = null;
    return kind;
  }
  state.longSep = sep;
  state.longKind = kind;
  stream.skipToEnd();
  return kind;
}

function luaToken(stream, state) {
  if (state.longSep !== null) {
    return consumeLongBracket(stream, state, state.longSep, state.longKind);
  }

  if (stream.eatSpace()) return null;

  if (stream.match('--')) {
    const longOpen = stream.match(/^\[(=*)\[/);
    if (longOpen) return consumeLongBracket(stream, state, longOpen[1], 'comment');
    stream.skipToEnd();
    return 'comment';
  }

  const longOpen = stream.match(/^\[(=*)\[/);
  if (longOpen) return consumeLongBracket(stream, state, longOpen[1], 'string');

  if (stream.match(/^(?:"(?:[^"\\]|\\.)*"|'(?:[^'\\]|\\.)*')/)) {
    return 'string';
  }

  if (stream.match(/^(?:0x[0-9a-fA-F]+|\d+(?:\.\d+)?(?:[eE][+-]?\d+)?)/)) {
    return 'number';
  }

  if (stream.match(luaKeywords)) {
    return 'keyword';
  }

  if (stream.match(luaBuiltins)) {
    return 'variableName.special';
  }

  if (stream.match(/^\.{3}|==|~=|<=|>=|\.\.|[+\-*/%^#<>=~]/)) {
    return 'operator';
  }

  // Hydrogen host calls: `H.` and `H.name`. oneDark paints `namespace`.
  if (stream.match(/^H\.[A-Za-z_][A-Za-z0-9_]*/)) {
    return 'namespace';
  }
  if (stream.match(/^H\./)) {
    return 'namespace';
  }

  if (stream.match(/^[A-Za-z_][A-Za-z0-9_]*/)) {
    return 'variableName';
  }

  stream.next();
  return null;
}

function openBlock(stack, kind, lineFrom, lineTo) {
  stack.push({ kind, lineFrom, lineTo });
}

function closeTop(stack, ranges, kind, closeLineFrom) {
  const top = stack[stack.length - 1];
  if (!top || top.kind !== kind) return;
  stack.pop();
  if (closeLineFrom > top.lineTo) {
    ranges.push({
      lineFrom: top.lineFrom,
      from: top.lineTo,
      to: closeLineFrom,
    });
  }
}

/**
 * Fold ranges for Lua statement blocks.
 * `function`, `if`, `do`, `for`, and `while` close on `end`.
 * `repeat` closes on `until`. Parentheses, braces, and long strings do not fold.
 * @param {string|{toString(): string}} source
 * @returns {{lineFrom: number, from: number, to: number}[]}
 */
export function luaFoldRanges(source) {
  const text = typeof source === 'string' ? source : source.toString();
  const lines = text.split('\n');
  const stack = [];
  const ranges = [];
  const state = luaStartState();
  let pendingDo = false;
  let offset = 0;

  for (let i = 0; i < lines.length; i++) {
    const lineText = lines[i];
    const lineFrom = offset;
    const lineTo = offset + lineText.length;
    const stream = new StringStream(lineText, 4, 2);

    while (!stream.eol()) {
      const start = stream.pos;
      const style = luaToken(stream, state);
      if (stream.pos === start) break;
      if (style !== 'keyword') continue;

      const word = lineText.slice(start, stream.pos);
      if (word === 'for' || word === 'while') {
        pendingDo = true;
        openBlock(stack, 'end', lineFrom, lineTo);
      } else if (word === 'function' || word === 'if') {
        openBlock(stack, 'end', lineFrom, lineTo);
      } else if (word === 'do') {
        if (pendingDo) pendingDo = false;
        else openBlock(stack, 'end', lineFrom, lineTo);
      } else if (word === 'repeat') {
        openBlock(stack, 'until', lineFrom, lineTo);
      } else if (word === 'end') {
        closeTop(stack, ranges, 'end', lineFrom);
      } else if (word === 'until') {
        closeTop(stack, ranges, 'until', lineFrom);
      }
    }

    offset = lineTo + 1;
  }

  return ranges;
}

const luaFoldField = StateField.define({
  create(state) {
    return luaFoldRanges(state.doc);
  },
  update(value, tr) {
    return tr.docChanged ? luaFoldRanges(tr.state.doc) : value;
  },
});

function luaFoldForLine(state, lineStart, lineEnd) {
  const ranges = state.field(luaFoldField, false);
  if (!ranges) return null;
  let best = null;
  for (const range of ranges) {
    if (range.lineFrom !== lineStart || range.to <= lineEnd) continue;
    if (!best || range.to > best.to) best = range;
  }
  return best ? { from: best.from, to: best.to } : null;
}

export function lua() {
  return [
    StreamLanguage.define({
      name: 'lua',
      startState: luaStartState,
      token: luaToken,
      languageData: {
        commentTokens: { line: '--' },
        indentOnInput: /^\s*[)\]}]$/,
      },
    }),
    luaFoldField,
    foldService.of(luaFoldForLine),
  ];
}
