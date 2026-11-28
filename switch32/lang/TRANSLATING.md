# Translating Vista's home screen

Vista is the PlayStation Vita on the original Nintendo Switch: its home screen
(bubbles of games, a Library, a Store of Vita ports, Settings, a first-start
setup) is modelled on the Vita's own system menus. It shows in the language
chosen in setup or in Settings › System › Language: the Vita's 20 languages.
The in-game quick menu (L + R + Plus: Resume, Home, Trophies, Settings,
Cheats) uses the same words, in the language the game runs in.

## Files

- `switch32/lang/strings.json`: the screen's and the quick menu's English words
  (key) and where they are used (value), made by `extract_strings.py`.
- `switch32/lang/store_strings.json`: the Store's descriptions of its ports
  (what each is, what files it needs, how big they are) and which port each is.
- A translation is one JSON object per language: every English key with its
  translation. The screen's go in `data/home/lang/<code>.json`, the Store's in
  `data/store/lang/<code>.json`.

Codes: ja Japanese, fr French, es Spanish, de German, it Italian, nl Dutch,
pt Portuguese (Portugal), ru Russian, ko Korean, zh-Hant Chinese (Traditional),
zh-Hans Chinese (Simplified), fi Finnish, sv Swedish, da Danish, no Norwegian
(Bokmål), pl Polish, pt-BR Portuguese (Brazil), tr Turkish. English (US and UK)
is the text as written.

## Rules

- Keep the parts: `{}` takes the next part in order; `{0}` to `{9}` take a part
  by its place and may be moved to where the language puts it. Every part the
  English has, the translation has, once.
  - `{0} {1}, {2}` is a date: month (its translated abbreviation), day, year.
    Write it the way the language writes dates (`{1} {0} {2}`, `{2}年{0}{1}日`).
  - `{}: {}` is a hint of the quick menu: a button and what it does
    ("A: open"). Write the colon as the language does (fr `{}\u00a0: {}`,
    zh `{}：{}`). The actions (open, back, toggle, save, change) are lowercase
    in English because they follow it; write them as the language would there.
- Keep spaces at the start and end of a string, line breaks, and the
  separators `·`, `›`, `—`.
- Leave as they are: product and project names (Vista, Vita3K, Vita3K-nx,
  vita2hos, Nintendo Switch, Switch, PlayStation, PS Vita, Vita, Horizon,
  SteamGridDB, GitHub, vitaGL, PIB Configuration Tool, sphaira, tico),
  file and folder names and paths (`switch/vita3k32/install`, `ux0:data/...`,
  `vita3k.log`, `steamgriddb.txt`, `.pkg`, `.vpk`, `work.bin`, `PSVUPDAT.PUP`),
  button letters (A, B, X, Y, L, R, ZL, ZR, +, −), and game titles (use a
  game's official title in that language's market when it has one).
- Use the platforms' own terms in that language: Nintendo's for the HOME Menu
  (ja "HOMEメニュー", fr "menu HOME", de "HOME-Menü"...), Sony's for LiveArea,
  trophies (Platinum, Gold, Silver, Bronze), system software.
- Write as the Vita's and the Switch's own menus do in that language: short,
  plain, calm; no exclamation marks; the same form of address they use.
- Sizes and numbers as the language writes them ("about 1.2 GB" -> "environ
  1,2 Go").
- Compatibility levels (Playable, Ingame +, Ingame −, Menu, Intro, Bootable,
  Nothing) are short category names.

## Checking

    python3 switch32/lang/check_lang.py data/home/lang/<code>.json switch32/lang/strings.json
    python3 switch32/lang/check_lang.py data/store/lang/<code>.json switch32/lang/store_strings.json

Both must report 0 problems.
