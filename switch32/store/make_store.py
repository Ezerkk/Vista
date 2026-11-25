#!/usr/bin/env python3
"""Builds the Store's catalog of Vita ports (data/store/ports.json + icons).

The ports are the GitHub star list "Vita Ports" by es0tericsnake
(github.com/stars/es0tericsnake/lists/vita-ports). For each one: its latest
release, and for each .vpk in it the title ID, version and icon from the
VPK's own sce_sys (read with HTTP range requests: only the zip's directory
and those two small files are fetched, not the whole VPK).

Needs the GitHub CLI signed in (the list is read through GraphQL).
Usage: make_store.py <out dir>   (default: ../../data/store)
"""
import io
import json
import os
import struct
import subprocess
import sys
import urllib.request
import zipfile

LIST_OWNER, LIST_SLUG = "es0tericsnake", "vita-ports"
QUERY = """query($owner: String!) { user(login: $owner) { lists(first: 20) { nodes { slug items(first: 100) { nodes {
  ... on Repository { nameWithOwner name description url stargazerCount pushedAt
    owner { login }
    latestRelease { tagName publishedAt url releaseAssets(first: 100) { nodes { name size downloadUrl } } } } } } } } } }"""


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


def read_vpk(url):
    """Title ID, version, title and icon PNG of a VPK, or None."""
    try:
        with zipfile.ZipFile(RangeFile(url)) as z:
            names = {n.lower(): n for n in z.namelist()}
            info = sfo(z.read(names["sce_sys/param.sfo"])) if "sce_sys/param.sfo" in names else {}
            icon = z.read(names["sce_sys/icon0.png"]) if "sce_sys/icon0.png" in names else None
            return info, icon
    except Exception as error:  # a damaged or unusual file: listed without its details
        print(f"   ! {url}: {error}", file=sys.stderr)
        return None, None


def main():
    out = sys.argv[1] if len(sys.argv) > 1 else os.path.join(os.path.dirname(__file__), "..", "..", "data", "store")
    os.makedirs(os.path.join(out, "icons"), exist_ok=True)
    raw = subprocess.run(["gh", "api", "graphql", "-f", f"query={QUERY}", "-f", f"owner={LIST_OWNER}"],
                         check=True, capture_output=True, text=True).stdout
    lists = json.loads(raw)["data"]["user"]["lists"]["nodes"]
    repos = next(l for l in lists if l["slug"] == LIST_SLUG)["items"]["nodes"]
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
        if release:
            entry.update(tag=release["tagName"], published=release["publishedAt"], release_url=release["url"])
            vpks = [a for a in release["releaseAssets"]["nodes"] if a["name"].lower().endswith(".vpk")]
            entry["kind"] = "vpk" if vpks else "pc"
            print(f"{repo['nameWithOwner']}: {release['tagName']}, {len(vpks)} vpk")
            for asset in vpks:
                info, icon = read_vpk(asset["downloadUrl"])
                item = {"name": asset["name"], "size": asset["size"], "url": asset["downloadUrl"]}
                if info:
                    item.update(title_id=info.get("TITLE_ID", ""), app_ver=info.get("APP_VER", ""), title=info.get("TITLE", ""))
                if icon and "icon" not in entry:
                    name = repo["nameWithOwner"].replace("/", "_") + ".png"
                    with open(os.path.join(out, "icons", name), "wb") as f:
                        f.write(icon)
                    entry["icon"] = "icons/" + name
                entry["assets"].append(item)
            # The game's own name, when its VPK gives one.
            titles = [a.get("title") for a in entry["assets"] if a.get("title")]
            if titles:
                entry["title"] = titles[0]
        ports.append(entry)
    ports.sort(key=lambda p: (p.get("title") or p["name"]).lower())
    with open(os.path.join(out, "ports.json"), "w") as f:
        json.dump({"source": f"github.com/stars/{LIST_OWNER}/lists/{LIST_SLUG}", "ports": ports}, f, indent=1, ensure_ascii=False)
    print(f"{len(ports)} ports -> {out}")


if __name__ == "__main__":
    main()
