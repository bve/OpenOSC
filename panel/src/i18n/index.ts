// Interface languages. The source text is English and doubles as the key: t('Connect') returns the English
// text unless the chosen language has an entry for it, so a missing translation shows English, never a blank.
// {name} in a text is replaced from `values`. Add a language by adding a file next to this one, an entry in
// DICTIONARIES and one in LANGUAGES.
import { useSyncExternalStore } from 'react';
import { de } from './de';
import { es } from './es';
import { fr } from './fr';
import { it } from './it';
import { ru } from './ru';
import { uk } from './uk';
import { zhCN } from './zh-CN';

export type Dictionary = Readonly<Record<string, string>>;

export const LANGUAGES = [
  { id: 'en', name: 'English' },
  { id: 'de', name: 'Deutsch' },
  { id: 'es', name: 'Español' },
  { id: 'fr', name: 'Français' },
  { id: 'it', name: 'Italiano' },
  { id: 'ru', name: 'Русский' },
  { id: 'uk', name: 'Українська' },
  { id: 'zh-CN', name: '简体中文' },
] as const;
export type Language = (typeof LANGUAGES)[number]['id'];

const DICTIONARIES: Record<Exclude<Language, 'en'>, Dictionary> = { de, es, fr, it, ru, uk, 'zh-CN': zhCN };

const known = (id: unknown): id is Language => LANGUAGES.some((l) => l.id === id);

// The first browser language this build has ('de-AT' → 'de'), else English. Served by the Wireless Module, the
// Panel then takes the module's language (adoptModuleLanguage): the language is set once, on the module.
function initial(): Language {
  for (const tag of typeof navigator === 'undefined' ? [] : navigator.languages ?? []) {
    const full = LANGUAGES.find((l) => l.id.toLowerCase() === tag.toLowerCase());
    const base = LANGUAGES.find((l) => l.id.toLowerCase() === tag.split('-')[0].toLowerCase());
    if (full ?? base) return (full ?? base)!.id;
  }
  return 'en';
}

let current: Language = initial();
const listeners = new Set<() => void>();
if (typeof document !== 'undefined') document.documentElement.lang = current; // the self-checks run in Node

// Served by the Wireless Module (an http(s) page under /panel/), the language chosen on the module's overview page
// is the global setting. The module answers {"language":"de"}, or "" while none has been chosen; then the browser
// language stands.
const onModule = () => typeof location !== 'undefined' && /^https?:$/.test(location.protocol) && location.pathname.startsWith('/panel');

const language = () => current;

function setLanguage(id: Language) {
  if (id === current) return;
  current = id;
  if (typeof document !== 'undefined') document.documentElement.lang = id;
  listeners.forEach((l) => l());
}

export async function adoptModuleLanguage(): Promise<void> {
  if (!onModule()) return;
  try {
    const reply = await fetch('/language.json', { cache: 'no-store' });
    if (!reply.ok) return;
    const { language: id } = (await reply.json()) as { language?: unknown };
    if (known(id)) setLanguage(id);
  } catch { /* an older module has no /language.json, or it is not reachable */ }
}

export function useLanguage(): Language {
  return useSyncExternalStore((l) => { listeners.add(l); return () => listeners.delete(l); }, language);
}

export function t(text: string, values?: Readonly<Record<string, string | number>>): string {
  const entry = current === 'en' ? undefined : DICTIONARIES[current][text];
  const out = entry || text;
  return values ? out.replace(/\{(\w+)\}/g, (hit, name: string) => (name in values ? String(values[name]) : hit)) : out;
}
