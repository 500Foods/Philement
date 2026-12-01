/**
 * Suppress vendor CSS parsing warnings that flood the console
 * These come from Tabulator, CodeMirror, etc. dynamically injecting CSS
 */
(function() {
  const originalConsoleError = console.error;
  const cssWarningPattern = /Error in parsing value for '(text-align|min-height)'\. Declaration dropped\./;

  console.error = function(...args) {
    if (args.length > 0 && typeof args[0] === 'string' && cssWarningPattern.test(args[0])) {
      return;
    }
    originalConsoleError.apply(console, args);
  };
})();

/**
 * Monkey-patch CSSStyleDeclaration to intercept invalid values at the source
 * This prevents the browser's CSS parser from ever seeing invalid values
 */
(function() {
  const INVALID_VALUES = new Set(['', 'null', 'undefined', 'NaN', 'inherit', 'initial']);
  const PROBLEMATIC_PROPS = ['text-align', 'min-height'];

  function isInvalidValue(value) {
    if (value == null) return true;
    const str = String(value).trim();
    return str === '' || INVALID_VALUES.has(str.toLowerCase());
  }

  // Patch setProperty
  const originalSetProperty = CSSStyleDeclaration.prototype.setProperty;
  CSSStyleDeclaration.prototype.setProperty = function(property, value, priority) {
    const propLower = property.toLowerCase();
    if (PROBLEMATIC_PROPS.includes(propLower) && isInvalidValue(value)) {
      return;
    }
    return originalSetProperty.call(this, property, value, priority);
  };

  // Patch cssText setter
  const cssTextDescriptor = Object.getOwnPropertyDescriptor(CSSStyleDeclaration.prototype, 'cssText');
  if (cssTextDescriptor && cssTextDescriptor.set) {
    const originalCssTextSetter = cssTextDescriptor.set;
    Object.defineProperty(CSSStyleDeclaration.prototype, 'cssText', {
      set: function(value) {
        if (typeof value === 'string') {
          let filtered = value;
          PROBLEMATIC_PROPS.forEach(prop => {
            const regex = new RegExp(`${prop}\\s*:\\s*[^;]*(?:;|$)`, 'gi');
            filtered = filtered.replace(regex, (match) => {
              const val = match.split(':')[1]?.replace(';', '').trim();
              return isInvalidValue(val) ? '' : match;
            });
          });
          originalCssTextSetter.call(this, filtered);
         }
         originalCssTextSetter.call(this, value);
      },
      get: cssTextDescriptor.get,
      configurable: true,
    });
  }

  // Patch individual property setters for camelCase properties
  const CAMEL_PROPS = { 'textAlign': 'text-align', 'minHeight': 'min-height' };
  Object.entries(CAMEL_PROPS).forEach(([camel, _kebab]) => {
    const descriptor = Object.getOwnPropertyDescriptor(CSSStyleDeclaration.prototype, camel);
    if (descriptor && descriptor.set) {
      const originalSetter = descriptor.set;
      Object.defineProperty(CSSStyleDeclaration.prototype, camel, {
        set: function(value) {
          if (isInvalidValue(value)) return;
          originalSetter.call(this, value);
        },
        get: descriptor.get,
        configurable: true,
      });
    }
  });

  // Patch insertRule on CSSStyleSheet
  const originalInsertRule = CSSStyleSheet.prototype.insertRule;
  CSSStyleSheet.prototype.insertRule = function(rule, index) {
    let filtered = rule;
    PROBLEMATIC_PROPS.forEach(prop => {
      const regex = new RegExp(`${prop}\\s*:\\s*[^;{}]*`, 'gi');
      filtered = filtered.replace(regex, (match) => {
        const val = match.split(':')[1]?.trim();
        return isInvalidValue(val) ? `${prop}: initial` : match;
      });
    });
    return originalInsertRule.call(this, filtered, index);
  };

  // Patch appendRule
  if (CSSStyleSheet.prototype.appendRule) {
    const originalAppendRule = CSSStyleSheet.prototype.appendRule;
    CSSStyleSheet.prototype.appendRule = function(rule) {
      let filtered = rule;
      PROBLEMATIC_PROPS.forEach(prop => {
        const regex = new RegExp(`${prop}\\s*:\\s*[^;{}]*`, 'gi');
        filtered = filtered.replace(regex, (match) => {
          const val = match.split(':')[1]?.trim();
          return isInvalidValue(val) ? `${prop}: initial` : match;
        });
      });
      return originalAppendRule.call(this, filtered);
    };
  }

  // Patch innerHTML setter on HTMLStyleElement
  const styleInnerHTMLDescriptor = Object.getOwnPropertyDescriptor(Element.prototype, 'innerHTML');
  if (styleInnerHTMLDescriptor && styleInnerHTMLDescriptor.set) {
    const originalInnerHTMLSetter = styleInnerHTMLDescriptor.set;
    Object.defineProperty(HTMLStyleElement.prototype, 'innerHTML', {
      set: function(value) {
        if (typeof value === 'string') {
          let filtered = value;
          PROBLEMATIC_PROPS.forEach(prop => {
            const regex = new RegExp(`${prop}\\s*:\\s*[^;{}]*`, 'gi');
            filtered = filtered.replace(regex, (match) => {
              const val = match.split(':')[1]?.trim();
              return isInvalidValue(val) ? `${prop}: initial` : match;
            });
          });
          originalInnerHTMLSetter.call(this, filtered);
         }
         originalInnerHTMLSetter.call(this, value);
      },
      get: function() {
        return styleInnerHTMLDescriptor.get.call(this);
      },
      configurable: true,
    });
  }

  // Patch textContent setter on HTMLStyleElement
  const textContentDescriptor = Object.getOwnPropertyDescriptor(Node.prototype, 'textContent');
  if (textContentDescriptor && textContentDescriptor.set) {
    const originalTextContentSetter = textContentDescriptor.set;
    Object.defineProperty(HTMLStyleElement.prototype, 'textContent', {
      set: function(value) {
        if (typeof value === 'string' && this instanceof HTMLStyleElement) {
          let filtered = value;
          PROBLEMATIC_PROPS.forEach(prop => {
            const regex = new RegExp(`${prop}\\s*:\\s*[^;{}]*`, 'gi');
            filtered = filtered.replace(regex, (match) => {
              const val = match.split(':')[1]?.trim();
              return isInvalidValue(val) ? `${prop}: initial` : match;
            });
          });
          originalTextContentSetter.call(this, filtered);
         }
         originalTextContentSetter.call(this, value);
      },
      get: function() {
        return textContentDescriptor.get.call(this);
      },
      configurable: true,
    });
  }
})();
