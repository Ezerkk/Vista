/* vista_logs.h -- whether Vista writes its logs (Settings > System > Logs), for what
 * runs before config.yml is read: the 64-bit launcher and the core's start. MIT.
 */
#ifndef VISTA_LOGS_H
#define VISTA_LOGS_H

#include <stdio.h>
#include <string.h>

static inline int vista_logs_on(void) {
  int on = 1;
  char line[256];
  FILE *f = fopen("sdmc:/switch/vista/config.yml", "r");
  while (f && fgets(line, sizeof line, f))
    if (!strncmp(line, "file-logging:", 13))
      on = !strstr(line + 13, "false");
  if (f)
    fclose(f);
  return on;
}

#endif
