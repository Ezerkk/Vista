/* The launcher's screen, in the home screen's look: a sky of blue light with
 * soft bubbles, a glass card with what it is doing, and a progress bar, drawn
 * on the CPU into the framebuffer with the Switch's own font. MIT.
 */
#pragma once

int ui_init(void);
void ui_exit(void);
/* The card's heading, and its words (lines split on '\n'), replacing them. */
void ui_set(const char *title, const char *text);
/* Another line under the words (a step done, a path). */
void ui_add(const char *line);
/* 0..1, or below 0 for no bar; `label` under it (NULL: none). */
void ui_progress(float done, const char *label);
/* The button hint at the bottom right ("+ Exit"), NULL for none. */
void ui_hint(char button, const char *label);
/* Another one, left of those there. */
void ui_add_hint(char button, const char *label);
/* Draws the screen as it is now. */
void ui_present(void);
/* Darkness from `from` to `to` (0 the card, 1 black) over `ms`. */
void ui_fade(float from, float to, int ms);
