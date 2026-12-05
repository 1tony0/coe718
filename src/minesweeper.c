/*----------------------------------------------------------------------------
 * minesweeper.c  -  Minesweeper
 *
 *  Joystick directions : move the cursor (yellow cell)
 *  SELECT (tap)        : reveal the cell
 *  INT0 push button    : place / remove a flag on a cell you think is a mine
 *  SELECT (hold 1 s)   : quit to the Game Center
 *
 *  Board: 16 x 8 cells, 18 mines. Each cell is one big-font character
 *  (16 x 24 pixels), so the board is 256 x 192 pixels.
 *
 *  Mines are placed AFTER the first reveal, never on or next to that cell,
 *  so the first move is always safe. Revealing a cell with 0 neighbouring
 *  mines automatically opens the area around it ("flood fill"); this is
 *  done with an explicit stack instead of recursion, because recursion
 *  could overflow the small stack of the Cortex-M3.
 *---------------------------------------------------------------------------*/
#include <stdio.h>
#include <string.h>
#include "LPC17xx.h"
#include "GLCD.h"
#include "KBD.h"
#include "gfx.h"
#include "minesweeper.h"

#define COLS   16
#define ROWS    8
#define MINES  18
#define CELLS  (COLS * ROWS)

#define COL0    2                   /* text column of the left edge  */
#define LINE0   1                   /* text line of the top row      */
#define BG      Navy

/* one byte per cell */
#define F_MINE     0x80
#define F_OPEN     0x40
#define F_FLAG     0x20
#define COUNT_MASK 0x0F             /* number of neighbouring mines  */

static uint8_t cell[CELLS];
static int cur_r, cur_c;
static int opened, flags, mines_placed;

static const uint16_t num_color[9] = {
    Black, Blue, DarkGreen, Red, Navy, Maroon, DarkCyan, Black, DarkGrey
};

#define IDX(r, c) ((r) * COLS + (c))

/*--------------------------- drawing --------------------------------------*/
static void draw_cell(int r, int c, int show_all)
{
    uint8_t  v  = cell[IDX(r, c)];
    uint16_t bg, fg = Black;
    unsigned char ch = ' ';

    if ((v & F_OPEN) || (show_all && (v & F_MINE))) {
        bg = White;
        if (v & F_MINE) { ch = '*'; fg = Red; }
        else if (v & COUNT_MASK) {
            ch = (unsigned char)('0' + (v & COUNT_MASK));
            fg = num_color[v & COUNT_MASK];
        }
    } else {
        bg = ((r + c) & 1) ? DarkGrey : LightGrey;   /* checkerboard */
        if (v & F_FLAG) { ch = 'F'; fg = Red; }
    }
    if (r == cur_r && c == cur_c) bg = Yellow;        /* cursor       */

    GLCD_SetTextColor(fg);
    GLCD_SetBackColor(bg);
    GLCD_DisplayChar(LINE0 + r, COL0 + c, FONT_BIG, ch);
}

static void draw_status(void)
{
    char buf[21];
    sprintf(buf, " Mines:%-2d  Flags:%-2d ", MINES, flags);
    draw_text(0, 0, FONT_BIG, White, BG, buf);
}

static void draw_board(int show_all)
{
    int r, c;
    for (r = 0; r < ROWS; r++)
        for (c = 0; c < COLS; c++)
            draw_cell(r, c, show_all);
}

/*--------------------------- game logic -----------------------------------*/
static void place_mines(int safe_r, int safe_c)
{
    int placed = 0, r, c, dr, dc, i;

    while (placed < MINES) {
        i = rand_next() % CELLS;
        r = i / COLS;
        c = i % COLS;
        if (cell[i] & F_MINE) continue;
        if (r >= safe_r - 1 && r <= safe_r + 1 &&
            c >= safe_c - 1 && c <= safe_c + 1) continue;   /* keep first click safe */
        cell[i] |= F_MINE;
        placed++;
    }

    /* count neighbouring mines for every cell */
    for (r = 0; r < ROWS; r++)
        for (c = 0; c < COLS; c++) {
            int n = 0;
            for (dr = -1; dr <= 1; dr++)
                for (dc = -1; dc <= 1; dc++) {
                    int rr = r + dr, cc = c + dc;
                    if (rr < 0 || rr >= ROWS || cc < 0 || cc >= COLS) continue;
                    if (cell[IDX(rr, cc)] & F_MINE) n++;
                }
            cell[IDX(r, c)] |= (uint8_t)n;
        }
    mines_placed = 1;
}

/* Reveal a cell. Returns 1 if it was a mine (game lost). */
static int reveal(int r0, int c0)
{
    static uint8_t stack[CELLS];    /* cells waiting to be opened */
    int sp = 0;

    if (!mines_placed) place_mines(r0, c0);

    if (cell[IDX(r0, c0)] & (F_OPEN | F_FLAG)) return 0;
    if (cell[IDX(r0, c0)] & F_MINE) return 1;

    stack[sp++] = (uint8_t)IDX(r0, c0);
    while (sp > 0) {
        int i = stack[--sp];
        int r = i / COLS, c = i % COLS, dr, dc;

        if (cell[i] & (F_OPEN | F_FLAG)) continue;
        cell[i] |= F_OPEN;
        opened++;
        draw_cell(r, c, 0);

        if ((cell[i] & COUNT_MASK) == 0) {        /* empty: open neighbours */
            for (dr = -1; dr <= 1; dr++)
                for (dc = -1; dc <= 1; dc++) {
                    int rr = r + dr, cc = c + dc;
                    if (rr < 0 || rr >= ROWS || cc < 0 || cc >= COLS) continue;
                    if (!(cell[IDX(rr, cc)] & (F_OPEN | F_MINE | F_FLAG)) && sp < CELLS)
                        stack[sp++] = (uint8_t)IDX(rr, cc);
                }
        }
    }
    return 0;
}

static void move_cursor(int dr, int dc)
{
    int old_r = cur_r, old_c = cur_c;
    cur_r = (cur_r + dr + ROWS) % ROWS;     /* wrap around the edges */
    cur_c = (cur_c + dc + COLS) % COLS;
    draw_cell(old_r, old_c, 0);
    draw_cell(cur_r, cur_c, 0);
}

/*--------------------------- main loop ------------------------------------*/
void minesweeper_run(void)
{
    uint32_t key;
    int lost = 0;

    memset(cell, 0, sizeof cell);
    cur_r = ROWS / 2;
    cur_c = COLS / 2;
    opened = flags = mines_placed = 0;

    GLCD_Clear(BG);
    draw_status();
    draw_board(0);
    draw_text(28, 1, FONT_SMALL, White, BG,
              "Joystick: move   SELECT: reveal   INT0: flag");
    draw_text(29, 1, FONT_SMALL, LightGrey, BG,
              "Hold SELECT for 1 second to quit");

    while (1) {
        /* ---- flag with INT0 ---- */
        if (int0_pressed()) {
            uint8_t *v = &cell[IDX(cur_r, cur_c)];
            if (!(*v & F_OPEN)) {
                *v ^= F_FLAG;
                flags += (*v & F_FLAG) ? 1 : -1;
                draw_cell(cur_r, cur_c, 0);
                draw_status();
            }
        }

        key = joy_pressed();
        if      (key & KBD_UP)    move_cursor(-1, 0);
        else if (key & KBD_DOWN)  move_cursor(1, 0);
        else if (key & KBD_LEFT)  move_cursor(0, -1);
        else if (key & KBD_RIGHT) move_cursor(0, 1);
        else if (key & KBD_SELECT) {
            /* tap = reveal, hold = quit */
            uint32_t t0 = millis();
            rand_mix(t0);
            while (joy_held() & KBD_SELECT) {
                if (millis() - t0 > 1000) return;
            }
            if (reveal(cur_r, cur_c)) { lost = 1; break; }
            if (opened == CELLS - MINES) break;          /* all safe cells open */
        }
        delay_ms(10);
    }

    draw_board(1);                                       /* show every mine */
    if (lost) draw_text(0, 0, FONT_BIG, White, Red,   "   BOOM! You lost   ");
    else      draw_text(0, 0, FONT_BIG, Black, Green, "  Cleared! You win  ");
    delay_ms(1500);
    joy_pressed();                                       /* clear old press */
    joy_wait();                                          /* any key: menu   */
}
