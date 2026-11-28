/* vista_move.h -- Vista's folder on the SD card was sdmc:/switch/vita3k32 and is
 * sdmc:/switch/vista. The first start of a build with the new name (the
 * launcher, or the core if it starts first) moves the old folder's contents
 * into the new one: renames on the same card, nothing is copied. The old
 * folder's .nro files stay where they are (a HOME menu icon may still start
 * one); the old folder goes once it is empty. The HOME menu shortcuts' files
 * are pointed at Vista's new NRO, and sdmc:/switch/vista/.remake_shortcuts
 * asks the home screen to make the shortcuts again, as their programs read
 * the old folder. Shared by the 64-bit launcher and the 32-bit core. MIT.
 */
#ifndef VISTA_MOVE_H
#define VISTA_MOVE_H

#include <dirent.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>
#include <unistd.h>

#ifndef VISTA_DIR /* a test may point these elsewhere */
#define VISTA_DIR "sdmc:/switch/vista"
#define VISTA_OLD_DIR "sdmc:/switch/vita3k32"
#define VISTA_SWITCH_DIR "sdmc:/switch"
#endif
#define VISTA_NRO VISTA_DIR "/vista.nro"
#define VISTA_OLD_NRO VISTA_OLD_DIR "/vita3k32.nro"
#define VISTA_REMAKE_FLAG VISTA_DIR "/.remake_shortcuts"
/* The move is done: later starts leave the old folder alone (what it still holds
 * could not be merged, and moving it again re-made the shortcuts every start). */
#define VISTA_MOVED_MARK VISTA_DIR "/.moved_from_vita3k32"

static inline int vista_is_dir(const char *path) {
  struct stat st;
  return stat(path, &st) == 0 && S_ISDIR(st.st_mode);
}

static inline int vista_exists(const char *path) {
  struct stat st;
  return stat(path, &st) == 0;
}

/* `from` into `to`: a rename where `to` is free; folders on both sides are
 * merged entry by entry (the new layout's empty folders, made by a copied
 * SD_CARD); a file already at `to` is kept and `from` stays. Returns the
 * entries left behind. */
static int vista_move_into(const char *from, const char *to, int depth) {
  if (!vista_exists(to))
    return rename(from, to) == 0 ? 0 : 1;
  if (depth > 8 || !vista_is_dir(from) || !vista_is_dir(to))
    return 1;
  DIR *d = opendir(from);
  if (!d)
    return 1;
  /* The names first: a folder is not read while it changes. */
  char **names = NULL;
  int count = 0, cap = 0;
  struct dirent *e;
  while ((e = readdir(d))) {
    if (!strcmp(e->d_name, ".") || !strcmp(e->d_name, ".."))
      continue;
    if (count == cap) {
      cap = cap ? cap * 2 : 32;
      char **grown = (char **)realloc(names, sizeof(char *) * (size_t)cap);
      if (!grown)
        break;
      names = grown;
    }
    names[count++] = strdup(e->d_name);
  }
  closedir(d);
  int left = 0;
  for (int i = 0; i < count; i++) {
    char a[768], b[768];
    snprintf(a, sizeof a, "%s/%s", from, names[i]);
    snprintf(b, sizeof b, "%s/%s", to, names[i]);
    left += vista_move_into(a, b, depth + 1);
    free(names[i]);
  }
  free(names);
  if (!left)
    rmdir(from);
  return left;
}

/* A shortcut's file, "<nro>\0<arguments>\0": its NRO (also inside the
 * arguments) becomes `nro`. */
static void vista_repoint_shortcut(const char *path, const char *nro) {
  FILE *f = fopen(path, "rb");
  if (!f)
    return;
  char buf[4096] = { 0 };
  size_t n = fread(buf, 1, sizeof buf - 1, f);
  fclose(f);
  const char *old_nro = buf;
  const size_t old_len = strlen(old_nro);
  if (!old_len || old_len + 1 >= n)
    return;
  const char *args = buf + old_len + 1;
  char out[4096];
  size_t o = 0;
  o += (size_t)snprintf(out + o, sizeof out - o, "%s", nro) + 1;
  /* The arguments start with the NRO, quoted or not; the rest is kept. */
  const char *rest = args;
  if (*rest == '"') {
    const char *end = strchr(rest + 1, '"');
    rest = end ? end + 1 : rest + strlen(rest);
  } else if (!strncmp(rest, old_nro, old_len)) {
    rest += old_len;
  }
  const int quote = strpbrk(nro, " \t") != NULL;
  o += (size_t)snprintf(out + o, sizeof out - o, quote ? "\"%s\"%s" : "%s%s", nro, rest) + 1;
  if (o >= sizeof out)
    return;
  char tmp[800];
  snprintf(tmp, sizeof tmp, "%s.part", path);
  f = fopen(tmp, "wb");
  if (!f)
    return;
  const int ok = fwrite(out, 1, o, f) == o;
  if (fclose(f) == 0 && ok) {
    remove(path);
    rename(tmp, path);
  } else {
    remove(tmp);
  }
}

/* Moves the old folder's contents into the new one. `nro`: the NRO the
 * shortcuts start from now (the running one, or VISTA_NRO). Returns 1 if
 * anything was moved, 0 if there was nothing to move. */
static int vista_move_old_folder(const char *nro) {
  if (!vista_is_dir(VISTA_OLD_DIR) || vista_exists(VISTA_MOVED_MARK))
    return 0;
  DIR *d = opendir(VISTA_OLD_DIR);
  if (!d)
    return 0;
  char names[256][256];
  int count = 0;
  struct dirent *e;
  while (count < 256 && (e = readdir(d))) {
    if (!strcmp(e->d_name, ".") || !strcmp(e->d_name, ".."))
      continue;
    const size_t len = strlen(e->d_name);
    if (len > 4 && !strcasecmp(e->d_name + len - 4, ".nro"))
      continue; /* an icon may still start it */
    snprintf(names[count++], sizeof names[0], "%s", e->d_name);
  }
  closedir(d);
  if (!count)
    return 0;
  mkdir(VISTA_SWITCH_DIR, 0777);
  mkdir(VISTA_DIR, 0777);
  int left = 0, shortcuts_moved = 0;
  for (int i = 0; i < count; i++) {
    char a[600], b[600];
    snprintf(a, sizeof a, VISTA_OLD_DIR "/%s", names[i]);
    snprintf(b, sizeof b, VISTA_DIR "/%s", names[i]);
    const int here = vista_move_into(a, b, 0);
    left += here;
    if (!strcmp(names[i], "forwarders") && !vista_exists(a))
      shortcuts_moved = 1; /* their files came over: their programs read the old folder */
  }
  rmdir(VISTA_OLD_DIR); /* only once nothing is left in it */

  /* Settings that name the old folder (the Vita drive, a wallpaper) name the new one. */
  FILE *cf = fopen(VISTA_DIR "/config.yml", "rb");
  if (cf) {
    fseek(cf, 0, SEEK_END);
    const long size = ftell(cf);
    fseek(cf, 0, SEEK_SET);
    char *text = size > 0 && size < (1 << 20) ? (char *)malloc((size_t)size + 1) : NULL;
    const int read_ok = text && fread(text, 1, (size_t)size, cf) == (size_t)size;
    fclose(cf);
    if (read_ok) {
      text[size] = 0;
      static const char from[] = "sdmc:/switch/vita3k32/", to[] = "sdmc:/switch/vista/";
      char *out = (char *)malloc((size_t)size * 2 + 1);
      size_t o = 0;
      int changed = 0;
      for (const char *p = text; *p;) {
        if (!strncmp(p, from, sizeof from - 1)) {
          memcpy(out + o, to, sizeof to - 1);
          o += sizeof to - 1;
          p += sizeof from - 1;
          changed = 1;
        } else {
          out[o++] = *p++;
        }
      }
      if (changed) {
        FILE *w = fopen(VISTA_DIR "/config.yml.part", "wb");
        if (w) {
          const int ok = fwrite(out, 1, o, w) == o;
          if (fclose(w) == 0 && ok) {
            remove(VISTA_DIR "/config.yml");
            rename(VISTA_DIR "/config.yml.part", VISTA_DIR "/config.yml");
          } else {
            remove(VISTA_DIR "/config.yml.part");
          }
        }
      }
      free(out);
    }
    free(text);
  }

  int shortcuts = 0;
  if ((d = opendir(VISTA_DIR "/forwarders"))) {
    while ((e = readdir(d))) {
      const size_t len = strlen(e->d_name);
      if (len <= 4 || strcasecmp(e->d_name + len - 4, ".cfg"))
        continue;
      char path[600];
      snprintf(path, sizeof path, VISTA_DIR "/forwarders/%s", e->d_name);
      vista_repoint_shortcut(path, nro && *nro ? nro : VISTA_NRO);
      shortcuts++;
    }
    closedir(d);
  }
  if (shortcuts && shortcuts_moved) {
    FILE *f = fopen(VISTA_REMAKE_FLAG, "wb");
    if (f)
      fclose(f);
  }
  FILE *mark = fopen(VISTA_MOVED_MARK, "wb");
  if (mark)
    fclose(mark);
  FILE *log = fopen(VISTA_DIR "/boot.log", "a");
  if (log) {
    fprintf(log, "---- moved " VISTA_OLD_DIR " into " VISTA_DIR " (%d entries, %d left behind, %d shortcuts%s)\n", count, left,
        shortcuts, shortcuts && shortcuts_moved ? " to make again" : "");
    fclose(log);
  }
  return 1;
}

#endif
