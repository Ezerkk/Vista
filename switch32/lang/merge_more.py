#!/usr/bin/env python3
"""Folds translations of newly extracted strings (switch32/lang/more/<code>.json,
made from strings_more.json) into data/home/lang/<code>.json, drops the strings
the screen no longer has, and makes strings.json the whole list again:
    merge_more.py <the full list from extract_strings.py>"""

import glob
import json
import os
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.join(HERE, "..", "..")


def main():
    full = json.load(open(sys.argv[1], encoding="utf-8"))
    for more_path in sorted(glob.glob(os.path.join(HERE, "more", "*.json"))):
        code = os.path.splitext(os.path.basename(more_path))[0]
        dest = os.path.join(ROOT, "data", "home", "lang", code + ".json")
        words = json.load(open(dest, encoding="utf-8")) if os.path.exists(dest) else {}
        words.update(json.load(open(more_path, encoding="utf-8")))
        words = {k: v for k, v in words.items() if k in full}
        missing = [k for k in full if k not in words]
        with open(dest, "w", encoding="utf-8") as f:
            json.dump({k: words[k] for k in full if k in words}, f, indent=1, ensure_ascii=False)
        print(f"{code}: {len(words)} strings, {len(missing)} missing")
    with open(os.path.join(HERE, "strings.json"), "w", encoding="utf-8") as f:
        json.dump(full, f, indent=1, ensure_ascii=False)


if __name__ == "__main__":
    main()
