// Puts in the installer's words in the PC's language: the first of the display languages chosen in Windows that
// the installer has (the program sends them as "ui"; until it has, the browser's own list, which is the same), and
// English when none fits. The same rules as the launcher's (TranslationsModel::bestMatch): a language's own region
// first, then the language alone, never across scripts, so traditional Chinese stays English rather than simplified.
"use strict";
(function () {
  const english = copy(window.WORDS);
  const words = (window.WORDS_IN ||= {});
  // locales that a language stands in for, beyond its own (i18n/languages.json, "also")
  const ALSO = { pt: "pt-BR", "pt-PT": "pt-BR", zh: "zh-CN", "zh-Hans": "zh-CN", "zh-SG": "zh-CN", "zh-Hans-CN": "zh-CN", "zh-Hans-SG": "zh-CN", tl: "fil" };
  const TRADITIONAL = /^zh-(Hant|TW|HK|MO)\b/i;

  function copy(o) {
    if (Array.isArray(o)) return o.map(copy);
    if (o && typeof o === "object") return Object.fromEntries(Object.entries(o).map(([k, v]) => [k, copy(v)]));
    return o;
  }
  // a language's words over English's, key by key, so a key it does not have yet stays readable
  function over(base, mine) {
    if (!mine || typeof mine !== "object" || Array.isArray(mine) || typeof base !== "object" || Array.isArray(base)) return mine ?? base;
    const out = copy(base);
    for (const [k, v] of Object.entries(mine)) out[k] = k in base ? over(base[k], v) : v;
    return out;
  }
  function pick(tags) {
    const have = Object.keys(words);
    for (const raw of tags) {
      const tag = String(raw).replace(/_/g, "-");
      if (/^en\b/i.test(tag)) return "en";
      if (TRADITIONAL.test(tag)) continue;
      const exact = have.find((c) => c.toLowerCase() === tag.toLowerCase());
      if (exact) return exact;
      const also = ALSO[tag] ?? ALSO[tag.split("-")[0]];
      if (also && words[also]) return also;
      const lang = tag.split("-")[0].toLowerCase();
      const same = have.find((c) => c.split("-")[0].toLowerCase() === lang);
      if (same) return same;
    }
    return "en";
  }
  // Changes the words in place, so everything holding window.WORDS reads the new ones at its next drawing.
  window.useLanguage = function (tags) {
    const code = pick(tags.filter(Boolean));
    const chosen = code === "en" ? english : over(english, words[code]);
    for (const k of Object.keys(window.WORDS)) delete window.WORDS[k];
    Object.assign(window.WORDS, chosen);
    document.documentElement.lang = code;
    return code;
  };
  const q = new URLSearchParams(location.search).get("ui");
  window.useLanguage([...(q ? q.split(",") : []), ...(navigator.languages || [navigator.language])]);
})();
