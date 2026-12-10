// Page language: Chinese (zh) or English (en).
//
// Chinese stays the primary text in the sources; English sits next to it:
//   L('未连接', 'Not connected')         a string in the current language, for text that is
//                                        re-rendered anyway (the dashboard redraws 10x a second)
//   bi(el, '上锁', 'Disarm')             sets an element's text and remembers both versions, so
//                                        switching the language later updates it in place
//   <h2 data-en="Power">电源</h2>        the same for static HTML; also data-en-html (markup) and
//                                        data-en-placeholder / -title / -aria-label / -content
// The choice is ?lang=en|zh, else the last choice on this computer, else the browser language.

const KEY = 'flapfc.lang';
const ATTRS = ['placeholder', 'title', 'aria-label', 'content'];
const listeners = [];

function initial() {
  const q = new URLSearchParams(location.search).get('lang');
  if (q === 'en' || q === 'zh') return q;
  try {
    const s = localStorage.getItem(KEY);
    if (s === 'en' || s === 'zh') return s;
  } catch (e) { /* storage blocked */ }
  const langs = navigator.languages && navigator.languages.length ? navigator.languages : [navigator.language || ''];
  return langs.some((l) => /^zh\b/i.test(l)) ? 'zh' : 'en';
}

export let lang = initial();

export function L(zh, en) {
  return lang === 'en' ? en : zh;
}

export function bi(el, zh, en) {
  el.dataset.zh = zh;
  el.dataset.en = en;
  const text = L(zh, en);
  if (el.textContent !== text) el.textContent = text;
}

export function onLang(fn) {
  listeners.push(fn);
}

// Remember the Chinese text of the static HTML before anything is switched.
function capture() {
  for (const el of document.querySelectorAll('[data-en]')) {
    if (el.dataset.zh === undefined) el.dataset.zh = el.textContent;
  }
  for (const el of document.querySelectorAll('[data-en-html]')) {
    if (el.dataset.zhHtml === undefined) el.dataset.zhHtml = el.innerHTML;
  }
  for (const a of ATTRS) {
    for (const el of document.querySelectorAll(`[data-en-${a}]`)) {
      if (el.getAttribute(`data-zh-${a}`) === null) el.setAttribute(`data-zh-${a}`, el.getAttribute(a) || '');
    }
  }
}

function apply() {
  document.documentElement.lang = L('zh-CN', 'en');
  for (const el of document.querySelectorAll('[data-en]')) {
    const text = L(el.dataset.zh, el.dataset.en);
    if (el.textContent !== text) el.textContent = text;
  }
  for (const el of document.querySelectorAll('[data-en-html]')) {
    el.innerHTML = L(el.dataset.zhHtml, el.dataset.enHtml);
  }
  for (const a of ATTRS) {
    for (const el of document.querySelectorAll(`[data-en-${a}]`)) {
      el.setAttribute(a, L(el.getAttribute(`data-zh-${a}`), el.getAttribute(`data-en-${a}`)));
    }
  }
}

export function setLang(next) {
  if (next !== 'en' && next !== 'zh') return;
  lang = next;
  try { localStorage.setItem(KEY, next); } catch (e) { /* storage blocked */ }
  apply();
  for (const fn of listeners) fn(lang);
}

// The header button shows the language it switches to.
export function initLangButton(btn) {
  const label = () => { btn.textContent = lang === 'en' ? '中文' : 'English'; btn.lang = lang === 'en' ? 'zh-CN' : 'en'; };
  btn.addEventListener('click', () => { setLang(lang === 'en' ? 'zh' : 'en'); label(); });
  label();
}

capture();
apply();
