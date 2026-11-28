#!/usr/bin/env python3
"""Checks a translation against its English list:
    check_lang.py data/home/lang/fr.json switch32/lang/strings.json
Every English key is there with a non-empty translation, nothing else is; each
translation takes the same parts ({} in order, or {0}..{9} in any order, each
part once); spaces at the start and end and line breaks are kept."""

import json
import re
import sys


def parts(text):
    used = []
    sequential = 0
    for m in re.finditer(r"\{(\d?)\}", text):
        if m.group(1) == "":
            used.append(sequential)
            sequential += 1
        else:
            used.append(int(m.group(1)))
    return used


def main():
    if len(sys.argv) != 3:
        print(__doc__)
        return 2
    try:
        translated = json.load(open(sys.argv[1], encoding="utf-8"))
    except Exception as e:
        print(f"{sys.argv[1]}: not JSON: {e}")
        return 1
    english = json.load(open(sys.argv[2], encoding="utf-8"))
    problems = []
    for key in english:
        if key not in translated:
            problems.append(f"missing: {key!r}")
            continue
        value = translated[key]
        if not isinstance(value, str) or not value.strip():
            problems.append(f"empty: {key!r}")
            continue
        if sorted(parts(key)) != sorted(parts(value)):
            problems.append(f"parts differ: {key!r} -> {value!r}")
        lead = len(key) - len(key.lstrip(" ")), len(value) - len(value.lstrip(" "))
        trail = len(key) - len(key.rstrip(" ")), len(value) - len(value.rstrip(" "))
        if lead[0] != lead[1] or trail[0] != trail[1]:
            problems.append(f"spaces at the ends differ: {key!r} -> {value!r}")
        if key.count("\n") != value.count("\n"):
            problems.append(f"line breaks differ: {key!r} -> {value!r}")
    for key in translated:
        if key not in english:
            problems.append(f"not in the English list: {key!r}")
    for p in problems:
        print(p)
    print(f"{sys.argv[1]}: {len(english)} keys, {len(problems)} problems")
    return 1 if problems else 0


if __name__ == "__main__":
    sys.exit(main())
