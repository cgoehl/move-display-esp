/*
 * The Wi-Fi menu (docs/CONCEPT.md, "Away from home"): opened and closed by
 * a double tap on the left half, a mode chosen by tapping its line. Drawn
 * as a status screen by the mirror task.
 */
#pragma once

/* Touch task. */
void menu_toggle(void);
void menu_tap(float y); /* y as hal_touch_read gives it */

/* Mirror task, every loop: handles taps, draws the menu while it is open.
 * Returns 1 while open (the caller then draws nothing else). */
int menu_service(void);
