/* vista_takeover.h -- Vista started over a game, from the Homebrew Menu: no
 * HOME menu icon of its own, so no signature patches. Hold R while starting a
 * game, then open Vista in the Homebrew Menu. The launcher installs the 32-bit
 * core as that game's ExeFS override (Atmosphère's loader checks the game's own
 * signed main.npdm, so nothing needs patching), notes the game in
 * VISTA_TAKEOVER_GAME and restarts into the core.
 *
 * The core keeps the override while it restarts itself: each of its restarts
 * first writes VISTA_TAKEOVER_RESTART, and the next start removes that file. A
 * start without it is the player starting the game from the HOME menu, so the
 * core takes the override away and restarts into the game. Closing Vista takes
 * it away too. Shared by the 64-bit launcher and the 32-bit core (after
 * vista_move.h, which names VISTA_DIR). MIT.
 */
#ifndef VISTA_TAKEOVER_H
#define VISTA_TAKEOVER_H

#include <stdint.h>
#include <stdio.h>

#define VISTA_TAKEOVER_GAME VISTA_DIR "/.takeover"
#define VISTA_TAKEOVER_RESTART VISTA_DIR "/.takeover_restart"

static inline void vista_takeover_override_path(uint64_t tid, char *out, size_t cap) {
  snprintf(out, cap, "sdmc:/atmosphere/contents/%016llX/exefs.nsp", (unsigned long long)tid);
}

/* The game the last start over a game used; 0 if none. */
static inline uint64_t vista_takeover_game(void) {
  unsigned long long tid = 0;
  FILE *f = fopen(VISTA_TAKEOVER_GAME, "rb");
  if (f) {
    if (fscanf(f, "%llx", &tid) != 1)
      tid = 0;
    fclose(f);
  }
  return (uint64_t)tid;
}

/* 0: noted. */
static inline int vista_takeover_note_game(uint64_t tid) {
  FILE *f = fopen(VISTA_TAKEOVER_GAME, "wb");
  if (!f)
    return -1;
  fprintf(f, "%016llX\n", (unsigned long long)tid);
  return fclose(f) == 0 ? 0 : -1;
}

/* The next start is a restart of Vista's own (keep the override). 0: written. */
static inline int vista_takeover_mark_restart(void) {
  FILE *f = fopen(VISTA_TAKEOVER_RESTART, "wb");
  if (!f)
    return -1;
  return fclose(f) == 0 ? 0 : -1;
}

#endif
