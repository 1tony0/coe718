/*----------------------------------------------------------------------------
 * gfx.h  -  Shared helpers used by every module of the Media Center
 *
 *  - 1 ms system tick (millis / delay_ms)
 *  - filled rectangles and text on the 320x240 LCD
 *  - joystick reading with "edge detection" (a press is reported once)
 *  - INT0 push button
 *  - a small random number generator (for Minesweeper and 2048)
 *---------------------------------------------------------------------------*/
#ifndef GFX_H
#define GFX_H

#include <stdint.h>
#include "LPC17xx.h"
#include "GLCD.h"
#include "KBD.h"

#define SCREEN_W  320
#define SCREEN_H  240

/* GLCD fonts: 0 = small 6x8 pixels (53 cols x 30 lines)
               1 = large 16x24 pixels (20 cols x 10 lines)        */
#define FONT_SMALL 0
#define FONT_BIG   1

/* ---- time ---- */
void     sys_init(void);          /* start the 1 ms SysTick timer   */
uint32_t millis(void);            /* ms since start-up              */
void     delay_ms(uint32_t ms);

/* ---- drawing ---- */
void fill_rect(uint16_t x, uint16_t y, uint16_t w, uint16_t h, uint16_t color);
void draw_text(uint16_t line, uint16_t col, unsigned char font,
               uint16_t fg, uint16_t bg, const char *s);

/* ---- joystick ---- */
uint32_t joy_held(void);          /* buttons held right now          */
uint32_t joy_pressed(void);       /* buttons newly pressed (edge)    */
uint32_t joy_wait(void);          /* wait for a new press, return it */

/* ---- INT0 push button (P2.10) ---- */
void int0_init(void);
int  int0_pressed(void);          /* 1 once per press (edge)         */

/* ---- random numbers ---- */
uint32_t rand_next(void);
void     rand_mix(uint32_t x);    /* stir in some entropy            */

#endif
