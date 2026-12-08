/* Vita3K 32-bit launcher -- the 64-bit NRO. Started from its own HOME-menu
 * forwarder icon, it installs the 32-bit Vita3K core (romfs:/vita3k32.nsp) as
 * that icon's ExeFS override, atmosphere/contents/<icon>/exefs.nsp, copies the
 * core's assets (romfs:/assets) to sdmc:/switch/vista/assets, and restarts
 * into the core, as the 32-bit ports' launchers do. Started from the Homebrew
 * Menu over a game (R held while starting it), it does the same for that game
 * for the time Vista runs (vista_takeover.h): no icon, no signature patches.
 * Anywhere else (the Album's Homebrew Menu is an applet) Vista cannot run: it
 * offers to put its icon on the HOME Menu (icon.h).
 * fwd_mine.h and dcr_exefs.h are android32's. MIT.
 */
#include <dirent.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <switch.h>

#include "dcr_exefs.h"
#include "fwd_mine.h"
#include "icon.h"
#include "vista_move.h"
#include "vista_takeover.h"
#include "music.h"
#include "ui.h"

#define NSP_PATH "romfs:/vita3k32.nsp"
#define ASSETS_SRC "romfs:/assets"
#define DATA_DIR VISTA_DIR
#define ASSETS_DST DATA_DIR "/assets"
#define STAMP_NAME ".stamp"

static PadState g_pad;

/* One line in the core's start-up log, so it shows the launcher's part too. */
static void boot_note(const char *what) {
  FILE *f = fopen(DATA_DIR "/boot.log", "a");
  if (f) {
    fprintf(f, "---- launcher: %s\n", what);
    fclose(f);
  }
}

static void wait_exit(void) {
  ui_hint('+', "Exit");
  while (appletMainLoop()) {
    padUpdate(&g_pad);
    if (padGetButtonsDown(&g_pad) & HidNpadButton_Plus)
      break;
    svcSleepThread(16000000ll);
  }
}

static uint8_t *read_file(const char *path, size_t *len) {
  FILE *f = fopen(path, "rb");
  if (!f)
    return NULL;
  fseek(f, 0, SEEK_END);
  long n = ftell(f);
  fseek(f, 0, SEEK_SET);
  uint8_t *b = n > 0 ? malloc((size_t)n) : NULL;
  if (b && fread(b, 1, (size_t)n, f) != (size_t)n) {
    free(b);
    b = NULL;
  }
  fclose(f);
  *len = b ? (size_t)n : 0;
  return b;
}

static int write_file(const char *path, const uint8_t *d, size_t len) {
  char tmp[FS_MAX_PATH];
  snprintf(tmp, sizeof tmp, "%s.part", path);
  FILE *f = fopen(tmp, "wb");
  if (!f)
    return -1;
  int ok = fwrite(d, 1, len, f) == len;
  if (fclose(f) != 0)
    ok = 0;
  if (ok) {
    remove(path);
    ok = rename(tmp, path) == 0;
  }
  if (!ok)
    remove(tmp);
  return ok ? 0 : -1;
}

/* 1 if `path` holds exactly `len` bytes equal to `d`. */
static int same_file(const char *path, const uint8_t *d, size_t len) {
  size_t cur_len = 0;
  uint8_t *cur = read_file(path, &cur_len);
  int same = cur && cur_len == len && !memcmp(cur, d, len);
  free(cur);
  return same;
}

/* 0: installed or already current (*changed says which); -1: failed. */
static int install_core(uint64_t tid, int *changed) {
  size_t nsp_len = 0, out_len = 0;
  uint8_t *nsp = read_file(NSP_PATH, &nsp_len), *out = NULL;
  *changed = 0;
  if (!nsp || exefs_build_override(nsp, nsp_len, tid, &out, &out_len)) {
    ui_set("Vista could not start", "This launcher's copy of the core is missing or damaged. Copy vista.nro onto the SD card again.");
    free(nsp);
    return -1;
  }
  free(nsp);
  char dir[96], path[128];
  snprintf(dir, sizeof dir, "sdmc:/atmosphere/contents/%016lX", tid);
  snprintf(path, sizeof path, "%s/exefs.nsp", dir);
  if (same_file(path, out, out_len)) {
    free(out);
    return 0;
  }
  mkdir("sdmc:/atmosphere", 0777);
  mkdir("sdmc:/atmosphere/contents", 0777);
  mkdir(dir, 0777);
  int rc = write_file(path, out, out_len);
  free(out);
  if (rc) {
    char line[192];
    snprintf(line, sizeof line, "Could not write %s.", path);
    ui_set("Vista could not start", line);
    return -1;
  }
  *changed = 1;
  return 0;
}

/* Copies the tree at `src` into `dst` (directories created), skipping the
 * stamp, which is written last. -1 on the first failure. */
/* How many files are under `dir` (for the copy's progress). */
static int count_tree(const char *dir) {
  DIR *d = opendir(dir);
  if (!d)
    return 0;
  int n = 0;
  struct dirent *e;
  while ((e = readdir(d))) {
    if (!strcmp(e->d_name, ".") || !strcmp(e->d_name, ".."))
      continue;
    char s[FS_MAX_PATH];
    snprintf(s, sizeof s, "%s/%s", dir, e->d_name);
    struct stat st;
    if (stat(s, &st) == 0)
      n += S_ISDIR(st.st_mode) ? count_tree(s) : 1;
  }
  closedir(d);
  return n;
}

static int g_total_files = 1;

static int copy_tree(const char *src, const char *dst, int *files) {
  DIR *d = opendir(src);
  if (!d)
    return -1;
  mkdir(dst, 0777);
  int rc = 0;
  struct dirent *e;
  while (rc == 0 && (e = readdir(d))) {
    if (!strcmp(e->d_name, ".") || !strcmp(e->d_name, "..") || !strcmp(e->d_name, STAMP_NAME))
      continue;
    char s[FS_MAX_PATH], t[FS_MAX_PATH];
    snprintf(s, sizeof s, "%s/%s", src, e->d_name);
    snprintf(t, sizeof t, "%s/%s", dst, e->d_name);
    struct stat st;
    if (stat(s, &st) != 0) {
      rc = -1;
    } else if (S_ISDIR(st.st_mode)) {
      rc = copy_tree(s, t, files);
    } else {
      size_t len = 0;
      uint8_t *b = read_file(s, &len);
      /* an empty file reads back as NULL */
      rc = (b || st.st_size == 0) && write_file(t, b ? b : (const uint8_t *)"", len) == 0 ? 0 : -1;
      free(b);
      if (rc == 0) {
        (*files)++;
        char label[64];
        snprintf(label, sizeof label, "%d of %d files", *files, g_total_files);
        ui_progress((float)*files / (float)g_total_files, label);
      } else {
        char line[FS_MAX_PATH + 32];
        snprintf(line, sizeof line, "Could not copy %s.", t);
        ui_add(line);
      }
    }
  }
  closedir(d);
  return rc;
}

/* The core's static assets (builtin shaders, data, icons). Copied when the
 * stamp in the romfs differs from the SD card's. */
static int install_assets(void) {
  size_t stamp_len = 0;
  uint8_t *stamp = read_file(ASSETS_SRC "/" STAMP_NAME, &stamp_len);
  if (!stamp) {
    ui_set("Vista could not start", "This launcher's copy of the core's assets is missing. Copy vista.nro onto the SD card again.");
    return -1;
  }
  int rc = 0;
  if (!same_file(ASSETS_DST "/" STAMP_NAME, stamp, stamp_len)) {
    ui_set("Updating Vista", "Getting the new version ready. This takes a moment, once.");
    g_total_files = count_tree(ASSETS_SRC);
    if (g_total_files < 1)
      g_total_files = 1;
    ui_progress(0.f, "Copying files");
    music_start();
    int files = 0;
    remove(ASSETS_DST "/" STAMP_NAME);
    rc = copy_tree(ASSETS_SRC, ASSETS_DST, &files);
    if (rc == 0)
      rc = write_file(ASSETS_DST "/" STAMP_NAME, stamp, stamp_len);
    if (rc == 0)
      ui_progress(1.f, "Done");
    music_stop();
  }
  free(stamp);
  return rc;
}

/* 1 if the ExeFS at `path` is this core: its main.npdm is named "vita32k3". */
static int is_core_override(const char *path) {
  size_t len = 0;
  uint8_t *pfs = read_file(path, &len);
  const uint8_t *npdm;
  size_t npdm_len;
  int ours = pfs && exefs_find(pfs, len, "main.npdm", &npdm, &npdm_len) == 0 && npdm_len >= 0x30 &&
             !memcmp(npdm, "META", 4) && !strncmp((const char *)npdm + 0x20, "vita32k3", 16);
  free(pfs);
  return ours;
}

/* The core installed on forwarder icons (atmosphere/contents/05.../exefs.nsp). */
static int find_cores(char found[8][96]) {
  int n = 0;
  DIR *d = opendir("sdmc:/atmosphere/contents");
  struct dirent *e;
  while (d && n < 8 && (e = readdir(d))) {
    if (strlen(e->d_name) != 16 || strncmp(e->d_name, "05", 2))
      continue;
    snprintf(found[n], sizeof found[n], "sdmc:/atmosphere/contents/%s/exefs.nsp", e->d_name);
    if (is_core_override(found[n]))
      n++;
  }
  if (d)
    closedir(d);
  return n;
}

/* Where Vista cannot run: A puts its icon on the HOME Menu. X takes the core off
 * the icons that have it, so each installs this build the next time it starts
 * (for when an installed core cannot update itself). Returns on +. */
static void offer_icon(const char *self, int applet) {
  static char cores[8][96];
  const int core_count = find_cores(cores);
  if (icon_exists()) {
    ui_set("Vista is on the HOME Menu", "Close this and start Vista from its icon there.");
    ui_hint('+', "Exit");
    if (core_count)
      ui_add_hint('X', "Repair");
    ui_add_hint('A', "Install again");
  } else {
    ui_set("Add Vista to the HOME Menu", applet
        ? "Vista is open in applet mode, which has too little memory to run it.\n"
          "Install its icon on the HOME Menu, then start Vista from there. This needs sigpatches."
        : "Vista cannot run from here. Install its icon on the HOME Menu, then start Vista from there. This needs sigpatches.");
    ui_add("Without sigpatches: hold R while starting any game, then open Vista in the Homebrew Menu.");
    ui_hint('+', "Exit");
    if (core_count)
      ui_add_hint('X', "Repair");
    ui_add_hint('A', "Install");
  }
  int done = 0;
  while (appletMainLoop()) {
    padUpdate(&g_pad);
    const u64 down = padGetButtonsDown(&g_pad);
    if (down & HidNpadButton_Plus)
      return;
    if (done) {
      svcSleepThread(16000000ll);
      continue;
    }
    if (down & HidNpadButton_A) {
      ui_hint(0, NULL);
      ui_set("Installing Vista's icon", "");
      vista_move_old_folder(self);
      mkdir("sdmc:/switch", 0777);
      mkdir(DATA_DIR, 0777);
      char error[256];
      if (icon_install(self, error, sizeof error) == 0) {
        boot_note("put Vista's icon on the HOME Menu");
        ui_set("Vista is on the HOME Menu", "Close this and start Vista from its icon there. Its first start takes a moment longer.");
        ui_hint('+', "Exit");
        done = 1;
      } else {
        boot_note(error);
        ui_set("The icon could not be installed", error);
        ui_hint('+', "Exit");
        ui_add_hint('A', "Try again");
      }
    } else if ((down & HidNpadButton_X) && core_count) {
      ui_set("Repaired", "");
      for (int i = 0; i < core_count; i++) {
        char line[160];
        snprintf(line, sizeof line, "%s %s", remove(cores[i]) == 0 ? "Removed the core from" : "Could not remove the core from", cores[i]);
        ui_add(line);
      }
      ui_add("Start Vista from its HOME Menu icon: it installs this version.");
      ui_hint('+', "Exit");
      done = 1;
    }
    svcSleepThread(16000000ll);
  }
}

/* A start over a game left Vista on another game (it was closed by the HOME
 * menu, then that game was not started again): that game gets itself back. */
static void takeover_clean_other(uint64_t tid) {
  const uint64_t old = vista_takeover_game();
  if (!old || old == tid)
    return;
  char path[96];
  vista_takeover_override_path(old, path, sizeof path);
  if (is_core_override(path)) {
    remove(path);
    boot_note("over a game: removed Vista from the game it ran over before");
  }
  remove(VISTA_TAKEOVER_GAME);
}

/* Over game `tid`: Vista as its ExeFS override for this run, then into it.
 * Returns only when that failed (the screen says why). */
/* The NRO this launcher ran from, for the core's own updates (it replaces
 * this file with the new release's): switch32_vista_nro in the core. */
static void note_self(const char *self) {
  if (strncmp(self, "sdmc:/", 6) != 0)
    return;
  FILE *f = fopen(DATA_DIR "/.launcher_nro", "wb");
  if (f) {
    fputs(self, f);
    fclose(f);
  }
}

/* A HOME Menu icon whose override (Vista's core) is in place, yet this launcher
 * runs: that start went past it. Holding R opens the Homebrew Menu over any title
 * (and Vista picked from it lands here), holding L turns mods off. Starting the
 * icon again uses the override; a second time within a few seconds means
 * Atmosphere won't, and the screen says why. */
#define ICON_RESTART DATA_DIR "/.icon_restart"

static int icon_restarted_just_now(uint64_t tid) {
  FILE *f = fopen(ICON_RESTART, "rb");
  if (!f)
    return 0;
  unsigned long long saved_tid = 0, saved_ns = 0;
  const int n = fscanf(f, "%llx %llu", &saved_tid, &saved_ns);
  fclose(f);
  remove(ICON_RESTART);
  const unsigned long long now = armTicksToNs(armGetSystemTick());
  return n == 2 && saved_tid == tid && now >= saved_ns && now - saved_ns < 20000000000ull;
}

static void note_icon_restart(uint64_t tid) {
  FILE *f = fopen(ICON_RESTART, "wb");
  if (f) {
    fprintf(f, "%016llx %llu\n", (unsigned long long)tid, (unsigned long long)armTicksToNs(armGetSystemTick()));
    fclose(f);
  }
}

static void start_over_game(uint64_t tid, const char *self) {
  char path[96];
  vista_takeover_override_path(tid, path, sizeof path);
  takeover_clean_other(tid);
  /* The game's own ExeFS mod stays: Vista would replace it, then delete it. */
  struct stat st;
  if (stat(path, &st) == 0 && !is_core_override(path)) {
    ui_set("Vista could not start over this game",
           "It has an ExeFS mod of its own (atmosphere/contents/<its id>/exefs.nsp).\n"
           "Hold R while starting another game, then open Vista here.");
    return;
  }
  int changed = 0;
  vista_move_old_folder(self);
  mkdir("sdmc:/switch", 0777);
  mkdir(DATA_DIR, 0777);
  mkdir(DATA_DIR "/install", 0777);
  if (install_assets() != 0) {
    ui_add("The files could not be put on the SD card. Is it full, or locked?");
    return;
  }
  if (install_core(tid, &changed) != 0)
    return;
  note_self(self);
  if (vista_takeover_note_game(tid) != 0 || vista_takeover_mark_restart() != 0) {
    remove(path);
    ui_set("Vista could not start", "Could not write to sdmc:/switch/vista. Is the SD card full, or locked?");
    return;
  }
  boot_note("installed the core over a game (started from the Homebrew Menu), restarting into it");
  ui_set("Starting Vista", "");
  svcSleepThread(250000000ll);
  ui_fade(0.f, 1.f, 450);
  romfsExit();
  ui_exit();
  Result rc = appletRestartProgram(NULL, 0);
  /* Still here: give the game back. */
  remove(VISTA_TAKEOVER_RESTART);
  remove(path);
  remove(VISTA_TAKEOVER_GAME);
  romfsInit();
  ui_init();
  char line[128];
  snprintf(line, sizeof line, "Restarting did not work (0x%x): close this and try again.", rc);
  ui_set("Vista could not start", line);
}

int main(int argc, char **argv) {
  ui_init();
  padConfigureInput(8, HidNpadStyleSet_NpadStandard);
  padInitializeAny(&g_pad);
  romfsInit();
  ui_fade(1.f, 1.f, 16); /* it comes out of black, as Vista does */
  ui_set("Starting Vista", "");
  ui_fade(1.f, 0.f, 320);

  const char *self = argc > 0 && argv[0] ? argv[0] : "";
  u64 tid = 0;
  svcGetInfo(&tid, InfoType_ProgramId, CUR_PROCESS_HANDLE, 0);
  const int application = appletGetAppletType() == AppletType_Application;
  const int in_05 = application && exefs_is_forwarder_tid(tid);
  int changed = 0;
  if (application && !in_05 && tid) {
    /* The Homebrew Menu over a game: Vista runs in that game's place. */
    start_over_game(tid, self);
    wait_exit();
  } else if (!in_05 || !(fwd_is_mine(self) || fwd_cfg_is_mine(self, tid))) {
    offer_icon(self, !application);
  } else if (vista_move_old_folder(self), mkdir("sdmc:/switch", 0777), mkdir(DATA_DIR, 0777), mkdir(DATA_DIR "/install", 0777),
             install_assets() != 0) {
    ui_add("The files could not be put on the SD card. Is it full, or locked?");
    wait_exit();
  } else if (install_core(tid, &changed) != 0) {
    wait_exit();
  } else if (!changed && icon_restarted_just_now(tid)) {
    char line[256];
    snprintf(line, sizeof line, "Vista is installed for this icon (sdmc:/atmosphere/contents/%016lX/exefs.nsp), but Atmosphere started the launcher instead, twice.", tid);
    ui_set("Vista could not start", line);
    ui_add("Start the icon without holding a button: R opens the Homebrew Menu instead, L turns mods off.");
    ui_add("If it still happens, Atmosphere's override_config.ini may be turning mods off.");
    boot_note("the icon's override is in place but the launcher ran twice in a row");
    wait_exit();
  } else {
    if (changed) {
      boot_note("installed the core, restarting into it");
    } else {
      /* Most often R was held (the Homebrew Menu, then Vista from it): again, without it. */
      note_icon_restart(tid);
      boot_note("the icon's override is in place but the launcher ran (R or L held?), restarting into it");
    }
    ui_set("Starting Vista", "");
    svcSleepThread(250000000ll);
    /* Into black: Vista's home screen comes out of it (its entrance). */
    ui_fade(0.f, 1.f, 450);
    romfsExit();
    ui_exit();
    Result rc = appletRestartProgram(NULL, 0);
    ui_init();
    char line[128];
    snprintf(line, sizeof line, "Restarting did not work (0x%x): close this and start the icon again.", rc);
    ui_set("Vista could not start", line);
    wait_exit();
    ui_exit();
    return 0;
  }
  romfsExit();
  ui_exit();
  return 0;
}
