/* Vista's own icon on the HOME Menu, a forwarder to this NRO. It is made by the
 * code that makes the games' shortcuts (vita3k/switch/switch_forwarder.cpp).
 */
#pragma once

#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

int icon_exists(void);
/* 0: installed, starting the NRO at `self`; else `error` says why not. */
int icon_install(const char *self, char *error, size_t cap);

#ifdef __cplusplus
}
#endif
