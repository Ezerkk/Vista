/* Vita3K 32-bit launcher -- the 64-bit NRO. Started from its own HOME-menu
 * forwarder icon, it installs the 32-bit Vita3K core (romfs:/vita3k32.nsp) as
 * that icon's ExeFS override, atmosphere/contents/<icon>/exefs.nsp, copies the
 * core's assets (romfs:/assets) to sdmc:/switch/vita3k32/assets, and restarts
 * into the core, as the 32-bit ports' launchers do. fwd_mine.h and
 * dcr_exefs.h are android32's. MIT.
 */
#include <dirent.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <switch.h>

#include "dcr_exefs.h"
#include "fwd_mine.h"

#define NSP_PATH "romfs:/vita3k32.nsp"
#define ASSETS_SRC "romfs:/assets"
#define DATA_DIR "sdmc:/switch/vita3k32"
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
  printf("\nPress + to exit.\n");
  while (appletMainLoop()) {
    padUpdate(&g_pad);
    if (padGetButtonsDown(&g_pad) & HidNpadButton_Plus)
      break;
    consoleUpdate(NULL);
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
    printf("This launcher's copy of the core is missing or damaged.\n");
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
    printf("Could not write %s.\n", path);
    return -1;
  }
  printf("Installed the core for this icon:\n  %s\n", path);
  *changed = 1;
  return 0;
}

/* Copies the tree at `src` into `dst` (directories created), skipping the
 * stamp, which is written last. -1 on the first failure. */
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
      if (rc == 0)
        (*files)++;
      else
        printf("Could not copy %s.\n", t);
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
    printf("This launcher's copy of the core's assets is missing.\n");
    return -1;
  }
  int rc = 0;
  if (!same_file(ASSETS_DST "/" STAMP_NAME, stamp, stamp_len)) {
    printf("Copying the core's assets to %s...\n", ASSETS_DST);
    consoleUpdate(NULL);
    int files = 0;
    remove(ASSETS_DST "/" STAMP_NAME);
    rc = copy_tree(ASSETS_SRC, ASSETS_DST, &files);
    if (rc == 0)
      rc = write_file(ASSETS_DST "/" STAMP_NAME, stamp, stamp_len);
    if (rc == 0)
      printf("Copied %d files.\n", files);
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

/* Started outside its icon: finds the core installed on forwarder icons
 * (atmosphere/contents/05.../exefs.nsp) and, on A, removes it, so launching
 * the icon runs this launcher again and installs its build. For when an
 * installed core cannot update itself. */
/* 1 when + was pressed (nothing left to wait for). */
static int repair(void) {
  char found[8][96];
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
  if (!n) {
    printf("\nNo icon has the core installed.\n");
    return 0;
  }
  printf("\nThe core is installed on:\n");
  for (int i = 0; i < n; i++)
    printf("  %s\n", found[i]);
  printf("\nA: remove it, so the icon installs this launcher's build next time\n+: exit\n");
  while (appletMainLoop()) {
    padUpdate(&g_pad);
    u64 down = padGetButtonsDown(&g_pad);
    if (down & HidNpadButton_Plus)
      return 1;
    if (down & HidNpadButton_A) {
      for (int i = 0; i < n; i++)
        printf("%s %s\n", remove(found[i]) == 0 ? "Removed" : "Could not remove", found[i]);
      printf("\nNow launch the Vita3K 32-bit icon.\n");
      return 0;
    }
    consoleUpdate(NULL);
  }
  return 1;
}

int main(int argc, char **argv) {
  consoleInit(NULL);
  padConfigureInput(8, HidNpadStyleSet_NpadStandard);
  padInitializeAny(&g_pad);
  romfsInit();
  printf("Vita3K 32-bit launcher\n\n");

  const char *self = argc > 0 && argv[0] ? argv[0] : "";
  u64 tid = 0;
  svcGetInfo(&tid, InfoType_ProgramId, CUR_PROCESS_HANDLE, 0);
  const int in_05 = appletGetAppletType() == AppletType_Application && exefs_is_forwarder_tid(tid);
  int changed = 0;
  if (!in_05 || !(fwd_is_mine(self) || fwd_cfg_is_mine(self, tid))) {
    printf("Start this from its own HOME-menu icon:\n"
           "  1. in sphaira: Homebrew > Vita3K 32-bit > Install Forwarder\n"
           "  2. launch the new Vita3K 32-bit icon on the HOME menu.\n"
           "The first launch installs the core for that icon and starts it.\n");
    if (!repair())
      wait_exit();
  } else if (mkdir("sdmc:/switch", 0777), mkdir(DATA_DIR, 0777), mkdir(DATA_DIR "/install", 0777),
             install_assets() != 0) {
    printf("\nThe assets could not be installed.\n");
    wait_exit();
  } else if (install_core(tid, &changed) != 0) {
    wait_exit();
  } else if (!changed) {
    printf("The core is installed for this icon (sdmc:/atmosphere/contents/%016lX/exefs.nsp),\n"
           "but Atmosphere started this launcher instead of it.\n",
           tid);
    wait_exit();
  } else {
    boot_note("installed the core, restarting into it");
    printf("\nStarting Vita3K...\n");
    consoleUpdate(NULL);
    svcSleepThread(1500000000ll);
    romfsExit();
    Result rc = appletRestartProgram(NULL, 0);
    printf("\nRestarting did not work (0x%x): close this and launch the icon again.\n", rc);
    wait_exit();
    consoleExit(NULL);
    return 0;
  }
  romfsExit();
  consoleExit(NULL);
  return 0;
}
