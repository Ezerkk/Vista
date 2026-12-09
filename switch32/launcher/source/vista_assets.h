/*
 * vista_assets.h -- puts the core's static files (assets/) from a romfs on the SD
 * card, for the launcher and for Software Update.
 *
 * assets/.files lists them, a hash and a path a line (build.sh). The card keeps the
 * list of what it has, after the stamp it belongs to, so an update writes only the
 * files that changed. Without a list that fits the card's stamp (a copy cut short, or
 * one an older Vista made), what is on the card is compared instead; so are all files
 * of a vista.nro that carries no list.
 * The stamp goes first and comes back last: without it the launcher does this again.
 */
#pragma once

#include <dirent.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>

#include <switch.h>

typedef struct {
  const char *hash, *path;
} VistaAsset;

typedef struct {
  VistaAsset *files; /* by path, as strcmp orders them */
  int count;
} VistaAssetList;

/* The files of one folder on the card. */
typedef struct {
  char path[FS_MAX_PATH];
  FsDirectoryEntry *files;
  int count, room;
  int made; /* its folders were made, if it needed them */
} VistaAssetDir;

/* A whole file, with a 0 after it. NULL: it could not be read. */
static char *vista_assets_read(const char *path, size_t *len) {
  FILE *f = fopen(path, "rb");
  if (!f)
    return NULL;
  fseek(f, 0, SEEK_END);
  const long n = ftell(f);
  fseek(f, 0, SEEK_SET);
  char *data = n >= 0 ? malloc((size_t)n + 1) : NULL;
  if (data && fread(data, 1, (size_t)n, f) != (size_t)n) {
    free(data);
    data = NULL;
  }
  fclose(f);
  if (data) {
    data[n] = 0;
    *len = (size_t)n;
  }
  return data;
}

/* Cuts `text` ("<64 hex digits> ./<path>" a line) up into a list. */
static int vista_assets_parse(char *text, VistaAssetList *list) {
  int lines = 0;
  for (const char *c = text; *c; c++)
    lines += *c == '\n';
  list->count = 0;
  list->files = malloc(sizeof *list->files * (size_t)(lines + 1));
  if (!list->files)
    return -1;
  for (char *line = text, *end; (end = strchr(line, '\n')); line = end + 1) {
    *end = 0;
    if (end - line > 67 && line[64] == ' ' && line[65] == '.' && line[66] == '/') {
      line[64] = 0;
      list->files[list->count++] = (VistaAsset){ line, line + 67 };
    }
  }
  return 0;
}

/* A list of what is under `from`/`folder`, without hashes, added to `text`. */
static char *vista_assets_walk(const char *from, const char *folder, char *text) {
  char path[FS_MAX_PATH + 16], line[FS_MAX_PATH + 80];
  snprintf(path, sizeof path, "%s/%s", from, folder);
  DIR *d = opendir(path);
  for (struct dirent *e; d && (e = readdir(d));) {
    struct stat st;
    if (e->d_name[0] == '.')
      continue;
    snprintf(path, sizeof path, "%s/%s%s", from, folder, e->d_name);
    if (stat(path, &st) != 0)
      continue;
    if (S_ISDIR(st.st_mode)) {
      snprintf(path, sizeof path, "%s%s/", folder, e->d_name);
      text = vista_assets_walk(from, path, text);
      continue;
    }
    snprintf(line, sizeof line, "%064d ./%s%s\n", 0, folder, e->d_name);
    char *more = realloc(text, (text ? strlen(text) : 0) + strlen(line) + 1);
    if (!more)
      break;
    strcpy(text ? more + strlen(more) : more, line);
    text = more;
  }
  if (d)
    closedir(d);
  return text;
}

static int vista_assets_by_path(const void *a, const void *b) {
  return strcmp(((const VistaAsset *)a)->path, ((const VistaAsset *)b)->path);
}

static void vista_assets_look(FsFileSystem *card, const char *path, VistaAssetDir *dir) {
  snprintf(dir->path, sizeof dir->path, "%s", path);
  dir->count = dir->made = 0;
  FsDir d;
  if (R_FAILED(fsFsOpenDirectory(card, dir->path, FsDirOpenMode_ReadFiles, &d)))
    return;
  for (;;) {
    if (dir->room - dir->count < 64) {
      FsDirectoryEntry *more = realloc(dir->files, sizeof *more * (size_t)(dir->room + 256));
      if (!more)
        break; /* the files it misses are written again */
      dir->files = more;
      dir->room += 256;
    }
    s64 got = 0;
    if (R_FAILED(fsDirRead(&d, &got, 64, dir->files + dir->count)) || got <= 0)
      break;
    dir->count += (int)got;
  }
  fsDirClose(&d);
}

/* How big a file is on the card, -1: it is not there. */
static s64 vista_assets_size(const VistaAssetDir *dir, const char *name) {
  for (int i = 0; i < dir->count; i++)
    if (!strcasecmp(dir->files[i].name, name))
      return dir->files[i].file_size;
  return -1;
}

/* Writes a file of `size` in one go; `old` is its size on the card now (-1: none). */
static Result vista_assets_write(FsFileSystem *card, const char *path, s64 old, const void *data, s64 size) {
  char p[FS_MAX_PATH] = { 0 };
  snprintf(p, sizeof p, "%s", path);
  Result rc = 0;
  if (old >= 0 && old != size) {
    rc = fsFsDeleteFile(card, p);
    old = -1;
  }
  if (R_SUCCEEDED(rc) && old < 0) {
    rc = fsFsCreateFile(card, p, size, 0);
    /* A file missed by vista_assets_look() (e.g. realloc/read cut short) may already exist. */
    if (R_FAILED(rc) && R_SUCCEEDED(fsFsDeleteFile(card, p)))
      rc = fsFsCreateFile(card, p, size, 0);
  }
  FsFile f;
  if (R_FAILED(rc) || R_FAILED(rc = fsFsOpenFile(card, p, FsOpenMode_Write, &f)))
    return rc;
  if (size > 0)
    rc = fsFileWrite(&f, 0, data, (u64)size, FsWriteOption_None);
  fsFileClose(&f);
  return rc;
}

/* Makes the folders of `path` (a file's) that are not there. */
static void vista_assets_folders(const char *path) {
  char p[FS_MAX_PATH + 16];
  snprintf(p, sizeof p, "%s", path);
  for (char *slash = strchr(p, '/'); slash && (slash = strchr(slash + 1, '/'));) {
    *slash = 0;
    mkdir(p, 0777);
    *slash = '/';
  }
}

/* Brings the assets in `to` (on the SD card) up to those in `from`. 0: done; -1: not,
 * and `why` says what stopped it. */
static int vista_assets_install(const char *from, const char *to, void (*progress)(void *user, int done, int total), void *user, char *why,
    size_t why_cap) {
  char path[FS_MAX_PATH + 16], target[FS_MAX_PATH + 16], base[FS_MAX_PATH] = { 0 };
  size_t stamp_len = 0, text_len = 0, old_stamp_len = 0, old_len = 0;
  snprintf(path, sizeof path, "%s/.stamp", from);
  char *stamp = vista_assets_read(path, &stamp_len);
  snprintf(path, sizeof path, "%s/.files", from);
  char *text = vista_assets_read(path, &text_len);
  const int listed = text != NULL;
  if (!listed && (text = vista_assets_walk(from, "", NULL)))
    text_len = strlen(text);
  /* What the card keeps: the stamp, then the list as it was read. */
  char *kept = stamp && text ? malloc(stamp_len + text_len + 1) : NULL;
  VistaAssetList want = { 0 }, have = { 0 };
  VistaAssetDir dir = { 0 };
  FsFileSystem *card = NULL;
  int rc = -1;
  if (kept) {
    memcpy(kept, stamp, stamp_len);
    memcpy(kept + stamp_len, text, text_len);
  }
  if (!kept || vista_assets_parse(text, &want) || want.count == 0)
    snprintf(why, why_cap, "%s could not be read", from);
  else if (fsdevTranslatePath(to, &card, base) != 0)
    snprintf(why, why_cap, "%s is not on the SD card", to);
  else
    rc = 0;

  snprintf(path, sizeof path, "%s/.stamp", to);
  char *old_stamp = vista_assets_read(path, &old_stamp_len);
  snprintf(target, sizeof target, "%s/.files", to);
  char *old = vista_assets_read(target, &old_len);
  const int known = listed && old && old_stamp && old_stamp_len > 0 && old_len > old_stamp_len && !memcmp(old, old_stamp, old_stamp_len)
      && vista_assets_parse(old + old_stamp_len, &have) == 0;
  if (rc == 0) {
    vista_assets_folders(path);
    remove(path);
    remove(target);
  }

  for (int i = 0; rc == 0 && i < want.count; i++) {
    const VistaAsset *asset = &want.files[i];
    snprintf(path, sizeof path, "%s/%s", from, asset->path);
    snprintf(target, sizeof target, "%s/%s", base, asset->path);
    char *name = strrchr(target, '/');
    *name++ = 0;
    if (strcmp(target, dir.path))
      vista_assets_look(card, target, &dir);
    const s64 there = vista_assets_size(&dir, name);
    name[-1] = '/';

    struct stat st;
    char *data = NULL;
    size_t size = 0;
    int same = stat(path, &st) == 0 && there == (s64)st.st_size;
    if (same && known) {
      const VistaAsset *before = bsearch(asset, have.files, (size_t)have.count, sizeof *asset, vista_assets_by_path);
      same = before && !strcmp(before->hash, asset->hash);
    }
    if (!same || !known)
      data = vista_assets_read(path, &size);
    char on_card[FS_MAX_PATH + 16];
    snprintf(on_card, sizeof on_card, "%s/%s", to, asset->path);
    if (same && !known) {
      size_t card_size = 0;
      char *now = vista_assets_read(on_card, &card_size);
      same = data && now && card_size == size && !memcmp(now, data, size);
      free(now);
    }
    if (!same) {
      if (dir.count == 0 && !dir.made) {
        vista_assets_folders(on_card);
        dir.made = 1;
      }
      const Result written = data ? vista_assets_write(card, target, there, data, (s64)size) : MAKERESULT(Module_Libnx, LibnxError_IoError);
      if (R_FAILED(written)) {
        snprintf(why, why_cap, "%s could not be %s (0x%X)", data ? on_card : path, data ? "written" : "read", (unsigned)written);
        rc = -1;
      }
    }
    free(data);
    if (rc == 0 && progress)
      progress(user, i + 1, want.count);
  }

  /* The list, then the stamp. */
  for (int i = listed ? 0 : 1; rc == 0 && i < 2; i++) {
    snprintf(target, sizeof target, "%s/%s", base, i ? ".stamp" : ".files");
    const Result written = vista_assets_write(card, target, -1, i ? stamp : kept, (s64)(i ? stamp_len : stamp_len + text_len));
    if (R_FAILED(written)) {
      snprintf(why, why_cap, "%s could not be written (0x%X)", target, (unsigned)written);
      rc = -1;
    }
  }
  free(dir.files);
  free(have.files);
  free(want.files);
  free(old);
  free(old_stamp);
  free(kept);
  free(text);
  free(stamp);
  return rc;
}
