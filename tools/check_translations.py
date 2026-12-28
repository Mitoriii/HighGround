#!/usr/bin/env python3
"""Checks the translations against the texts the code shows: the launcher's (src/launcher/lang_*.cpp) and the
port's own in the game (src/game/lang_*.cpp: online play's screens and notices).

Every such text is an English string passed to T(), Tf(), Tw() or Label(), or marked with N_().
A language lists "English text -> its text" pairs. This reports, per language: texts it does not have (they
are shown in English), entries the code no longer uses, and entries whose {0}, {1}... differ from the English;
for the game's, also the characters its fonts do not have and the texts longer than a menu text can be.

    python tools/check_translations.py           check; exit code 1 when something is missing or wrong
    python tools/check_translations.py --list    print every English text, one per line (to start a language)
"""

import pathlib
import re
import sys

ROOT = pathlib.Path(__file__).resolve().parent.parent
SRC = ROOT / "src"
# Accented capitals the game's fonts have (interfc\\fonts\\font_*_white.txt), besides ASCII without `; small letters
# are drawn as capitals. A menu text holds 94 characters (menus.cpp, kTextCapacity).
GAME_FONT = set("\u00a1\u00a3\u00aa\u00ae\u00ba\u00bf\u00df" + "".join(map(chr, range(0xC0, 0xDD)))) - set("\u00c5\u00c6\u00d0\u00d7\u00d8")
GAME_LONGEST = 94
CALL = re.compile(r"\b(?:T|Tf|Tw|Label|N_)\(")
ESCAPES = {"n": "\n", "t": "\t", "\\": "\\", '"': '"', "'": "'", "0": "\0"}


def literal(text, at):
    """The string literal starting at text[at] == '"': (its value, the index after it)."""
    out = []
    i = at + 1
    while text[i] != '"':
        if text[i] == "\\":
            i += 1
            if text[i] == "x":
                digits = re.match(r"[0-9A-Fa-f]{1,2}", text[i + 1:]).group(0)
                out.append(bytes([int(digits, 16)]).decode("latin-1"))
                i += len(digits)
            else:
                out.append(ESCAPES[text[i]])
        else:
            out.append(text[i])
        i += 1
    value = "".join(out)
    if any(ord(c) > 0x7F for c in value) and all(ord(c) < 0x100 for c in value):
        try:  # bytes written as \xC3\xA9 are UTF-8
            value = value.encode("latin-1").decode("utf-8")
        except UnicodeDecodeError:
            pass
    return value, i + 1


def skip_blank(text, i):
    """Past spaces and comments."""
    while i < len(text):
        if text[i].isspace():
            i += 1
        elif text.startswith("//", i):
            i = text.index("\n", i)
        elif text.startswith("/*", i):
            i = text.index("*/", i) + 2
        else:
            break
    return i


def strings(text, i):
    """Adjacent string literals from text[i], joined as the compiler joins them: (value, index after)."""
    parts = []
    while i < len(text) and text[i] == '"':
        value, i = literal(text, i)
        parts.append(value)
        i = skip_blank(text, i)
    return "".join(parts), i


def first_argument_texts(text, i):
    """Every text in the first argument of the call whose '(' is just before text[i]."""
    found = []
    depth = 0
    while i < len(text):
        c = text[i]
        if c == '"':
            value, i = strings(text, i)
            found.append(value)
            continue
        if c == "'":
            i = text.index("'", i + 2 if text[i + 1] == "\\" else i + 1) + 1
            continue
        if c in "([{":
            depth += 1
        elif c in ")]}":
            if depth == 0:
                break
            depth -= 1
        elif c == "," and depth == 0:
            break
        i += 1
    return found


def code_texts(sources):
    texts = {}
    files = []
    for source in sources:
        files += sorted(source.glob("*.cpp")) + sorted(source.glob("*.h")) if source.is_dir() else [source]
    for path in files:
        if path.name.startswith("lang_"):
            continue
        text = path.read_text(encoding="utf-8")
        for call in CALL.finditer(text):
            for found in first_argument_texts(text, call.end()):
                texts.setdefault(found, path.name)
    return texts


def language_entries(path):
    """The { "english", "text" } pairs of a lang_*.cpp."""
    text = path.read_text(encoding="utf-8")
    start = text.index("{", text.index("const Translation k"))
    i = start + 1
    entries = []
    while True:
        i = skip_blank(text, i)
        if text[i] == "}":
            break
        if text[i] != "{":
            raise SystemExit(f"{path.name}: expected an entry near: {text[i:i + 40]!r}")
        i = skip_blank(text, i + 1)
        english, i = strings(text, i)
        i = skip_blank(text, i)
        if text[i] != ",":
            raise SystemExit(f"{path.name}: expected a comma after {english[:40]!r}")
        i = skip_blank(text, i + 1)
        translated, i = strings(text, i)
        i = skip_blank(text, i)
        if text[i] != "}":
            raise SystemExit(f"{path.name}: expected the end of the entry {english[:40]!r}")
        i = skip_blank(text, i + 1)
        if text[i] == ",":
            i += 1
        entries.append((english, translated))
    return entries


def holes(text):
    return sorted(set(re.findall(r"\{\d\}", text)))


def unfit_for_game(text):
    """What keeps a text from the game's menus, or None."""
    missing = sorted({c for c in text if not (" " <= c <= "~" and c != "`") and c.upper() not in GAME_FONT})
    if missing:
        return "not in the game's fonts: " + " ".join(f"U+{ord(c):04X}" for c in missing)
    if len(text) > GAME_LONGEST:
        return f"{len(text)} characters, {GAME_LONGEST} at most"
    return None


def check(name, sources, folder, in_game):
    texts = code_texts(sources)
    if "--list" in sys.argv:
        print(f"--- {name}")
        for text in texts:
            print(text.replace("\\", "\\\\").replace("\n", "\\n"))
        return 0
    problems = 0
    languages = sorted(folder.glob("lang_*.cpp"))
    for path in languages:
        entries = language_entries(path)
        seen = {}
        for english, translated in entries:
            if english in seen:
                print(f"{path.name}: twice: {english[:70]!r}")
                problems += 1
            seen[english] = translated
            if english not in texts:
                print(f"{path.name}: no longer used: {english[:70]!r}")
                problems += 1
            elif holes(english) != holes(translated):
                print(f"{path.name}: {holes(english)} expected, {holes(translated)} found: {english[:70]!r}")
                problems += 1
            unfit = unfit_for_game(translated) if in_game else None
            if unfit:
                print(f"{path.name}: {unfit}: {translated[:70]!r}")
                problems += 1
        for english, where in texts.items():
            if english not in seen:
                print(f"{path.name}: missing ({where}): {english[:70]!r}")
                problems += 1
    print(f"{name}: {len(texts)} texts, {len(languages)} languages, {problems} problem{'' if problems == 1 else 's'}")
    return problems


def main():
    problems = check("Launcher", [SRC / "launcher", SRC / "core" / "install.cpp"], SRC / "launcher", False)
    # the game side's files that show translated texts: those that include its lang.h
    game = [path for folder in ("game", "debug") for path in sorted((SRC / folder).glob("*.cpp"))
            if '#include "game/lang.h"' in path.read_text(encoding="utf-8") and path.name != "lang.cpp"]
    problems += check("Game", game, SRC / "game", True)
    return 1 if problems else 0


if __name__ == "__main__":
    sys.exit(main())
