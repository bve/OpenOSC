// Self-check for the interface languages (src/i18n). The English text is the key, so this fails on
//  * a t('…') text that is not a plain string literal (a script could not list it),
//  * a dictionary entry whose key is no longer in the source (a typo, or a text that has changed),
//  * an entry with an empty translation, or one that uses other {placeholders} than its key, and
//  * a t('…', {…}) call whose values do not cover the {placeholders} of its text.
// It lists the texts a language has no entry for, as a count: a missing entry shows English, not an error.
// Run: `npm run check`.
import assert from 'node:assert/strict';
import { readFileSync, readdirSync } from 'node:fs';
import { join } from 'node:path';
import { LANGUAGES, type Dictionary } from '../src/i18n/index.ts';
import { de } from '../src/i18n/de.ts';
import { es } from '../src/i18n/es.ts';
import { fr } from '../src/i18n/fr.ts';
import { ru } from '../src/i18n/ru.ts';
import { uk } from '../src/i18n/uk.ts';
import { it } from '../src/i18n/it.ts';
import { zhCN } from '../src/i18n/zh-CN.ts';
import { check, passed } from './fake-device.mts';

const dictionaries: Record<string, Dictionary> = { de, es, fr, it, ru, uk, 'zh-CN': zhCN };
assert.deepEqual(Object.keys(dictionaries).sort(), LANGUAGES.filter((l) => l.id !== 'en').map((l) => l.id).sort());
check();

const files = (dir: string): string[] => readdirSync(dir, { withFileTypes: true }).flatMap((e) =>
  e.isDirectory() ? (e.name === 'i18n' ? [] : files(join(dir, e.name))) : /\.tsx?$/.test(e.name) && !e.name.endsWith('.d.ts') ? [join(dir, e.name)] : []);

const placeholders = (s: string) => [...s.matchAll(/\{(\w+)\}/g)].map((m) => m[1]).sort();
const literal = /(?<![\w.$])t\(\s*(?:'((?:[^'\\]|\\.)*)'|"((?:[^"\\]|\\.)*)")/g;
const unquote = (s: string) => s.replace(/\\(['"\\])/g, '$1').replace(/\\n/g, '\n');

const keys = new Set<string>();
const sources: string[] = [];
for (const file of files('src')) {
  const source = readFileSync(file, 'utf8');
  sources.push(source);
  for (const m of source.matchAll(literal)) {
    const text = unquote(m[1] ?? m[2]);
    keys.add(text);
    // A text with {placeholders} must be given values; when they are written inline, all of them must be there.
    const tail = source.slice(m.index! + m[0].length, m.index! + m[0].length + 300);
    const names = placeholders(text);
    if (names.length) {
      const viaRich = /rich\(\s*$/.test(source.slice(0, m.index)) && /^\s*\)\s*,/.test(tail); // rich(t('…'), {slots}) in App.tsx
      assert.ok(/^\s*,/.test(tail) || viaRich, `${file}: t('${text}') has placeholders but gets no values`);
      const open = /^\s*,\s*\{/.exec(tail);
      if (open) {
        let depth = 1, end = open[0].length;
        for (; end < tail.length && depth; end++) depth += tail[end] === '{' ? 1 : tail[end] === '}' ? -1 : 0;
        const inline = tail.slice(open[0].length, end - 1);
        for (const name of names) assert.ok(new RegExp(`(?:^|[,{\\s])${name}\\s*(?::|,|$)`).test(inline), `${file}: t('${text}') gets no value for {${name}}`);
      }
    }
    check();
  }
  // t(`…`) and t(variable) would hide a text from this check and from translators.
  for (const m of source.matchAll(/(?<![\w.$])t\(\s*([`A-Za-z_])/g)) {
    if (m[1] === '`' || !/^t\(\s*[A-Za-z_]/.test(m[0])) assert.fail(`${file}: t(${m[1]}…) is not a plain string literal`);
  }
}

for (const [language, dictionary] of Object.entries(dictionaries)) {
  for (const [key, translation] of Object.entries(dictionary)) {
    assert.ok(keys.has(key) || sources.some((src) => src.includes(key) || src.includes(key.replace(/'/g, "\\'"))), `${language}: "${key}" is not in the source`);
    assert.ok(translation.trim() !== '', `${language}: "${key}" has no translation`);
    assert.deepEqual(placeholders(translation), placeholders(key), `${language}: "${key}" uses other placeholders`);
    check();
  }
  const missing = [...keys].filter((k) => !(k in dictionary)).length;
  console.log(`i18n ${language}: ${keys.size - missing} of ${keys.size} texts translated`);
}
passed('i18n');
