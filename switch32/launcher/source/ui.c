/* The launcher's screen (ui.h): the home screen's look, drawn on the CPU.
 * The text is the Switch's own font (pl), rasterised with stb_truetype
 * (public domain / MIT, Sean Barrett). Without a framebuffer it falls back to
 * the console. MIT.
 */
#include <math.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <switch.h>

#define STB_TRUETYPE_IMPLEMENTATION
#define STBTT_STATIC
#include "stb_truetype.h"

#include "ui.h"

#define W 1280
#define H 720
#define MAX_LINES 10

static Framebuffer g_fb;
static float g_fade = 0.f; /* 0: the card as it is; 1: black */
static int g_ready, g_console, g_font_ok, g_pl;
static uint32_t *g_sky, *g_frost; /* the background, and a blurred copy for the glass */
static stbtt_fontinfo g_font;
static char g_title[128], g_lines[MAX_LINES][192], g_label[128];
#define MAX_HINTS 3
static struct {
  char button, label[48];
} g_hints[MAX_HINTS]; /* from the right */
static int g_hint_count;
static int g_count;
static float g_done = -1.f;
static u64 g_last_present;

static float clampf(float v, float lo, float hi) { return v < lo ? lo : v > hi ? hi : v; }

/* RGBA8888 in memory: R, G, B, A. */
static inline uint32_t pack(int r, int g, int b) { return (uint32_t)r | ((uint32_t)g << 8) | ((uint32_t)b << 16) | 0xFF000000u; }

static inline void blend(uint32_t *p, float r, float g, float b, float a) {
  if (a <= 0.f)
    return;
  if (a > 1.f)
    a = 1.f;
  const uint32_t d = *p;
  const float dr = (float)(d & 0xFF), dg = (float)((d >> 8) & 0xFF), db = (float)((d >> 16) & 0xFF);
  *p = pack((int)(dr + (r - dr) * a), (int)(dg + (g - dg) * a), (int)(db + (b - db) * a));
}

/* The sky, as the home screen's "aero" wallpaper: deep blue to teal, light
 * from the top right, ribbons of light and a few bubbles. Made once. */
static void make_sky(void) {
  for (int y = 0; y < H; y++) {
    const float t = (float)y / (H - 1);
    const float r = 8 + (18 - 8) * t, g = 38 + (118 - 38) * t, b = 78 + (146 - 78) * t;
    for (int x = 0; x < W; x++) {
      const float dx = (x - 1040.f) / 620.f, dy = (y + 120.f) / 520.f;
      const float glow = 0.32f * expf(-(dx * dx + dy * dy));
      float lr = r + (200 - r) * glow, lg = g + (235 - g) * glow, lb = b + (255 - b) * glow;
      /* Ribbons of light across the lower half. */
      for (int k = 0; k < 3; k++) {
        const float cy = 455.f + k * 46.f + (34.f - k * 8.f) * sinf(x / (230.f + k * 70.f) + k * 1.7f) + 18.f * sinf(x / 97.f + k);
        const float d = y - cy;
        const float a = 0.5f * expf(-d * d / (2.f * 2.2f * 2.2f)) + 0.07f * expf(-d * d / (2.f * 38.f * 38.f));
        lr += (255 - lr) * a * (k == 0 ? 1.f : 0.6f);
        lg += (255 - lg) * a * (k == 0 ? 1.f : 0.6f);
        lb += (255 - lb) * a * (k == 0 ? 1.f : 0.6f);
      }
      g_sky[y * W + x] = pack((int)clampf(lr, 0, 255), (int)clampf(lg, 0, 255), (int)clampf(lb, 0, 255));
    }
  }
  static const float bubbles[][3] = { { 92, 150, 46 }, { 196, 96, 22 }, { 1150, 210, 30 }, { 1210, 560, 40 }, { 70, 600, 28 },
    { 640, 660, 18 }, { 880, 90, 14 }, { 330, 640, 12 }, { 1060, 640, 20 }, { 470, 70, 26 } };
  for (size_t i = 0; i < sizeof bubbles / sizeof bubbles[0]; i++) {
    const float cx = bubbles[i][0], cy = bubbles[i][1], rad = bubbles[i][2];
    for (int y = (int)(cy - rad - 3); y <= (int)(cy + rad + 3); y++)
      for (int x = (int)(cx - rad - 3); x <= (int)(cx + rad + 3); x++) {
        if (x < 0 || y < 0 || x >= W || y >= H)
          continue;
        const float d = sqrtf((x - cx) * (x - cx) + (y - cy) * (y - cy));
        const float ring = expf(-(d - rad) * (d - rad) / (2.f * 1.1f * 1.1f)) * 0.42f;
        const float fill = d < rad ? 0.05f : 0.f;
        const float hx = x - (cx - rad * 0.38f), hy = y - (cy - rad * 0.45f);
        const float shine = expf(-(hx * hx + hy * hy) / (2.f * (rad * 0.16f) * (rad * 0.16f))) * 0.5f;
        blend(&g_sky[y * W + x], 255, 255, 255, ring + fill + shine);
      }
  }
}

/* A box blur of the sky (three passes each way), for the glass. */
static void make_frost(void) {
  uint32_t *a = g_frost, *b = malloc((size_t)W * H * 4);
  memcpy(a, g_sky, (size_t)W * H * 4);
  if (!b)
    return;
  const int R = 14;
  for (int pass = 0; pass < 3; pass++) {
    for (int y = 0; y < H; y++) { /* rows: a -> b */
      int sr = 0, sg = 0, sb = 0;
      for (int x = -R; x <= R; x++) {
        const uint32_t p = a[y * W + (x < 0 ? 0 : x)];
        sr += p & 0xFF, sg += (p >> 8) & 0xFF, sb += (p >> 16) & 0xFF;
      }
      for (int x = 0; x < W; x++) {
        b[y * W + x] = pack(sr / (2 * R + 1), sg / (2 * R + 1), sb / (2 * R + 1));
        const uint32_t out = a[y * W + (x - R < 0 ? 0 : x - R)], in = a[y * W + (x + R + 1 >= W ? W - 1 : x + R + 1)];
        sr += (int)(in & 0xFF) - (int)(out & 0xFF), sg += (int)((in >> 8) & 0xFF) - (int)((out >> 8) & 0xFF);
        sb += (int)((in >> 16) & 0xFF) - (int)((out >> 16) & 0xFF);
      }
    }
    for (int x = 0; x < W; x++) { /* columns: b -> a */
      int sr = 0, sg = 0, sb = 0;
      for (int y = -R; y <= R; y++) {
        const uint32_t p = b[(y < 0 ? 0 : y) * W + x];
        sr += p & 0xFF, sg += (p >> 8) & 0xFF, sb += (p >> 16) & 0xFF;
      }
      for (int y = 0; y < H; y++) {
        a[y * W + x] = pack(sr / (2 * R + 1), sg / (2 * R + 1), sb / (2 * R + 1));
        const uint32_t out = b[(y - R < 0 ? 0 : y - R) * W + x], in = b[(y + R + 1 >= H ? H - 1 : y + R + 1) * W + x];
        sr += (int)(in & 0xFF) - (int)(out & 0xFF), sg += (int)((in >> 8) & 0xFF) - (int)((out >> 8) & 0xFF);
        sb += (int)((in >> 16) & 0xFF) - (int)((out >> 16) & 0xFF);
      }
    }
  }
  free(b);
}

/* How far a pixel is outside a rounded rectangle (below zero: inside). */
static float distance_out(float px, float py, float x, float y, float w, float h, float r) {
  const float cx = x + w * 0.5f, cy = y + h * 0.5f;
  const float qx = fabsf(px - cx) - (w * 0.5f - r), qy = fabsf(py - cy) - (h * 0.5f - r);
  const float ox = qx > 0 ? qx : 0, oy = qy > 0 ? qy : 0;
  return sqrtf(ox * ox + oy * oy) + (qx > qy ? (qx < 0 ? qx : 0) : (qy < 0 ? qy : 0)) - r;
}

/* How much of a pixel is inside a rounded rectangle (0..1). */
static float coverage(float px, float py, float x, float y, float w, float h, float r) {
  return clampf(0.5f - distance_out(px, py, x, y, w, h, r), 0.f, 1.f);
}

typedef struct {
  uint32_t *px;
  int stride; /* in pixels */
} Target;

static void fill_round(Target *t, float x, float y, float w, float h, float r, float cr, float cg, float cb, float top_a, float bottom_a) {
  for (int py = (int)y; py < (int)(y + h + 1); py++) {
    if (py < 0 || py >= H)
      continue;
    const float k = (py - y) / h, a = top_a + (bottom_a - top_a) * clampf(k, 0, 1);
    for (int pxi = (int)x; pxi < (int)(x + w + 1); pxi++) {
      if (pxi < 0 || pxi >= W)
        continue;
      const float c = coverage(pxi + 0.5f, py + 0.5f, x, y, w, h, r);
      if (c > 0.f)
        blend(&t->px[py * t->stride + pxi], cr, cg, cb, a * c);
    }
  }
}

/* A soft shadow: dark under the shape, fading out over `spread` pixels around it. */
static void soft_shadow(Target *t, float x, float y, float w, float h, float r, float spread, float alpha) {
  for (int py = (int)(y - spread); py < (int)(y + h + spread + 1); py++) {
    if (py < 0 || py >= H)
      continue;
    /* Rows beside the shape's straight sides: only its edges (the card covers the rest). */
    const int sides = py > y + r && py < y + h - r - 1;
    for (int pxi = (int)(x - spread); pxi < (int)(x + w + spread + 1); pxi++) {
      if (sides && pxi == (int)(x + r))
        pxi = (int)(x + w - r);
      if (pxi < 0 || pxi >= W)
        continue;
      const float d = distance_out(pxi + 0.5f, py + 0.5f, x, y, w, h, r);
      if (d >= spread)
        continue;
      const float k = d <= 0.f ? 1.f : 1.f - d / spread;
      blend(&t->px[py * t->stride + pxi], 0, 0, 0, alpha * k * k);
    }
  }
}

/* Frosted glass: the blurred sky through it, a tint, light along its top. */
static void glass(Target *t, float x, float y, float w, float h, float r, float dark) {
  for (int py = (int)y; py < (int)(y + h + 1); py++) {
    if (py < 0 || py >= H)
      continue;
    const float k = clampf((py - y) / h, 0, 1);
    for (int pxi = (int)x; pxi < (int)(x + w + 1); pxi++) {
      if (pxi < 0 || pxi >= W)
        continue;
      const float c = coverage(pxi + 0.5f, py + 0.5f, x, y, w, h, r);
      if (c <= 0.f)
        continue;
      uint32_t *p = &t->px[py * t->stride + pxi];
      const uint32_t f = g_frost[py * W + pxi];
      blend(p, (float)(f & 0xFF), (float)((f >> 8) & 0xFF), (float)((f >> 16) & 0xFF), c);
      blend(p, 6, 22, 44, c * (dark + 0.12f * k));
      blend(p, 255, 255, 255, c * 0.10f * (1.f - k) * (1.f - k));
      /* The rim. */
      const float inner = coverage(pxi + 0.5f, py + 0.5f, x + 1.5f, y + 1.5f, w - 3.f, h - 3.f, r - 1.5f);
      blend(p, 255, 255, 255, (c - inner) * (0.45f - 0.25f * k));
    }
  }
}

/* UTF-8 to code points. */
static const char *next_cp(const char *s, int *cp) {
  const unsigned char c = (unsigned char)*s;
  if (c < 0x80) {
    *cp = c;
    return s + 1;
  }
  if ((c >> 5) == 6 && s[1]) {
    *cp = ((c & 0x1F) << 6) | (s[1] & 0x3F);
    return s + 2;
  }
  if ((c >> 4) == 14 && s[1] && s[2]) {
    *cp = ((c & 0x0F) << 12) | ((s[1] & 0x3F) << 6) | (s[2] & 0x3F);
    return s + 3;
  }
  *cp = '?';
  return s + 1;
}

static float measure(const char *s, float size) {
  if (!g_font_ok)
    return 0.f;
  const float scale = stbtt_ScaleForPixelHeight(&g_font, size);
  float w = 0.f;
  int prev = 0, cp;
  while (*s) {
    s = next_cp(s, &cp);
    int adv, lsb;
    stbtt_GetCodepointHMetrics(&g_font, cp, &adv, &lsb);
    if (prev)
      w += scale * stbtt_GetCodepointKernAdvance(&g_font, prev, cp);
    w += adv * scale;
    prev = cp;
  }
  return w;
}

/* Text at a baseline; `align` 0 left, 1 centre, 2 right; `bold` draws it twice. */
static float text(Target *t, const char *s, float x, float baseline, float size, float r, float g, float b, float a, int align, int bold) {
  if (!g_font_ok)
    return 0.f;
  const float width = measure(s, size);
  if (align == 1)
    x -= width * 0.5f;
  else if (align == 2)
    x -= width;
  const float scale = stbtt_ScaleForPixelHeight(&g_font, size);
  int prev = 0, cp;
  float pen = x;
  while (*s) {
    s = next_cp(s, &cp);
    int adv, lsb;
    stbtt_GetCodepointHMetrics(&g_font, cp, &adv, &lsb);
    if (prev)
      pen += scale * stbtt_GetCodepointKernAdvance(&g_font, prev, cp);
    for (int pass = 0; pass <= bold; pass++) {
      const float at = pen + pass * 0.7f;
      int bw, bh, xoff, yoff;
      unsigned char *bm = stbtt_GetCodepointBitmapSubpixel(&g_font, scale, scale, at - floorf(at), 0.f, cp, &bw, &bh, &xoff, &yoff);
      if (bm) {
        for (int j = 0; j < bh; j++) {
          const int py = (int)baseline + yoff + j;
          if (py < 0 || py >= H)
            continue;
          for (int i = 0; i < bw; i++) {
            const int px = (int)floorf(at) + xoff + i;
            if (px >= 0 && px < W && bm[j * bw + i])
              blend(&t->px[py * t->stride + px], r, g, b, a * bm[j * bw + i] / 255.f);
          }
        }
        stbtt_FreeBitmap(bm, NULL);
      }
    }
    pen += adv * scale;
    prev = cp;
  }
  return width;
}

int ui_init(void) {
  g_sky = malloc((size_t)W * H * 4);
  g_frost = malloc((size_t)W * H * 4);
  if (g_sky && g_frost && R_SUCCEEDED(framebufferCreate(&g_fb, nwindowGetDefault(), W, H, PIXEL_FORMAT_RGBA_8888, 2))) {
    if (R_SUCCEEDED(framebufferMakeLinear(&g_fb))) {
      make_sky();
      make_frost();
      g_ready = 1;
    } else {
      framebufferClose(&g_fb);
    }
  }
  if (!g_ready) {
    consoleInit(NULL);
    g_console = 1;
    return -1;
  }
  PlFontData font;
  if (R_SUCCEEDED(plInitialize(PlServiceType_User))) {
    g_pl = 1;
    if (R_SUCCEEDED(plGetSharedFontByType(&font, PlSharedFontType_Standard)) && font.address &&
        stbtt_InitFont(&g_font, (const unsigned char *)font.address, 0))
      g_font_ok = 1;
  }
  return 0;
}

void ui_exit(void) {
  if (g_ready)
    framebufferClose(&g_fb);
  if (g_console)
    consoleExit(NULL);
  if (g_pl)
    plExit();
  free(g_sky);
  free(g_frost);
  g_sky = g_frost = NULL;
  g_ready = g_console = g_pl = g_font_ok = 0;
}

void ui_set(const char *title, const char *words) {
  snprintf(g_title, sizeof g_title, "%s", title ? title : "");
  g_count = 0;
  g_done = -1.f;
  g_label[0] = 0;
  if (g_console)
    printf("\n%s\n", g_title);
  if (words && *words) {
    char copy[1024];
    snprintf(copy, sizeof copy, "%s", words);
    for (char *line = strtok(copy, "\n"); line; line = strtok(NULL, "\n"))
      ui_add(line);
  }
  ui_present();
}

void ui_add(const char *line) {
  if (g_console)
    printf("%s\n", line);
  if (g_count == MAX_LINES) {
    memmove(g_lines[0], g_lines[1], sizeof g_lines[0] * (MAX_LINES - 1));
    g_count--;
  }
  snprintf(g_lines[g_count++], sizeof g_lines[0], "%s", line);
  ui_present();
}

void ui_progress(float done, const char *label) {
  g_done = done;
  snprintf(g_label, sizeof g_label, "%s", label ? label : "");
  /* A copy reports often: the screen is drawn at most 25 times a second. */
  const u64 now = armGetSystemTick();
  if (g_ready && done >= 0.f && done < 1.f && armTicksToNs(now - g_last_present) < 40000000ull)
    return;
  ui_present();
}

void ui_hint(char button, const char *label) {
  g_hint_count = 0;
  if (label)
    ui_add_hint(button, label);
  else
    ui_present();
}

void ui_add_hint(char button, const char *label) {
  if (g_hint_count < MAX_HINTS) {
    g_hints[g_hint_count].button = button;
    snprintf(g_hints[g_hint_count++].label, sizeof g_hints[0].label, "%s", label);
  }
  if (g_console)
    printf("\n%c: %s\n", button, label);
  ui_present();
}

void ui_present(void) {
  if (g_console) {
    consoleUpdate(NULL);
    return;
  }
  if (!g_ready)
    return;
  u32 stride = 0;
  uint32_t *px = framebufferBegin(&g_fb, &stride);
  Target t = { px, (int)(stride / 4) };
  for (int y = 0; y < H; y++)
    memcpy(&px[y * t.stride], &g_sky[y * W], W * 4);

  /* The words wrap to the card; the card fits them. */
  const float cw = 820.f, pad = 48.f, max_w = cw - pad * 2.f;
  char wrapped[MAX_LINES * 3][192];
  int n = 0;
  for (int i = 0; i < g_count && n < MAX_LINES * 3; i++) {
    const char *s = g_lines[i];
    while (*s && n < MAX_LINES * 3) {
      char line[192];
      int len = 0, last_space = -1;
      while (s[len] && len < 190) {
        line[len] = s[len];
        line[len + 1] = 0;
        if (s[len] == ' ')
          last_space = len;
        if (measure(line, 19.f) > max_w && len > 0) {
          if (last_space > 0)
            len = last_space;
          break;
        }
        len++;
      }
      memcpy(wrapped[n], s, (size_t)len);
      wrapped[n][len] = 0;
      n++;
      s += len;
      while (*s == ' ')
        s++;
    }
  }
  const float ch = 132.f + n * 29.f + (g_done >= 0.f ? 74.f : 0.f) + 30.f;
  const float cx = (W - cw) * 0.5f, cy = (H - ch) * 0.5f - 10.f;
  soft_shadow(&t, cx + 6.f, cy + 14.f, cw - 12.f, ch - 8.f, 34.f, 26.f, 0.3f);
  glass(&t, cx, cy, cw, ch, 34.f, 0.36f);
  text(&t, "VISTA", cx + pad, cy + 56.f, 15.f, 120, 205, 255, 1.f, 0, 1);
  text(&t, g_title, cx + pad, cy + 100.f, 32.f, 255, 255, 255, 1.f, 0, 1);
  float y = cy + 140.f;
  for (int i = 0; i < n; i++) {
    text(&t, wrapped[i], cx + pad, y, 19.f, 255, 255, 255, 0.8f, 0, 0);
    y += 29.f;
  }
  if (g_done >= 0.f) {
    const float bx = cx + pad, bw = cw - pad * 2.f, by = y + 10.f;
    fill_round(&t, bx, by, bw, 8.f, 4.f, 255, 255, 255, 0.18f, 0.18f);
    const float fw = bw * clampf(g_done, 0.f, 1.f);
    if (fw > 1.f) {
      fill_round(&t, bx, by, fw < 8.f ? 8.f : fw, 8.f, 4.f, 70, 170, 245, 1.f, 1.f);
      fill_round(&t, bx, by, fw < 8.f ? 8.f : fw, 4.f, 2.f, 160, 225, 255, 0.7f, 0.7f);
    }
    char percent[16];
    snprintf(percent, sizeof percent, "%d%%", (int)(clampf(g_done, 0.f, 1.f) * 100.f + 0.5f));
    if (g_label[0])
      text(&t, g_label, bx, by + 38.f, 16.f, 255, 255, 255, 0.6f, 0, 0);
    text(&t, percent, bx + bw, by + 38.f, 16.f, 255, 255, 255, 0.75f, 2, 1);
  }
  if (g_hint_count) {
    /* The hints, as the home screen's dock: light discs with their letters. */
    float hw = 34.f;
    for (int i = 0; i < g_hint_count; i++)
      hw += 56.f + measure(g_hints[i].label, 19.f);
    const float hy = H - 66.f;
    float hx = W - 40.f - hw;
    glass(&t, hx, hy, hw, 46.f, 23.f, 0.4f);
    for (int i = g_hint_count - 1; i >= 0; i--) {
      char letter[2] = { g_hints[i].button, 0 };
      fill_round(&t, hx + 18.f, hy + 9.f, 28.f, 28.f, 14.f, 236, 242, 248, 1.f, 1.f);
      text(&t, letter, hx + 32.f, hy + 30.f, 18.f, 20, 30, 45, 1.f, 1, 1);
      hx += 56.f + text(&t, g_hints[i].label, hx + 56.f, hy + 30.f, 19.f, 255, 255, 255, 1.f, 0, 0);
    }
  }
  /* Towards black, for the fade between the launcher and Vista (ui_fade). */
  if (g_fade > 0.f) {
    const uint32_t keep = (uint32_t)((1.f - clampf(g_fade, 0.f, 1.f)) * 256.f);
    for (int y = 0; y < H; y++) {
      uint32_t *row = &px[y * t.stride];
      for (int x = 0; x < W; x++) {
        const uint32_t c = row[x];
        const uint32_t r = ((c & 0xFF) * keep) >> 8, g = (((c >> 8) & 0xFF) * keep) >> 8, b = (((c >> 16) & 0xFF) * keep) >> 8;
        row[x] = (c & 0xFF000000u) | (b << 16) | (g << 8) | r;
      }
    }
  }
  framebufferEnd(&g_fb);
  g_last_present = armGetSystemTick();
}

/* From black to the card (first) and to black at the end: from `from` to `to`
 * darkness over `ms`, so the launcher and Vista meet in black, without a cut. */
void ui_fade(float from, float to, int ms) {
  if (g_console || !g_ready)
    return;
  const int steps = ms / 16 > 1 ? ms / 16 : 1;
  for (int i = 1; i <= steps; i++) {
    const float k = (float)i / (float)steps;
    g_fade = from + (to - from) * (k * k * (3.f - 2.f * k));
    ui_present();
  }
  g_fade = to;
}
