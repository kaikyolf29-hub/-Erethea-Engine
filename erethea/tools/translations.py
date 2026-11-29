#!/usr/bin/env python3
"""Keep the translations of Erethea's own editor texts complete.

Godot's translations live in `editor/translations/editor/` and come from
Godot's Weblate. The texts that Erethea adds to the editor, or that the rebrand
renames (such as "About Erethea..."), aren't in them. Their translations live in
`erethea/translations/editor/<language>.po`, which the editor loads next to
Godot's (see `editor/translations/editor_translation.cpp`).

A text is Erethea's when the editor's code has it in `TTR()`, `TTRC()`,
`TTRN()`, `RTR()`, `RTRN()`, `ETR()` or `ETRN()` and Godot's code (the
`upstream` branch) doesn't.

    python erethea/tools/translations.py --check     # fails if a text has no translation
    python erethea/tools/translations.py --update    # adds the missing texts, empty, and drops unused ones

The upstream branch is read from git (`--upstream`, `origin/upstream` by
default). In a shallow clone, fetch it first: `git fetch --depth=1 origin upstream`.
"""

from __future__ import annotations

import argparse
import re
import subprocess
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
ERETHEA_DIR = ROOT / "erethea" / "translations" / "editor"
GODOT_DIR = ROOT / "editor" / "translations" / "editor"
LANGUAGES = ["pt_BR"]

# The first string argument of the translation macros, as written in C++.
CALL = re.compile(r"\b(?:TTRC?|TTRN|RTRN?|ETRN?)\(\s*\"((?:[^\"\\]|\\.)*)\"")
GREP = r"\b(TTRC?|TTRN|RTRN?|ETRN?)\("
SOURCE_GLOBS = ["*.cpp", "*.h"]


def strings_in(text: str) -> set[str]:
    return {match.group(1) for line in text.splitlines() for match in CALL.finditer(line)}


def source_strings() -> set[str]:
    """Texts in the working tree, including changes that aren't committed."""
    result = subprocess.run(
        ["git", "grep", "-h", "-E", "--untracked", GREP, "--", *SOURCE_GLOBS],
        cwd=ROOT,
        capture_output=True,
        text=True,
        check=False,
    )
    if result.returncode not in (0, 1):
        sys.exit(result.stderr.strip())
    return strings_in(result.stdout)


def upstream_strings(ref: str) -> set[str]:
    result = subprocess.run(
        ["git", "grep", "-h", "-E", GREP, ref, "--", *SOURCE_GLOBS],
        cwd=ROOT,
        capture_output=True,
        text=True,
        check=False,
    )
    if result.returncode not in (0, 1):
        sys.exit(
            f"Couldn't read Godot's code from {ref}: {result.stderr.strip()}\nFetch it with: git fetch origin upstream"
        )
    return strings_in(result.stdout)


def read_po(path: Path) -> dict[str, str]:
    """Maps each msgid without context to its msgstr, both escaped as in the file."""
    entries: dict[str, str] = {}
    if not path.exists():
        return entries
    for block in re.split(r"\n\s*\n", path.read_text(encoding="utf-8")):
        fields: dict[str, str] = {}
        field = None
        for raw in block.splitlines():
            line = raw.strip()
            keyword = re.match(r"(msgctxt|msgid_plural|msgid|msgstr(?:\[\d+\])?) \"(.*)\"$", line)
            if keyword:
                field = keyword.group(1)
                fields[field] = keyword.group(2)
            elif line.startswith('"') and field:
                fields[field] += line[1:-1]
        if "msgctxt" in fields or not fields.get("msgid"):
            continue
        entries[fields["msgid"]] = fields.get("msgstr", fields.get("msgstr[0]", ""))
    return entries


HEADER = """\
# Erethea Engine: translation of the editor texts that Erethea adds or renames.
# Godot's texts are translated in editor/translations/editor/{language}.po.
# Keep it complete with: python erethea/tools/translations.py --update
msgid ""
msgstr ""
"Language: {language}\\n"
"MIME-Version: 1.0\\n"
"Content-Type: text/plain; charset=UTF-8\\n"
"Content-Transfer-Encoding: 8-bit\\n"
"""


def write_po(path: Path, language: str, entries: dict[str, str]) -> None:
    text = HEADER.format(language=language)
    for msgid in sorted(entries, key=str.casefold):
        text += f'\nmsgid "{msgid}"\nmsgstr "{entries[msgid]}"\n'
    path.parent.mkdir(parents=True, exist_ok=True)
    path.write_text(text, encoding="utf-8", newline="\n")


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    action = parser.add_mutually_exclusive_group(required=True)
    action.add_argument("--check", action="store_true", help="fail if a text of Erethea has no translation")
    action.add_argument("--update", action="store_true", help="add the missing texts and drop the unused ones")
    parser.add_argument("--upstream", default="origin/upstream", help="git reference of Godot's code")
    args = parser.parse_args()

    current = source_strings()
    erethea_texts = current - upstream_strings(args.upstream)
    problems = []

    for language in LANGUAGES:
        path = ERETHEA_DIR / f"{language}.po"
        godot = read_po(GODOT_DIR / f"{language}.po")
        own = read_po(path)
        missing = sorted(text for text in erethea_texts if not own.get(text) and not godot.get(text))
        unused = sorted(text for text in own if text not in current)

        if args.update:
            for text in missing:
                own.setdefault(text, "")
            for text in unused:
                del own[text]
            write_po(path, language, own)
            untranslated = sum(1 for value in own.values() if not value)
            print(f"{path.relative_to(ROOT)}: {len(own)} texts, {untranslated} without translation.")
            continue

        for text in missing:
            problems.append(f'{language}: no translation for "{text}"')
        for text in unused:
            problems.append(f'{language}: "{text}" is no longer in the code')

    if problems:
        print("\n".join(problems))
        print(
            f"\nProblems: {len(problems)}. Run python erethea/tools/translations.py --update and translate the empty texts."
        )
        return 1
    if args.check:
        print("The translations of Erethea's texts are complete.")
    return 0


if __name__ == "__main__":
    sys.exit(main())
