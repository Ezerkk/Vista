#!/usr/bin/env python3
"""Builds the Store's catalog of Vita ports (data/store/ports.json + icons).

The ports are the GitHub star list "Vita Ports" by es0tericsnake
(github.com/stars/es0tericsnake/lists/vita-ports). For each one: its latest
release, and for each .vpk in it the title ID, version and icon from the
VPK's own sce_sys (read with HTTP range requests: only the zip's directory
and those few small files are fetched, not the whole VPK), and its LiveArea
background as the Store's picture of it (art/, a 640-wide JPEG made with
macOS's sips). How often each port's releases were downloaded comes from
GitHub's releases; what each port is and which of the player's own files it
needs comes from descriptions.json (written from the ports' READMEs).

Needs the GitHub CLI signed in (the list is read through GraphQL).
Usage: make_store.py <out dir>   (default: ../../data/store)
"""
import io
import json
import re
import os
import struct
import subprocess
import sys
import tempfile
import urllib.request
import zipfile

LIST_OWNER, LIST_SLUG = "es0tericsnake", "vita-ports"
# Ports the star list does not have (extra_repos.json says where they come from).
EXTRA_REPOS = json.load(open(os.path.join(os.path.dirname(os.path.abspath(__file__)), "extra_repos.json")))["repos"]
QUERY = """query($owner: String!) { user(login: $owner) { lists(first: 20) { nodes { slug items(first: 100) { nodes {
  ... on Repository { nameWithOwner name description url stargazerCount pushedAt
    owner { login }
    latestRelease { tagName publishedAt url releaseAssets(first: 100) { nodes { name size downloadUrl } } } } } } } } } }"""


REPO_QUERY = """query($owner: String!, $name: String!) { repository(owner: $owner, name: $name) {
  nameWithOwner name description url stargazerCount pushedAt
  owner { login }
  latestRelease { tagName publishedAt url releaseAssets(first: 100) { nodes { name size downloadUrl } } } } }"""


class RangeFile(io.RawIOBase):
    """A remote file read with HTTP Range requests, 64 KiB at a time."""

    BLOCK = 65536

    def __init__(self, url):
        self.url, self.pos, self.blocks = url, 0, {}
        req = urllib.request.Request(url, headers={"Range": "bytes=0-0", "User-Agent": "vista-store"})
        with urllib.request.urlopen(req, timeout=60) as r:
            self.url = r.geturl()  # past GitHub's redirect
            self.size = int(r.headers["Content-Range"].split("/")[1])

    def readable(self):
        return True

    def seekable(self):
        return True

    def tell(self):
        return self.pos

    def seek(self, offset, whence=0):
        self.pos = offset if whence == 0 else self.pos + offset if whence == 1 else self.size + offset
        return self.pos

    def _block(self, n):
        if n not in self.blocks:
            start = n * self.BLOCK
            end = min(self.size, start + self.BLOCK) - 1
            req = urllib.request.Request(self.url, headers={"Range": f"bytes={start}-{end}", "User-Agent": "vista-store"})
            with urllib.request.urlopen(req, timeout=60) as r:
                self.blocks[n] = r.read()
        return self.blocks[n]

    def read(self, n=-1):
        if n < 0:
            n = self.size - self.pos
        out = bytearray()
        while n > 0 and self.pos < self.size:
            block = self._block(self.pos // self.BLOCK)
            at = self.pos % self.BLOCK
            take = block[at:at + n]
            out += take
            self.pos += len(take)
            n -= len(take)
        return bytes(out)

    def readinto(self, b):
        data = self.read(len(b))
        b[:len(data)] = data
        return len(data)


def sfo(data):
    """param.sfo's keys and values."""
    magic, version, key_table, data_table, count = struct.unpack_from("<4sIIII", data, 0)
    if magic != b"\0PSF":
        return {}
    out = {}
    for i in range(count):
        key_off, fmt, length, _max, data_off = struct.unpack_from("<HHIII", data, 20 + i * 16)
        key = data[key_table + key_off:data.index(b"\0", key_table + key_off)].decode()
        raw = data[data_table + data_off:data_table + data_off + length]
        out[key] = struct.unpack("<I", raw[:4])[0] if fmt == 0x0404 else raw.rstrip(b"\0").decode("utf-8", "replace")
    return out


LIVEAREA = "sce_sys/livearea/contents/"


def livearea_background(z, names):
    """The LiveArea's background picture (template.xml's, else bg.png/bg0.png)."""
    wanted = []
    if LIVEAREA + "template.xml" in names:
        xml = z.read(names[LIVEAREA + "template.xml"]).decode("utf-8", "replace")
        for block in xml.split("<livearea-background")[1:2]:
            start = block.find("<image")
            if start >= 0:
                start = block.find(">", start) + 1
                wanted.append(block[start:block.find("<", start)].strip().lower())
    wanted += ["bg.png", "bg0.png"]
    for name in wanted:
        if name and LIVEAREA + name in names:
            return z.read(names[LIVEAREA + name])
    return None


def read_vpk(url):
    """Title ID, version, title, icon PNG and LiveArea background of a VPK."""
    try:
        with zipfile.ZipFile(RangeFile(url)) as z:
            names = {n.lower(): n for n in z.namelist()}
            info = sfo(z.read(names["sce_sys/param.sfo"])) if "sce_sys/param.sfo" in names else {}
            icon = z.read(names["sce_sys/icon0.png"]) if "sce_sys/icon0.png" in names else None
            return info, icon, livearea_background(z, names)
    except Exception as error:  # a damaged or unusual file: listed without its details
        print(f"   ! {url}: {error}", file=sys.stderr)
        return None, None, None


def save_art(picture, path):
    """A LiveArea background as a 640-wide JPEG (sips, which macOS has)."""
    with tempfile.NamedTemporaryFile(suffix=".png") as f:
        f.write(picture)
        f.flush()
        done = subprocess.run(["sips", "-s", "format", "jpeg", "-s", "formatOptions", "82", "--resampleWidth", "640", f.name, "--out", path],
                              capture_output=True)
    # A plain template background (one dark wash) says nothing of the game:
    # it compresses to a few KB, and the Store shows the port's icon instead.
    if done.returncode == 0 and os.path.exists(path) and os.path.getsize(path) < 15000:
        os.remove(path)
        return False
    return done.returncode == 0 and os.path.exists(path)


def plain(markdown, limit=900):
    """Release notes as plain text: no Markdown marks, links as their words."""
    text = markdown or ""
    text = re.sub(r"<!--.*?-->", "", text, flags=re.S)
    text = re.sub(r"!\[[^\]]*\]\([^)]*\)", "", text)  # pictures
    text = re.sub(r"\[([^\]]*)\]\([^)]*\)", r"\1", text)  # links: their words
    text = re.sub(r"<[^>]+>", "", text)  # HTML
    lines = []
    for line in text.replace("\r", "").split("\n"):
        line = line.strip()
        line = re.sub(r"^#+\s*", "", line)
        line = re.sub(r"^[-*+]\s+", "\u2022 ", line)
        line = line.replace("**", "").replace("__", "").replace("`", "")
        if line.startswith("|") or set(line) <= set("-=*_ "):
            continue  # tables and rules
        if line or (lines and lines[-1]):
            lines.append(line)
    text = "\n".join(lines).strip()
    if len(text) > limit:
        text = text[:limit].rsplit(" ", 1)[0].rstrip(".,;:") + "\u2026"
    return text


def releases(repo, vpk_only):
    """Every release's downloads, added up (GitHub counts each asset's; for a
    port with VPKs only theirs: some projects release for many systems), and
    the newest releases' notes for its version history."""
    total, page, history = 0, 1, []
    while page < 10:
        raw = subprocess.run(["gh", "api", f"repos/{repo}/releases?per_page=100&page={page}"], capture_output=True, text=True)
        if raw.returncode != 0:
            break
        found = json.loads(raw.stdout)
        total += sum(a.get("download_count", 0) for r in found for a in r.get("assets", [])
                     if not vpk_only or a.get("name", "").lower().endswith(".vpk"))
        for r in found:
            if len(history) < 12 and not r.get("draft"):
                history.append({"tag": r.get("tag_name", ""), "name": (r.get("name") or "").strip(),
                                "published": r.get("published_at") or "", "notes": plain(r.get("body"))})
        if len(found) < 100:
            break
        page += 1
    return total, history


def main():
    out = sys.argv[1] if len(sys.argv) > 1 else os.path.join(os.path.dirname(__file__), "..", "..", "data", "store")
    os.makedirs(os.path.join(out, "icons"), exist_ok=True)
    os.makedirs(os.path.join(out, "art"), exist_ok=True)
    described = os.path.join(os.path.dirname(os.path.abspath(__file__)), "descriptions.json")
    descriptions = json.load(open(described)) if os.path.exists(described) else {}
    raw = subprocess.run(["gh", "api", "graphql", "-f", f"query={QUERY}", "-f", f"owner={LIST_OWNER}"],
                         check=True, capture_output=True, text=True).stdout
    lists = json.loads(raw)["data"]["user"]["lists"]["nodes"]
    repos = next(l for l in lists if l["slug"] == LIST_SLUG)["items"]["nodes"]
    listed = {repo["nameWithOwner"].lower() for repo in repos if repo}
    for extra in EXTRA_REPOS:
        if extra.lower() in listed:
            continue
        owner, name = extra.split("/", 1)
        raw = subprocess.run(["gh", "api", "graphql", "-f", f"query={REPO_QUERY}", "-f", f"owner={owner}", "-f", f"name={name}"],
                             check=True, capture_output=True, text=True).stdout
        repo = json.loads(raw)["data"]["repository"]
        # A moved repository answers under its new name, which may be listed already.
        if repo and repo["nameWithOwner"].lower() not in listed:
            listed.add(repo["nameWithOwner"].lower())
            repos.append(repo)
    ports = []
    for repo in repos:
        if not repo:
            continue
        release = repo.get("latestRelease")
        entry = {
            "repo": repo["nameWithOwner"], "name": repo["name"], "author": repo["owner"]["login"],
            "description": (repo.get("description") or "").strip(), "url": repo["url"],
            "stars": repo["stargazerCount"], "kind": "source", "assets": [],
        }
        # What it is and what the player brings (descriptions.json).
        about = descriptions.get(repo["nameWithOwner"], {})
        # A port's own name for the game when its VPK has none worth showing,
        # and how the console looks up its official art (SteamGridDB) when
        # the VPK has no picture: by Steam app ID, else by name and year.
        for key in ("steam", "art_search", "art_year"):
            if about.get(key):
                entry[key] = about[key]
        # Its LiveArea picture says little of the game (a plain backdrop):
        # the official art is shown instead when the console can fetch it.
        if about.get("official_art"):
            entry["prefer_official"] = True
        # Its place on the Store LiveArea's wall of pictures (1 first), when it has one.
        if about.get("showcase"):
            entry["showcase"] = about["showcase"]
        for key in ("summary", "needs", "size", "size_bytes", "data_folder", "free", "category"):
            if about.get(key) not in (None, ""):
                entry["needs_size" if key == "size" else "needs_bytes" if key == "size_bytes" else key] = about[key]
        if release:
            entry.update(tag=release["tagName"], published=release["publishedAt"], release_url=release["url"])
            vpks = [a for a in release["releaseAssets"]["nodes"] if a["name"].lower().endswith(".vpk")]
            entry["kind"] = "vpk" if vpks else "pc"
            entry["downloads"], entry["releases"] = releases(repo["nameWithOwner"], bool(vpks))
            print(f"{repo['nameWithOwner']}: {release['tagName']}, {len(vpks)} vpk")
            for asset in vpks:
                info, icon, background = read_vpk(asset["downloadUrl"])
                item = {"name": asset["name"], "size": asset["size"], "url": asset["downloadUrl"]}
                if info:
                    item.update(title_id=info.get("TITLE_ID", ""), app_ver=info.get("APP_VER", ""), title=info.get("TITLE", ""))
                if icon and "icon" not in entry:
                    name = repo["nameWithOwner"].replace("/", "_") + ".png"
                    with open(os.path.join(out, "icons", name), "wb") as f:
                        f.write(icon)
                    entry["icon"] = "icons/" + name
                if background and "art" not in entry:
                    name = repo["nameWithOwner"].replace("/", "_") + ".jpg"
                    if save_art(background, os.path.join(out, "art", name)):
                        entry["art"] = "art/" + name
                entry["assets"].append(item)
            # The game's own name, when its VPK gives one.
            titles = [a.get("title") for a in entry["assets"] if a.get("title")]
            if titles:
                entry["title"] = titles[0]
        if about.get("title"):
            entry["title"] = about["title"]
        ports.append(entry)
    ports.sort(key=lambda p: (p.get("title") or p["name"]).lower())
    with open(os.path.join(out, "ports.json"), "w") as f:
        json.dump({"source": f"github.com/stars/{LIST_OWNER}/lists/{LIST_SLUG} + extra_repos.json", "ports": ports}, f, indent=1, ensure_ascii=False)
    print(f"{len(ports)} ports -> {out}")


if __name__ == "__main__":
    main()
