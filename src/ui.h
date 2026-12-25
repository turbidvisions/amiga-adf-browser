/*
 * ui.h: 80x25 text screen (640x200 hires) with colour bars made by the Copper.
 * Text is in bitplane 1. Bitplane 2 only holds the yellow marks.
 */
#ifndef UI_H
#define UI_H

#include "common.h"

#define UI_COLS      80
#define UI_ROWS      25
#define UI_BPL_BYTES (UI_COLS * UI_ROWS * 8)   /* 16000 */

void ui_init(uint8_t *bitplane);
void ui_clear_row(int row);
void ui_clear_rows(int r0, int r1);
int  ui_print(int col, int row, const char *s);      /* returns the next column */
int  ui_print_n(int col, int row, const char *s, int maxlen);
void ui_center(int row, const char *s);
void ui_putc(int col, int row, unsigned char c);
/* One character in yellow, readable on any row colour. Goes away when the row
 * is cleared. */
void ui_mark(int col, int row, unsigned char c);
void ui_hline(int row, int ypix);
void ui_row_colors(int row, uint16_t c0, uint16_t c1);
const uint16_t *ui_build_copper(void);
const uint8_t *ui_bitplane(void);

#endif
