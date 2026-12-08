#include "icon.h"

#include "switch32_support.h"
#include "switch_forwarder.h"
#include "vista_logs.h"

#include <cstdarg>
#include <cstdio>
#include <string>
#include <vector>

#define ICON_PATH "romfs:/icon.jpg"

namespace {
std::string s_self;
}

// What switch_forwarder.cpp takes from the core.
void switch32_boot_note(const char *fmt, ...) {
  FILE *f = vista_logs_on() ? fopen("sdmc:/switch/vista/boot.log", "a") : nullptr;
  if (!f)
    return;
  va_list args;
  va_start(args, fmt);
  fputs("---- launcher: ", f);
  vfprintf(f, fmt, args);
  fputc('\n', f);
  va_end(args);
  fclose(f);
}

int switch32_vista_nro(char *out, size_t cap) {
  snprintf(out, cap, "%s", s_self.c_str());
  return s_self.empty() ? -1 : 0;
}

int icon_exists(void) {
  return switch_vista_icon_exists();
}

int icon_install(const char *self, char *error, size_t cap) {
  s_self = self;
  std::vector<uint8_t> icon;
  if (FILE *f = fopen(ICON_PATH, "rb")) {
    char buffer[4096];
    for (size_t got; (got = fread(buffer, 1, sizeof buffer, f)) > 0;)
      icon.insert(icon.end(), buffer, buffer + got);
    fclose(f);
  }
  std::string why = "This launcher's copy of the icon is missing. Copy vista.nro onto the SD card again.";
  if (!icon.empty() && switch_vista_icon_create(icon, why))
    return 0;
  snprintf(error, cap, "%s", why.c_str());
  return -1;
}
