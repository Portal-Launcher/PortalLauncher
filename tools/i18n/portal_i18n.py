#!/usr/bin/env python3
"""Portal's translations, from the strings in the code to the files Portal is built with.

    tools/i18n/portal_i18n.py extract            find every string in launcher/ and add the new ones to each language
    tools/i18n/portal_i18n.py seed PRISM_DIR     fill what is still empty from Prism Launcher's translations
    tools/i18n/portal_i18n.py status             how much of each language is done; writes i18n/launcher/status.json
    tools/i18n/portal_i18n.py check              stops on a translation that would show wrong (placeholders, tags, plurals)
    tools/i18n/portal_i18n.py export LANG DIR    what is left to translate in LANG, as JSON files for a translator
    tools/i18n/portal_i18n.py import LANG FILE.. a translator's JSON files back into LANG
    tools/i18n/portal_i18n.py add CODE           a new language, seeded from Prism Launcher's file of the same name

The files are Qt Linguist's .ts, one per language in i18n/launcher, so Qt Linguist, Weblate or Crowdin can
open them as they are. i18n/languages.json says which languages there are and how far along each one is.
Needs Python 3.9 or newer and Qt's lupdate and lconvert (set QT_BIN, or have them on PATH). Nothing else.
"""

from __future__ import annotations

import argparse
import hashlib
import json
import os
import re
import shutil
import subprocess
import sys
import xml.etree.ElementTree as ET
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
I18N = ROOT / "i18n"
LAUNCHER_TS = I18N / "launcher"
REGISTRY = I18N / "languages.json"
STATUS = LAUNCHER_TS / "status.json"
SOURCES = ["launcher"]

# How many plural forms Qt's .ts expects for each language (Qt's own numerus rules, qtbase/src/corelib/kernel/
# qtranslator / linguist's numerus.cpp). Languages not listed have two, like English.
PLURAL_FORMS = {
    "ja": 1, "ko": 1, "zh": 1, "zh_CN": 1, "zh_TW": 1, "zh_Hant_HK": 1, "vi": 1, "th": 1, "id": 1, "ms": 1,
    "lo": 1, "km": 1, "tr": 2, "ka": 1, "nan": 1, "lzh": 1,
    "ru": 3, "uk": 3, "be": 3, "sr": 3, "hr": 3, "bs": 3, "cs": 3, "sk": 3, "pl": 3, "lt": 3, "lv": 3,
    "ro": 3, "sl": 4, "ga": 5, "cy": 6, "ar": 6, "mt": 4, "he": 2,
}


def plural_forms(code: str) -> int:
    return PLURAL_FORMS.get(code, PLURAL_FORMS.get(code.split("_")[0].split("@")[0], 2))


def tool(name: str) -> str:
    for base in filter(None, [os.environ.get("QT_BIN"), "/usr/lib/qt6/bin"]):
        path = Path(base) / name
        if path.exists():
            return str(path)
    found = shutil.which(name) or shutil.which(name + "6") or shutil.which(name + "-qt6")
    if not found:
        sys.exit(f"{name} was not found. Install Qt's Linguist tools, or set QT_BIN to the folder that has it.")
    return found


def registry() -> dict:
    return json.loads(REGISTRY.read_text(encoding="utf-8"))


def languages(which: str = "own") -> list[dict]:
    """'own': the languages Portal keeps its own files for (every one that is not 'community').
    'community': the ones Portal takes from Prism Launcher's translations as they are. 'all': both."""
    langs = [l for l in registry()["languages"] if l["code"] != "en_US"]
    if which == "all":
        return langs
    if which == "community":
        return [l for l in langs if l.get("launcher") == "community"]
    return [l for l in langs if l.get("launcher") != "community"]


def save_registry(reg: dict) -> None:
    """One language a line, so a change to a language is a change to one line."""
    body = ",\n".join("    " + json.dumps(l, ensure_ascii=False) for l in reg["languages"])
    REGISTRY.write_text('{\n  "about": %s,\n  "source": "en_US",\n  "languages": [\n%s\n  ]\n}\n'
                        % (json.dumps(reg["about"], ensure_ascii=False), body), encoding="utf-8")


def ts_path(code: str) -> Path:
    return LAUNCHER_TS / f"{code}.ts"


# ---- reading and writing .ts


class Message:
    __slots__ = ("context", "source", "comment", "numerus", "element")

    def __init__(self, context: str, element: ET.Element):
        self.context = context
        self.element = element
        self.source = element.findtext("source") or ""
        self.comment = element.findtext("comment") or ""
        self.numerus = element.get("numerus") == "yes"

    @property
    def translation(self) -> ET.Element:
        t = self.element.find("translation")
        if t is None:
            t = ET.SubElement(self.element, "translation", type="unfinished")
        return t

    @property
    def state(self) -> str:
        t = self.element.find("translation")
        return "unfinished" if t is None else (t.get("type") or "finished")

    def text(self):
        t = self.translation
        if self.numerus:
            return [f.text or "" for f in t.findall("numerusform")]
        return t.text or ""

    def done(self) -> bool:
        if self.state != "finished":
            return False
        value = self.text()
        return all(value) if isinstance(value, list) and value else bool(value)

    def set(self, value, finished: bool = True) -> None:
        t = self.translation
        for f in list(t):
            t.remove(f)
        if self.numerus:
            forms = value if isinstance(value, list) else [value]
            t.text = None
            for form in forms:
                ET.SubElement(t, "numerusform").text = form
        else:
            t.text = value
        if finished:
            t.attrib.pop("type", None)
        else:
            t.set("type", "unfinished")

    @property
    def key(self) -> str:
        """The same string has the same key in every context, so a translator does it once."""
        return hashlib.sha1(f"{self.source}\x00{self.comment}\x00{int(self.numerus)}".encode()).hexdigest()[:12]


def read_ts(path: Path) -> tuple[ET.ElementTree, list[Message]]:
    tree = ET.parse(path)
    messages = []
    for ctx in tree.getroot().iter("context"):
        name = ctx.findtext("name") or ""
        for m in ctx.iter("message"):
            messages.append(Message(name, m))
    return tree, messages


def write_ts(tree: ET.ElementTree, path: Path) -> None:
    tree.write(path, encoding="utf-8", xml_declaration=True)
    # lconvert writes the file the way Qt's own tools do, so the next lupdate run does not rewrite it all.
    subprocess.run([tool("lconvert"), "-i", str(path), "-o", str(path)], check=True)


# ---- commands


def english_forms(source: str):
    """English's own plural forms. A string marked like "%n mod(s)" says both forms itself; any other plural
    keeps its forms in i18n/launcher/en_US.ts, where they are written by hand once ("%Ln file", "%Ln files")."""
    for marked, one, other in (("y(ies)", "y", "ies"), ("(es)", "", "es"), ("(s)", "", "s")):
        if marked in source:
            return [source.replace(marked, one), source.replace(marked, other)]
    return None


def fill_english() -> None:
    path = LAUNCHER_TS / "en_US.ts"
    tree, messages = read_ts(path)
    missing = []
    for m in messages:
        if not m.numerus or m.done():
            continue
        forms = english_forms(m.source)
        if forms:
            m.set(forms)
        else:
            missing.append(m)
    write_ts(tree, path)
    for m in missing:
        print(f"en_US: [{m.context}] {m.source!r} needs its English singular in i18n/launcher/en_US.ts")


def lupdate(*args: str) -> None:
    """Runs Qt's lupdate and stops when it could not read a file. It only mentions that and carries on, without a
    single text of that file: they would be gone from every language, and nothing else would tell."""
    done = subprocess.run([tool("lupdate"), "-silent", "-no-obsolete", "-locations", "none", *args],
                          check=True, stderr=subprocess.PIPE, text=True, encoding="utf-8", errors="replace")
    sys.stderr.write(done.stderr)
    unread = [line for line in done.stderr.splitlines() if re.search(r"\.(qml|js|mjs):\d+(:\d+)?: error:", line)]
    if unread:
        sys.exit("lupdate could not read these, so their texts would be lost. A name such as `long` or `int` for a "
                 "variable is enough to do it:\n" + "\n".join(unread))


def cmd_extract(args) -> None:
    files = [str(ts_path(l["code"])) for l in languages("own")]
    for l in languages("own"):
        if not ts_path(l["code"]).exists():
            ts_path(l["code"]).write_text(
                f'<?xml version="1.0" encoding="utf-8"?>\n<!DOCTYPE TS>\n<TS version="2.1" language="{l["code"]}"></TS>\n',
                encoding="utf-8")
    lupdate(*[str(ROOT / s) for s in SOURCES], "-ts", *files)
    # English needs a file of its own only for its plurals ("1 mod", "%n mods").
    english = LAUNCHER_TS / "en_US.ts"
    lupdate("-pluralonly", "-target-language", "en_US", *[str(ROOT / s) for s in SOURCES], "-ts", str(english))
    fill_english()
    cmd_status(args)


def load_prism(path: Path) -> tuple[dict, dict]:
    """Prism's finished translations, by (context, source) and by source alone. Strings Prism has since
    removed ("vanished") still count: Portal kept many of Prism's older words."""
    exact, by_source, older = {}, {}, {}
    if not path.exists():
        return exact, by_source
    _, messages = read_ts(path)
    for m in messages:
        state = m.state
        value = m.text()
        if not value or (isinstance(value, list) and not all(value)):
            continue
        if state == "finished":
            exact[(m.context, m.source, m.comment, m.numerus)] = value
            by_source.setdefault((m.source, m.numerus), value)
        elif state in ("vanished", "obsolete"):
            older.setdefault((m.source, m.numerus), value)
    for k, v in older.items():
        by_source.setdefault(k, v)
    return exact, by_source


def cmd_seed(args) -> None:
    prism = Path(args.prism)
    for l in languages("own"):
        if args.only and l["code"] not in args.only:
            continue
        if not l.get("prism"):
            continue
        exact, by_source = load_prism(prism / f"{l['prism']}.ts")
        tree, messages = read_ts(ts_path(l["code"]))
        filled = 0
        for m in messages:
            if m.done():
                continue
            value = exact.get((m.context, m.source, m.comment, m.numerus)) or by_source.get((m.source, m.numerus))
            if value is None:
                continue
            if m.numerus and len(value) != plural_forms(l["code"]):
                continue
            # Prism's file has the odd translation that lost a placeholder; Portal would show it wrong.
            if any(problems(m, v, l["code"]) for v in (value if isinstance(value, list) else [value])):
                continue
            # Seeded words are marked finished: they are Prism's translators' own, for the same English.
            m.set(value, finished=True)
            filled += 1
        write_ts(tree, ts_path(l["code"]))
        print(f"{l['code']}: {filled} filled from Prism's {l['prism']}.ts")


def counts(code: str) -> dict:
    _, messages = read_ts(ts_path(code))
    total = len(messages)
    done = sum(1 for m in messages if m.done())
    return {"translated": done, "total": total}


def community_counts(prism_file: Path, keys: set) -> dict:
    """What Prism's own file does for Portal: Qt looks a string up by its context and its English, so only
    strings that are word for word the same in the same place count."""
    exact, _ = load_prism(prism_file)
    done = sum(1 for k in exact if (k[0], k[1], k[2], k[3]) in keys)
    return {"translated": done, "total": len(keys)}


def cmd_status(args) -> None:
    status = {}
    for l in languages("own"):
        if ts_path(l["code"]).exists():
            status[l["code"]] = counts(l["code"])
    prism = getattr(args, "prism", None)
    old = json.loads(STATUS.read_text(encoding="utf-8")).get("languages", {}) if STATUS.exists() else {}
    keys = None
    for l in languages("community"):
        if prism and (Path(prism) / f"{l['prism']}.ts").exists():
            if keys is None:
                # every string in Portal, from the first of its own files
                _, messages = read_ts(ts_path(languages("own")[0]["code"]))
                keys = {(m.context, m.source, m.comment, m.numerus) for m in messages}
            status[l["code"]] = community_counts(Path(prism) / f"{l['prism']}.ts", keys)
            status[l["code"]]["from"] = "prism"
        elif l["code"] in old:
            # Prism's files are not here this time: keep what was measured last, against today's count of strings.
            status[l["code"]] = dict(old[l["code"]])
    total = next((c["total"] for c in status.values() if "from" not in c), None)
    for code, c in status.items():
        if total and c.get("from") == "prism":
            c["total"] = total
        c["percent"] = round(100 * c["translated"] / c["total"], 1) if c["total"] else 0.0
    # The same bytes on every system: written on Windows it would get other line endings.
    with open(STATUS, "w", encoding="utf-8", newline="\n") as out:
        out.write(json.dumps({"file_type": "PORTAL-TRANSLATION-STATUS", "version": 1, "languages": status},
                             ensure_ascii=False, indent=1, sort_keys=True) + "\n")
    if not getattr(args, "quiet", False):
        for code, c in sorted(status.items(), key=lambda kv: -kv[1]["percent"]):
            print(f"{code:12} {c['percent']:5.1f}%  {c['translated']}/{c['total']}" + ("  (Prism's file)" if c.get("from") else ""))


RUN_ON = re.compile(r"%L?\d(?:\d|%L?\d)")
PLACEHOLDER = re.compile(r"%L?(?:\d{1,2}|n)")
# Only real markup counts: "<PROFILE ID>" in a message is a word in angle brackets, not a tag.
TAG = re.compile(r"</?(a|b|i|u|s|br|p|ul|ol|li|span|div|font|code|pre|tt|img|small|big|strong|em|table|tr|td|th|hr|"
                 r"center|sup|sub|h[1-6]|html|head|body|style|blockquote|kbd|nobr|qt)\b[^>]*>", re.IGNORECASE)


def problems(m: Message, value: str, code: str) -> list[str]:
    found = []
    src_ph = sorted(set(PLACEHOLDER.findall(m.source)))
    tr_ph = sorted(set(PLACEHOLDER.findall(value)))
    if m.numerus:
        src_ph = [p for p in src_ph if p not in ("%n", "%Ln")]
        tr_ph = [p for p in tr_ph if p not in ("%n", "%Ln")]
    if src_ph != tr_ph:
        found.append(f"placeholders {src_ph} became {tr_ph}")
    if sorted(TAG.findall(m.source)) != sorted(TAG.findall(value)):
        found.append("HTML tags differ")
    if m.source.count("&") - m.source.count("&&") > 0 and "&" not in value and "&amp;" not in m.source:
        pass  # Portal's own windows show no keyboard accelerators; a lost & only drops an underline in the classic window
    if m.source[:1].isspace() != value[:1].isspace() or m.source[-1:].isspace() != value[-1:].isspace():
        found.append("spaces at the start or end differ")
    # "%2%1" is filled in one after the other: once %1 is "24", "%224" is read as place 22.
    if RUN_ON.search(value) and not RUN_ON.search(m.source):
        found.append("two placeholders touch, put a space or a word between them")
    if m.source.endswith("\n") != value.endswith("\n"):
        found.append("line break at the end differs")
    return found


def cmd_check(args) -> None:
    failed = 0
    for l in languages("own"):
        if not ts_path(l["code"]).exists():
            continue
        _, messages = read_ts(ts_path(l["code"]))
        for m in messages:
            if not m.done():
                continue
            values = m.text() if m.numerus else [m.text()]
            if m.numerus and len(values) != plural_forms(l["code"]):
                print(f"{l['code']}: [{m.context}] {m.source!r}: {len(values)} plural forms, {l['code']} has {plural_forms(l['code'])}")
                failed += 1
            for v in values:
                for p in problems(m, v, l["code"]):
                    print(f"{l['code']}: [{m.context}] {m.source[:70]!r}: {p}")
                    failed += 1
    # English has only its plurals in a file, and an unfinished one is left out of the build: "1 mods" on screen.
    if (LAUNCHER_TS / "en_US.ts").exists():
        for m in read_ts(LAUNCHER_TS / "en_US.ts")[1]:
            if m.numerus and not m.done():
                print(f"en_US: [{m.context}] {m.source!r} needs its English singular and plural, marked as finished")
                failed += 1
    # The status file is built into Portal, so it has to say what the .ts files say.
    before = STATUS.read_text(encoding="utf-8") if STATUS.exists() else ""
    cmd_status(argparse.Namespace(quiet=True))
    if STATUS.read_text(encoding="utf-8") != before:
        print("i18n/launcher/status.json was out of date: run tools/i18n/portal_i18n.py status and commit it")
        failed += 1
    if failed:
        sys.exit(f"{failed} problem(s)")
    print("Every translation is sound.")


def cmd_export(args) -> None:
    code = args.lang
    out = Path(args.dir)
    out.mkdir(parents=True, exist_ok=True)
    _, messages = read_ts(ts_path(code))
    todo: dict[str, dict] = {}
    for m in messages:
        if m.done():
            continue
        item = todo.setdefault(m.key, {"id": m.key, "source": m.source, "contexts": [], "comment": m.comment,
                                       "plural_forms": plural_forms(code) if m.numerus else 0})
        if m.context not in item["contexts"]:
            item["contexts"].append(m.context)
    items = sorted(todo.values(), key=lambda i: (i["contexts"][0], i["source"]))
    size = args.size
    for n in range(0, len(items), size):
        part = out / f"{code}-{n // size + 1:02}.json"
        part.write_text(json.dumps({"language": code, "items": items[n:n + size]}, ensure_ascii=False, indent=1),
                        encoding="utf-8")
    print(f"{code}: {len(items)} strings to translate, in {(len(items) + size - 1) // size} file(s) in {out}")


def cmd_import(args) -> None:
    code = args.lang
    answers: dict[str, object] = {}
    for f in args.files:
        data = json.loads(Path(f).read_text(encoding="utf-8"))
        answers.update(data.get("translations", data))
    tree, messages = read_ts(ts_path(code))
    used, skipped = 0, 0
    for m in messages:
        value = answers.get(m.key)
        if value is None or m.done() and not args.replace:
            continue
        if isinstance(value, dict):  # {"default": ..., "Context": ...} for a word that differs by place
            value = value.get(m.context, value.get("default"))
        values = value if isinstance(value, list) else [value]
        bad = [p for v in values for p in problems(m, v, code)]
        if m.numerus and len(values) != plural_forms(code):
            bad.append("wrong number of plural forms")
        if bad:
            skipped += 1
            print(f"{code}: kept out [{m.context}] {m.source[:60]!r}: {'; '.join(bad)}")
            continue
        m.set(values if m.numerus else values[0])
        used += 1
    write_ts(tree, ts_path(code))
    print(f"{code}: {used} translations in, {skipped} kept out")


def cmd_add(args) -> None:
    """Starts Portal's own file for a language: a community language Portal takes over, or a new one."""
    reg = registry()
    entry = next((l for l in reg["languages"] if l["code"] == args.code), None)
    if entry and entry.get("launcher") != "community":
        sys.exit(f"{args.code} already has its own file")
    if not entry:
        entry = {"code": args.code, "prism": args.prism or args.code}
        reg["languages"].append(entry)
    entry.update({"launcher": "translating", "installer": False, "web": False})
    save_registry(reg)
    print(f"{args.code} is now Portal's own. Next: extract, seed, then translate (export/import) until it is done,")
    print("and set its 'launcher' to 'bundled' in i18n/languages.json. i18n/README.md has the whole way.")


def main() -> None:
    p = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    sub = p.add_subparsers(dest="command", required=True)
    sub.add_parser("extract").set_defaults(run=cmd_extract)
    s = sub.add_parser("seed")
    s.add_argument("prism", help="a checkout of github.com/PrismLauncher/Translations")
    s.add_argument("--only", nargs="*")
    s.set_defaults(run=cmd_seed)
    st = sub.add_parser("status")
    st.add_argument("--prism", help="a checkout of github.com/PrismLauncher/Translations, to measure the community languages again")
    st.set_defaults(run=cmd_status)
    sub.add_parser("check").set_defaults(run=cmd_check)
    e = sub.add_parser("export")
    e.add_argument("lang")
    e.add_argument("dir")
    e.add_argument("--size", type=int, default=700)
    e.set_defaults(run=cmd_export)
    i = sub.add_parser("import")
    i.add_argument("lang")
    i.add_argument("files", nargs="+")
    i.add_argument("--replace", action="store_true", help="also replace translations that are already done")
    i.set_defaults(run=cmd_import)
    a = sub.add_parser("add")
    a.add_argument("code")
    a.add_argument("--prism")
    a.set_defaults(run=cmd_add)
    args = p.parse_args()
    args.run(args)


if __name__ == "__main__":
    main()
