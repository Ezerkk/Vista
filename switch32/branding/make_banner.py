#!/usr/bin/env python3
"""Vista's banners: the icon's sunset over the sea, widened, with the name.
banner (1280x640) is GitHub's link preview, banner-wide (1280x420) the
README's head. Writes .github/readme/<name>.svg and, with rsvg-convert, .png."""

import os
import subprocess

HERE = os.path.dirname(os.path.abspath(__file__))
OUT = os.path.normpath(os.path.join(HERE, "..", "..", ".github", "readme"))

# The sun's reflection: bars narrowing and fading down from the horizon (the icon's, to scale).
BARS = [(424, 0.95, 15), (418, 0.85, 14), (300, 0.75, 13), (216, 0.65, 12), (156, 0.55, 11), (112, 0.45, 10), (80, 0.35, 9), (58, 0.25, 8)]


def bars(HORIZON, SUN_X, SUN_R):
    out, y, k = [], HORIZON + 12, SUN_R / 176
    for i, (w, a, h) in enumerate(BARS):
        w, h = w * k * (0.98 if i == 0 else 1), h * k
        out.append(f'<rect x="{SUN_X - w / 2:.1f}" y="{y:.1f}" width="{w:.1f}" height="{h:.1f}" rx="{h / 2:.1f}" fill-opacity="{a}"/>')
        y += h + 10 * k
    return "\n    ".join(out)


def svg(W, H, HORIZON, SUN_X, SUN_R, TITLE_Y, TITLE, TAG_Y, TAG):
    return f'''<svg xmlns="http://www.w3.org/2000/svg" width="{W}" height="{H}" viewBox="0 0 {W} {H}">
  <!-- Vista's banner (switch32/branding/make_banner.py): the icon's sunset, widened. -->
  <defs>
    <linearGradient id="sky" x1="0" y1="0" x2="0" y2="{HORIZON}" gradientUnits="userSpaceOnUse">
      <stop offset="0" stop-color="#2a74df"/><stop offset="0.45" stop-color="#5ea4fb"/><stop offset="0.74" stop-color="#ffa894"/><stop offset="0.9" stop-color="#ffc47e"/><stop offset="1" stop-color="#ffdc8e"/>
    </linearGradient>
    <linearGradient id="sea" x1="0" y1="{HORIZON}" x2="0" y2="{H}" gradientUnits="userSpaceOnUse">
      <stop offset="0" stop-color="#3d9be6"/><stop offset="0.35" stop-color="#1f7bd0"/><stop offset="1" stop-color="#0d469a"/>
    </linearGradient>
    <radialGradient id="sun" cx="{SUN_X}" cy="{HORIZON - 30}" r="{SUN_R}" gradientUnits="userSpaceOnUse">
      <stop offset="0" stop-color="#ffffff"/><stop offset="0.5" stop-color="#fff1b8"/><stop offset="1" stop-color="#ffb45e"/>
    </radialGradient>
    <radialGradient id="glow" cx="{SUN_X}" cy="{HORIZON}" r="520" gradientUnits="userSpaceOnUse">
      <stop offset="0" stop-color="#ffc685" stop-opacity="0.8"/><stop offset="0.4" stop-color="#ffc685" stop-opacity="0.28"/><stop offset="1" stop-color="#ffc685" stop-opacity="0"/>
    </radialGradient>
    <linearGradient id="line" x1="0" y1="0" x2="{W}" y2="0" gradientUnits="userSpaceOnUse">
      <stop offset="0" stop-color="#ffffff" stop-opacity="0.25"/><stop offset="{SUN_X / W:.3f}" stop-color="#ffffff" stop-opacity="1"/><stop offset="1" stop-color="#ffffff" stop-opacity="0.3"/>
    </linearGradient>
    <radialGradient id="vignette" cx="{W / 2}" cy="{HORIZON}" r="900" gradientUnits="userSpaceOnUse">
      <stop offset="0.55" stop-color="#000" stop-opacity="0"/><stop offset="1" stop-color="#0a2a66" stop-opacity="0.4"/>
    </radialGradient>
    <clipPath id="above"><rect width="{W}" height="{HORIZON}"/></clipPath>
    <clipPath id="below"><rect y="{HORIZON}" width="{W}" height="{H - HORIZON}"/></clipPath>
    <filter id="b8" x="-20%" y="-50%" width="140%" height="200%"><feGaussianBlur stdDeviation="8"/></filter>
    <filter id="b36" x="-50%" y="-50%" width="200%" height="200%"><feGaussianBlur stdDeviation="36"/></filter>
    <filter id="shade" x="-10%" y="-30%" width="120%" height="160%">
      <feGaussianBlur in="SourceAlpha" stdDeviation="10"/><feOffset dy="4" result="s"/>
      <feFlood flood-color="#0a2a66" flood-opacity="0.35"/><feComposite in2="s" operator="in"/>
      <feMerge><feMergeNode/><feMergeNode in="SourceGraphic"/></feMerge>
    </filter>
  </defs>
  <rect width="{W}" height="{H}" fill="url(#sky)"/>
  <rect y="{HORIZON}" width="{W}" height="{H - HORIZON}" fill="url(#sea)"/>
  <rect width="{W}" height="{H}" fill="url(#glow)"/>
  <g clip-path="url(#above)">
    <circle cx="{SUN_X}" cy="{HORIZON}" r="{SUN_R * 1.42:.0f}" fill="#ffc685" fill-opacity="0.55" filter="url(#b36)"/>
    <circle cx="{SUN_X}" cy="{HORIZON}" r="{SUN_R}" fill="url(#sun)"/>
  </g>
  <g clip-path="url(#below)" fill="#fff0c4">
    {bars(HORIZON, SUN_X, SUN_R)}
  </g>
  <rect y="{HORIZON - 9}" width="{W}" height="18" fill="url(#line)" opacity="0.45" filter="url(#b8)"/>
  <rect y="{HORIZON - 3}" width="{W}" height="6" fill="url(#line)"/>
  <rect width="{W}" height="{H}" fill="url(#vignette)"/>
  <g filter="url(#shade)" fill="#ffffff">
    <text x="104" y="{TITLE_Y}" font-family="Avenir Next" font-weight="600" font-size="{TITLE}" letter-spacing="{TITLE * 0.17:.0f}">VISTA</text>
    <text x="{104 + TITLE * 0.05:.0f}" y="{TAG_Y}" font-family="Avenir Next" font-weight="500" font-size="{TAG}" letter-spacing="0.4" fill-opacity="0.95">The PlayStation Vita, native on the Nintendo Switch</text>
  </g>
</svg>
'''


BANNERS = {
    # name: width, height, horizon, sun x, sun radius, title baseline and size, tagline baseline and size
    "banner": (1280, 640, 410, 905, 112, 232, 128, 290, 27),
    "banner-wide": (1280, 420, 292, 920, 92, 168, 112, 220, 25),
}


def main():
    os.makedirs(OUT, exist_ok=True)
    for name, (w, h, *rest) in BANNERS.items():
        with open(os.path.join(OUT, name + ".svg"), "w", encoding="utf-8") as f:
            f.write(svg(w, h, *rest))
        subprocess.run(["rsvg-convert", "-w", str(w), "-h", str(h), name + ".svg", "-o", name + ".png"], check=True, cwd=OUT)


if __name__ == "__main__":
    main()
