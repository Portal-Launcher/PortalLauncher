# Portal in more languages

Portal speaks one set of languages everywhere: the launcher, its installer and portallauncher.com. One list,
`i18n/languages.json`, says which, and one tool, `tools/i18n/portal_i18n.py`, keeps the launcher's translations
whole. This page says how it fits together and how to add a language from start to finish.

## How a player meets their language

- **Installer.** The installer asks Windows for the languages the player reads (`GetUserPreferredUILanguages`)
  and shows its screens in the first one it has. Every language's words are a few kilobytes inside the installer,
  so there is nothing to choose and nothing to download.
- **Launcher.** Before the first window opens, Portal reads the system's languages and loads the best built-in
  match (`TranslationsModel::installEarly`), together with Qt's own words for that language. `de_AT` finds `de`,
  `pt_PT` finds `pt_BR`, `zh_SG` finds `zh_CN`; Traditional Chinese never falls into Simplified. Only the one file
  that is used is read (about 2 ms), and nothing goes over the network at start.
- **Settings, Language.** The first entry is "Same as this PC", which is the default: Portal follows the PC's language
  each time it starts. Below it come the built-in languages and no others: a language can be picked once it is finished.
- **Website.** A visitor's browser languages send them to the page in their language (`/de/download`). A `lang`
  cookie, set by the language picker in the header, wins over the browser; `?lang=en_US` always shows English (and remembers it).
  Every page lists its other languages with `hreflang`, so search engines show the right one.

## What is where

```
i18n/
  languages.json          every language: which are built in, which the installer and the website speak
  launcher/<code>.ts      the launcher's words, one Qt Linguist file per built-in language
  launcher/en_US.ts       English plural forms only ("1 instance", "2 instances")
  launcher/status.json    how much of each language is done (written by the tool; Portal offers a language from 90%)
  qt/qtbase_<code>.ts     Qt's own words (the buttons of a message box, Copy and Paste) for a language Qt itself does not speak
  glossary/<code>.json    the words and style each language uses, for every translator, human or not
installer/ui/words/<bcp47>.js   the installer's words per language; pick.js chooses one
tools/i18n/portal_i18n.py       extract, seed, status, check, export, import, add
```

The website keeps its own translations in the portal-web repository (`i18n/<code>/`), with a copy of
`languages.json` that its tests compare with this one. Its `i18n/README.md` says how to translate a page.

## Writing strings in the code

- Wrap every string a player sees in `tr()` (C++) or `qsTr()` (QML). A helper that takes a string to translate
  later needs `QT_TRANSLATE_NOOP("Context", "…")` at the call site, and the helper must not be named `tr`,
  because lupdate skips `QT_TRANSLATE_NOOP` inside a call to `tr`.
- Counts go through Qt's plural forms: `tr("%Ln instances", "", n)` or `qsTr("%Ln instances", "", n)`. Never
  `n == 1 ? "1 x" : "%1 xs"`: Russian has three forms, and Japanese, Korean and Chinese one.
- Never build a sentence from pieces (`tr("Use ") + name`). Give the whole sentence with `%1`, so a language can
  put the name where its grammar wants it.
- Extract with the `lupdate` of the Qt that Portal is built with (`QT_BIN`). An older one, such as Ubuntu's 6.4, files a
  few strings under another class (`Words` for `Portal::PlayMods`), where Portal does not find them, so they show in English.
- Run `python3 tools/i18n/portal_i18n.py extract` after changing strings. The Translations workflow does it on
  every push and says how many strings changed.

## Adding a language

1. **Start it.** `python3 tools/i18n/portal_i18n.py add <code>` marks it as Portal's own in `languages.json`
   and names Prism Launcher's file it starts from. Give the entry its `bcp47`, native `name`, `english` name,
   `script` (`Latn`, `Cyrl`, `Hans`, `Hant`, `Jpan`, `Kore`, …) and the `path` the website will use (`it`,
   `pt-br`).
2. **Seed it.** `python3 tools/i18n/portal_i18n.py extract`, then
   `python3 tools/i18n/portal_i18n.py seed <PrismLauncher/Translations checkout> --only <code>`. Prism's
   translations of the strings Portal shares with it come in; any that would show wrong are left out.
3. **Write its glossary.** Copy `glossary/de.json`, translate the terms, and set `_style` (formality, quotes,
   punctuation) and `_site_words` (the website's help sections and the tagline).
4. **Translate.** `python3 tools/i18n/portal_i18n.py export <code> <dir>` writes what is left in chunks of JSON;
   translate them with the glossary and `import <code> <dir>/*.json` them back. Qt Linguist, Weblate or Crowdin
   can also open the `.ts` file directly. Have someone who reads the language go through it once more.
5. **Check it.** `python3 tools/i18n/portal_i18n.py check` stops on a lost `%1`, a broken tag or a wrong number
   of plural forms. `status` must show 100%.
6. **Build it in.** Set `"launcher": "bundled"` in `languages.json`. The build reads that list: it compiles the
   language's `.qm`, adds Qt's own translations for it, and embeds both. Auto-detection then picks it with no
   further change. A language is built in only when it is complete, and only a built-in one can be picked in Settings.
   Qt has no words of its own for some languages (Malay, Filipino): put the ones players meet into
   `qt/qtbase_<code>.ts`, as `qt/qtbase_ms.ts` does. Give the language's dates to `launcher/qml/Portal/Dates.js` and
   `launcher/ui/shell/DateText.h` when "3 Dec 2026" is not how it writes them.
7. **Installer.** Add `installer/ui/words/<bcp47>.js` (copy `de.js`; every key of `words.js`, the glossary's
   words and the launcher's own names for buttons and pages), add its `<script>` line to `installer/ui/index.html`,
   and set `"installer": true`.
8. **Website.** Copy `languages.json` into portal-web's `i18n/`, translate `i18n/<code>/site.json` and the pages
   there, and set `"web": true`. `node build.mjs` writes the redirects into `vercel.json`; commit it with the pages.
   `npm run i18n` shows how far each language is.

Right-to-left languages (Arabic, Hebrew, Persian) need a look at the launcher's and the site's layout first:
the website already sets `dir`, but nothing has been checked from right to left yet.

## What stays English

- The command line's `--help` text, and the few native Windows messages shown before Qt starts.
- The full NSIS installer's component page (the WebView installer is translated).
- Release notes, which come from GitHub, and four pages of the website whose scripts write whole English
  sentences: your year, invites, status and the guide that reads a crash log.
