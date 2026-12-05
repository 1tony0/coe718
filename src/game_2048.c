/*----------------------------------------------------------------------------
 * game_2048.c  -  2048
 *
 *  Joystick UP/DOWN/LEFT/RIGHT : slide all tiles in that direction.
 *  Two equal tiles that meet merge into one (2+2=4, 4+4=8, ...).
 *  After every move that changes the board, a new 2 (or sometimes 4)
 *  appears in a random empty cell. Reach 2048 to win; if no move is
 *  possible, the game is over.
 *  SELECT : quit to the Game Center.
 *
 *  Turn-based: the program waits for a joystick press, updates the
 *  board, and redraws only the cells that changed.
 *
 *  Storage trick: a cell holds the EXPONENT, not the value.
 *    0 = empty, 1 = 2, 2 = 4, 3 = 8 ... 11 = 2048
 *  so a whole cell fits in one byte and merging is just "exponent + 1".
 *---------------------------------------------------------------------------*/
#include <stdio.h>
#include <string.h>
#include "LPC17xx.h"
#include "GLCD.h"
#include "KBD.h"
#include "gfx.h"
#include "game_2048.h"

#define N        4
#define WIN_EXP  11                 /* 2^11 = 2048 */
#define BG       DarkGrey

/* Screen layout (big font is 16 x 24 pixels per character):
 * each cell is 4 characters wide (64 px) and 2 text lines tall (48 px).
 * The number sits on one text line, and the coloured tile is drawn half
 * a line above and below it so the number looks centred.               */
#define COL0  2                     /* first text column of the board   */
#define LINE0 2                     /* text line of the first row       */

static uint8_t  grid[N][N];
static uint8_t  shown[N][N];        /* what is currently on screen      */
static uint32_t score;

static const uint16_t tile_color[12] = {
    LightGrey, White, Yellow, Olive, Maroon, Red, Magenta,
    Purple, Cyan, DarkCyan, Blue, Green
};

/*--------------------------- drawing --------------------------------------*/
static void draw_cell(int r, int c)
{
    char txt[12];
    uint8_t  e  = grid[r][c];
    uint16_t bg = tile_color[e > 11 ? 11 : e];
    uint16_t fg = (e <= 2) ? Black : White;
    int line = LINE0 + 2 * r;
    int col  = COL0 + 4 * c;

    /* tile: 60 x 44 pixels, centred around the text line */
    fill_rect(col * 16 + 2, line * 24 - 10, 60, 44, bg);

    if (e == 0) {
        strcpy(txt, "    ");
    } else {
        unsigned v = 1u << e;
        if      (v < 10)   sprintf(txt, "  %u ", v);
        else if (v < 100)  sprintf(txt, " %u ",  v);
        else if (v < 1000) sprintf(txt, " %u",   v);
        else               sprintf(txt, "%u",    v);
    }
    draw_text(line, col, FONT_BIG, fg, bg, txt);
    shown[r][c] = e;
}

static void draw_score(void)
{
    char buf[32];
    sprintf(buf, "2048   Score:%-6lu", (unsigned long)score);
    draw_text(0, 0, FONT_BIG, White, BG, buf);
}

static void redraw_changed(void)
{
    int r, c;
    for (r = 0; r < N; r++)
        for (c = 0; c < N; c++)
            if (grid[r][c] != shown[r][c])
                draw_cell(r, c);
    draw_score();
}

/*--------------------------- game logic -----------------------------------*/
static int add_random_tile(void)
{
    int empty[N * N], n = 0, i;
    for (i = 0; i < N * N; i++)
        if (grid[i / N][i % N] == 0) empty[n++] = i;
    if (n == 0) return 0;
    i = empty[rand_next() % n];
    grid[i / N][i % N] = (rand_next() % 10 == 0) ? 2 : 1;   /* 10% a "4" */
    return 1;
}

/* Slide and merge one line of 4 cells toward index 0.
 * The 4 pointers let the same code handle rows, columns and both
 * directions: the caller just hands over the cells in the right order.  */
static int slide_line(uint8_t *cell[N])
{
    uint8_t packed[N], out[N] = {0, 0, 0, 0};
    int n = 0, j = 0, i, moved = 0;

    for (i = 0; i < N; i++)                 /* 1. remove the gaps        */
        if (*cell[i]) packed[n++] = *cell[i];

    for (i = 0; i < n; i++) {               /* 2. merge equal neighbours */
        if (i + 1 < n && packed[i] == packed[i + 1]) {
            out[j] = packed[i] + 1;
            score += 1u << out[j];
            j++;
            i++;                            /* each tile merges once     */
        } else {
            out[j++] = packed[i];
        }
    }

    for (i = 0; i < N; i++) {               /* 3. write back             */
        if (*cell[i] != out[i]) moved = 1;
        *cell[i] = out[i];
    }
    return moved;
}

static int do_move(uint32_t dir)
{
    uint8_t *cell[N];
    int k, i, moved = 0;

    for (k = 0; k < N; k++) {
        for (i = 0; i < N; i++) {
            if      (dir & KBD_LEFT)  cell[i] = &grid[k][i];
            else if (dir & KBD_RIGHT) cell[i] = &grid[k][N - 1 - i];
            else if (dir & KBD_UP)    cell[i] = &grid[i][k];
            else                      cell[i] = &grid[N - 1 - i][k];
        }
        moved |= slide_line(cell);
    }
    return moved;
}

static int has_won(void)
{
    int r, c;
    for (r = 0; r < N; r++)
        for (c = 0; c < N; c++)
            if (grid[r][c] >= WIN_EXP) return 1;
    return 0;
}

static int can_move(void)
{
    int r, c;
    for (r = 0; r < N; r++)
        for (c = 0; c < N; c++) {
            if (grid[r][c] == 0) return 1;
            if (c + 1 < N && grid[r][c] == grid[r][c + 1]) return 1;
            if (r + 1 < N && grid[r][c] == grid[r + 1][c]) return 1;
        }
    return 0;
}

/*--------------------------- main loop ------------------------------------*/
void game_2048_run(void)
{
    uint32_t key;
    int r, c;

    memset(grid, 0, sizeof grid);
    memset(shown, 0xFF, sizeof shown);      /* force every cell to draw  */
    score = 0;

    GLCD_Clear(BG);
    draw_text(29, 1, FONT_SMALL, White, BG,
              "Joystick: slide tiles          SELECT: quit");
    add_random_tile();
    add_random_tile();
    for (r = 0; r < N; r++)
        for (c = 0; c < N; c++)
            draw_cell(r, c);
    draw_score();

    while (1) {
        key = joy_wait();
        if (key & KBD_SELECT) return;

        if (do_move(key)) {
            add_random_tile();
            redraw_changed();

            if (has_won()) {
                draw_text(0, 0, FONT_BIG, Black, Yellow, "  YOU MADE 2048!   ");
                break;
            }
            if (!can_move()) {
                draw_text(0, 0, FONT_BIG, White, Red,    "     GAME OVER      ");
                break;
            }
        }
    }
    delay_ms(1500);
    joy_wait();                              /* any key: back to menu    */
}
