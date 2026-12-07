#!/usr/bin/env python3
"""Keeps unfit themes out of the Store's Themes (data/store/themes.txt).

The Themes page lists custom themes from PSVita Custom Themes (psvt.ovh, Red
Squirrel's free theme repository), read live from the site. The site has no
adult flag, so the console shows only themes someone has looked at and found
fit for the Store (no suggestive pictures, kissing scenes, gore, drugs or
tobacco, hate imagery, or low quality):
data/store/themes.txt lists their numbers (the site's theme.php?id=). Any
other theme, a newly uploaded one included, stays out until it is looked at.
Themes looked at and kept out are in themes_hidden.txt, with their names.

  make_themes.py sheets <work dir> [--fresh]
      Reads the site's whole list (newest first; kept in <work>/catalog.json,
      read again with --fresh) and the pictures of the themes not looked at
      yet, and puts those pictures on numbered sheets:
      <work>/sheets/sheet_N.jpg, with <work>/sheets/index.tsv (number on
      the sheet -> theme). Themes whose name or tags already say they are
      suggestive (the words the console also checks) and official
      PlayStation themes are left out without being shown.
      With --shown, the themes the Store shows now go on the sheets instead,
      to look at them again (for something else, such as quality).
  make_themes.py decide <work dir> [N,N,...] [--why TEXT]
      The sheet numbers of the themes to keep out: they go to
      themes_hidden.txt (with TEXT after their names, saying why), and every
      other theme on the sheets goes to data/store/themes.txt.

Needs ImageMagick (montage) for the sheets.
"""
import concurrent.futures
import html
import json
import os
import re
import subprocess
import sys
import time
import urllib.parse
import urllib.request

HERE = os.path.dirname(os.path.abspath(__file__))
SHOWN = os.path.join(HERE, "..", "..", "data", "store", "themes.txt")
HIDDEN = os.path.join(HERE, "themes_hidden.txt")
SITE = "https://psvt.ovh/"
AGENT = "Mozilla/5.0 (compatible; theme list check)"
PER_SHEET = (8, 6)
# A font for the numbers (ImageMagick may have no default one).
FONTS = ["/System/Library/Fonts/Supplemental/Arial.ttf", "/Library/Fonts/Arial.ttf",
         "/usr/share/fonts/truetype/dejavu/DejaVuSans.ttf", "/usr/share/fonts/TTF/DejaVuSans.ttf"]

# The same words as mature() in vita3k/switch/switch_themes.cpp.
TAGS = {"nsfw", "hentai", "ecchi", "nude", "nudity", "naked", "18+", "r18", "r-18", "adult", "adults only", "lewd",
        "sexy", "sex", "porn", "xxx", "hot", "hot girl", "hot girls", "erotic", "erotica", "oppai", "boobs", "breasts", "butt", "ass", "thicc",
        "lingerie", "underwear", "panties", "bikini", "swimsuit", "swimwear", "fanservice", "fan service", "waifu", "waifus", "seductive",
        "succubus", "bunny girl", "bunnygirl", "milf", "yuri", "ahegao", "gravure", "pin-up", "pinup", "big boobs", "busty", "babe", "babes"}
WORDS = ["sexy", "nsfw", "hentai", "ecchi", "18+", "nude", "naked", "lewd", "porn", "xxx", "lingerie", "boob",
         "bikini", "swimsuit", "waifu", "oppai", "erotic", "thicc", "busty", "succubus", "ahegao", "panties", "fanservice",
         "dead or alive", "doa ", "doa:", "senran kagura", "taimanin", "criminal girls", "brown dust", "gal*gun", "gal gun", "valkyrie drive",
         "monster monpiece", "omega labyrinth", "nekopara", "kandagawa", "akiba's trip", "queen's blade", "ikki tousen", "highschool dxd",
         "high school dxd", "prison school", "kill la kill", "goddess of victory", "nikke", "honey select", "koikatsu"]


def official(theme):
    tags = [t.strip() for t in theme["tags"].lower().split(",")]
    title = theme["title"].lower()
    return "official" in tags or "(official)" in title or "official theme" in title


def suggestive_by_words(theme):
    tags = [t.strip() for t in theme["tags"].lower().split(",")]
    if any(t in TAGS for t in tags):
        return True
    text = theme["title"].lower() + " | " + theme["tags"].lower()
    return any(w in text for w in WORDS)


def fetch(url, tries=3):
    for attempt in range(tries):
        try:
            req = urllib.request.Request(url, headers={"User-Agent": AGENT})
            with urllib.request.urlopen(req, timeout=30) as r:
                return r.read()
        except Exception as e:  # noqa: BLE001
            if attempt == tries - 1:
                raise
            time.sleep(2 + attempt * 3)


ENTRY = re.compile(r'<a href="theme\.php\?id=(\d+)"(.*?)</a>', re.S)


def parse_page(text):
    pages = re.search(r'<span class="small ms-1 text-nowrap">of (\d+)', text)
    out = []
    for number, body in ENTRY.findall(text):
        sha = re.search(r"psvt\.ovh/themes/([0-9a-f]{40})\.png", body)
        title = re.search(r'fw-bold">(.*?)</h5>', body, re.S)
        tags = re.search(r'text-muted small">(.*?)</p>', body, re.S)
        count = re.search(r'fs-6">([\d,.]*)', body)
        if not sha or not title:
            continue
        out.append({"number": int(number), "id": sha.group(1),
                    "title": html.unescape(title.group(1)).strip(),
                    "tags": html.unescape(tags.group(1)).strip() if tags else "",
                    "downloads": int(re.sub(r"\D", "", count.group(1)) or 0) if count else 0})
    return out, int(pages.group(1)) if pages else 0


def read_catalog(work, fresh):
    path = os.path.join(work, "catalog.json")
    if os.path.exists(path) and not fresh:
        return json.load(open(path))
    themes, seen, page, pages = [], set(), 1, 1
    while page <= pages:
        text = fetch(f"{SITE}index.php?m=list&p={page}&o=id").decode("utf-8", "replace")
        found, pages_now = parse_page(text)
        pages = max(pages, pages_now)
        for t in found:
            if t["number"] not in seen:
                seen.add(t["number"])
                themes.append(t)
        print(f"\rpage {page} of {pages}: {len(themes)} themes", end="", flush=True)
        page += 1
        time.sleep(0.4)
    print()
    json.dump(themes, open(path, "w"), indent=0)
    return themes


def numbers_in(path):
    out = set()
    if os.path.exists(path):
        for line in open(path, encoding="utf-8"):
            line = line.split("#", 1)[0].strip()
            if line:
                out.add(int(line.split()[0]))
    return out


def picture(work, theme):
    path = os.path.join(work, "pics", theme["id"] + ".jpg")
    if os.path.exists(path) and os.path.getsize(path) > 0:
        return path
    url = "https://wsrv.nl/?" + urllib.parse.urlencode({"url": f"psvt.ovh/themes/{theme['id']}.png", "w": 240, "output": "jpg", "q": 80})
    try:
        data = fetch(url)
        if data[:2] != b"\xff\xd8":
            data = fetch(f"{SITE}themes/{theme['id']}.png")
            path = path[:-4] + ".png"
        with open(path, "wb") as f:
            f.write(data)
        return path
    except Exception as e:  # noqa: BLE001
        print(f"\nno picture for {theme['number']} {theme['title']}: {e}")
        return None


def sheets(work, fresh, again_shown=False):
    themes = read_catalog(work, fresh)
    if again_shown:
        shown_now = numbers_in(SHOWN)
        todo = [t for t in themes if t["number"] in shown_now]
        print(f"{len(themes)} themes on the site, {len(todo)} shown now, to look at again")
    else:
        decided = numbers_in(SHOWN) | numbers_in(HIDDEN)
        todo = [t for t in themes if t["number"] not in decided and not official(t) and not suggestive_by_words(t)]
        print(f"{len(themes)} themes on the site, {len(todo)} not looked at yet")
    os.makedirs(os.path.join(work, "pics"), exist_ok=True)
    with concurrent.futures.ThreadPoolExecutor(6) as pool:
        pics = list(pool.map(lambda t: picture(work, t), todo))
    shown = [(t, p) for t, p in zip(todo, pics) if p]
    out = os.path.join(work, "sheets")
    os.makedirs(out, exist_ok=True)
    for name in os.listdir(out):
        os.remove(os.path.join(out, name))
    per = PER_SHEET[0] * PER_SHEET[1]
    font = next((f for f in FONTS if os.path.exists(f)), None)
    with open(os.path.join(out, "index.tsv"), "w", encoding="utf-8") as index:
        for start in range(0, len(shown), per):
            args = ["montage"]
            for i, (t, p) in enumerate(shown[start:start + per], start + 1):
                args += ["-label", str(i), p]
                index.write(f"{i}\t{t['number']}\t{t['id']}\t{t['title']}\t{t['tags']}\n")
            if font:
                args += ["-font", font]
            args += ["-tile", f"{PER_SHEET[0]}x{PER_SHEET[1]}", "-geometry", "240x136+4+4", "-pointsize", "20",
                     "-background", "#202020", "-fill", "white", "-quality", "85",
                     os.path.join(out, f"sheet_{start // per + 1}.jpg")]
            subprocess.run(args, check=True)
    print(f"{len(shown)} pictures on {(len(shown) + per - 1) // per} sheets in {out}")


def decide(work, hidden_labels, why=""):
    rows = [line.rstrip("\n").split("\t") for line in open(os.path.join(work, "sheets", "index.tsv"), encoding="utf-8")]
    shown, hidden = numbers_in(SHOWN), numbers_in(HIDDEN)
    new_hidden = []
    for label, number, _, title, _ in rows:
        if int(label) in hidden_labels:
            hidden.add(int(number))
            new_hidden.append(f"{number}  # {title}" + (f"  ({why})" if why else ""))
        else:
            shown.add(int(number))
    shown -= hidden
    if new_hidden:
        exists = os.path.exists(HIDDEN)
        with open(HIDDEN, "a", encoding="utf-8") as f:
            if not exists:
                f.write("# Themes on psvt.ovh looked at and kept out of the Store: suggestive pictures,\n"
                        "# kissing scenes, gore, drugs or tobacco, hate imagery, and low quality. Their\n"
                        "# numbers (theme.php?id=); see make_themes.py.\n")
            f.write("\n".join(new_hidden) + "\n")
    with open(SHOWN, "w", encoding="utf-8") as f:
        f.write("# Themes on psvt.ovh the Store shows: looked at and found fit (made by\n"
                "# switch32/store/make_themes.py). Any other theme stays out.\n")
        f.write("\n".join(str(n) for n in sorted(shown, reverse=True)) + "\n")
    print(f"{len(shown)} themes shown, {len(hidden)} kept out ({len(new_hidden)} new)")


def main():
    if len(sys.argv) < 3 or sys.argv[1] not in ("sheets", "decide"):
        print(__doc__)
        sys.exit(1)
    work = sys.argv[2]
    os.makedirs(work, exist_ok=True)
    if sys.argv[1] == "sheets":
        sheets(work, "--fresh" in sys.argv[3:], "--shown" in sys.argv[3:])
    else:
        labels, why, args = set(), "", sys.argv[3:]
        if "--why" in args:
            at = args.index("--why")
            why = args[at + 1] if at + 1 < len(args) else ""
            args = args[:at] + args[at + 2:]
        for arg in args:
            labels |= {int(x) for x in arg.split(",") if x.strip()}
        decide(work, labels, why)


if __name__ == "__main__":
    main()
