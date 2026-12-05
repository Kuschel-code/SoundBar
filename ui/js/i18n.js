// Interface translations (docs/i18n.md). The engine resolves the fallback chain and sends one merged
// catalog; this module formats placeholders and picks plural forms with the same CLDR families as C++.

let strings = {};
let rule = 'one';
let language = 'en';
let rtl = false;
let languages = [];

export function pluralCategory(family, n) {
  const n10 = n % 10, n100 = n % 100, teen = n100 >= 12 && n100 <= 14;
  switch (family) {
    case 'other': return 'other';
    case 'one': return n === 1 ? 'one' : 'other';
    case 'zero_one': return n <= 1 ? 'one' : 'other';
    case 'filipino': return (n10 === 4 || n10 === 6 || n10 === 9) ? 'other' : 'one';
    case 'east_slavic':
      if (n10 === 1 && n100 !== 11) return 'one';
      if (n10 >= 2 && n10 <= 4 && !teen) return 'few';
      return 'many';
    case 'polish':
      if (n === 1) return 'one';
      if (n10 >= 2 && n10 <= 4 && !teen) return 'few';
      return 'many';
    case 'arabic':
      if (n === 0) return 'zero';
      if (n === 1) return 'one';
      if (n === 2) return 'two';
      if (n100 >= 3 && n100 <= 10) return 'few';
      if (n100 >= 11) return 'many';
      return 'other';
    default: return 'other';
  }
}

export function format(text, args = {}) {
  return String(text).replace(/\{([a-z_][a-z0-9_]*)\}/g, (m, k) => (k in args ? String(args[k]) : m));
}

export function setCatalog(data) {
  strings = data.strings || {};
  rule = data.plural || 'one';
  language = data.language || 'en';
  rtl = !!data.rtl;
  languages = data.languages || [];
  document.documentElement.lang = language;
  document.documentElement.dir = rtl ? 'rtl' : 'ltr';
}

export function t(key, args) {
  const v = strings[key];
  if (v === undefined) return fallbackLabel(key);
  if (typeof v === 'object') return format(v.other ?? Object.values(v)[0], args);
  return format(v, args);
}

export function tp(key, n, args = {}) {
  const v = strings[key];
  const all = { n, ...args };
  if (v === undefined) return fallbackLabel(key);
  if (typeof v === 'string') return format(v, all);
  const cat = pluralCategory(rule, n);
  return format(v[cat] ?? v.other, all);
}

// Parameter labels: "param.strip[].gain" for "strip[3].gain".
export function paramLabel(key) {
  return t('param.' + key.replace(/\[\d+\]/g, '[]'));
}

export function enumLabel(key, value) {
  return t('enum.' + key.replace(/\[\d+\]/g, '[]') + '.' + value);
}

function fallbackLabel(key) {
  const last = key.split('.').pop();
  return last.replace(/_/g, ' ');
}

export const currentLanguage = () => language;
export const isRtl = () => rtl;
export const availableLanguages = () => languages;
export const hasKey = (key) => key in strings;
