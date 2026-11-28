/*
 * Status screens, drawn into a 128x64 page-layout frame like the Move's own
 * screen, so they go through md_render like any frame. Layout: up to 5
 * centred lines, 6x10 font, 12 px apart, 21 characters per line.
 */
#ifndef MD_TEXT_H
#define MD_TEXT_H

#include <stdint.h>

#include "protocol.h"

#define MD_TEXT_MAX_LINES 5
#define MD_TEXT_LINE_CHARS 21

/* Clears `frame` and draws `n` lines (NULL entries are blank lines). */
void md_text_status(uint8_t frame[MD_FRAME_BYTES], const char *const *lines, int n);

/* Which of `n` lines is at source row y (0..63, may be outside), or -1:
 * for taps on a menu drawn by md_text_status. */
int md_text_line_at(int n, int y);

#endif
