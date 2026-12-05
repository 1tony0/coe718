/*----------------------------------------------------------------------------
 * main.c  -  COE718 Media Center: start-up and menus
 *
 *  Main Menu   : Photo Gallery / MP3 Player / Game Center
 *  Game Center : 2048 / Minesweeper / Pong / * BUGHUNT 3D * / Back
 *  (items whose text starts with '*' are drawn in special colours)
 *
 *  Joystick UP/DOWN moves the highlight, SELECT (or RIGHT) opens the item.
 *  The LEDs show which item is highlighted.
 *---------------------------------------------------------------------------*/
#include <string.h>
#include "LPC17xx.h"
#include "GLCD.h"
#include "KBD.h"
#include "LED.h"
#include "gfx.h"
#include "gallery.h"
#include "mp3.h"
#include "game_2048.h"
#include "minesweeper.h"
#include "pong.h"
#include "bughunt.h"

#define MENU_BG     Navy
#define MENU_FG     White
#define MENU_HL_BG  Yellow
#define MENU_HL_FG  Navy
#define MENU_FIRST_LINE 3      /* first item is drawn on big-font line 3 */

/* Draw one menu row, padded to the full 20-character width so the
 * highlight bar covers the whole line.                                   */
static void draw_item(int row, const char *text, int highlighted)
{
    char buf[21];
    int  len = (int)strlen(text);
    memset(buf, ' ', 20);
    buf[20] = '\0';
    if (len > 18) len = 18;
    memcpy(&buf[2], text, len);          /* 2-space indent */

    if (text[0] == '*') {                /* special item: BUGHUNT 3D */
        if (highlighted)
            draw_text(MENU_FIRST_LINE + row, 0, FONT_BIG, Black, Green, buf);
        else
            draw_text(MENU_FIRST_LINE + row, 0, FONT_BIG, Green, Black, buf);
    } else if (highlighted)
        draw_text(MENU_FIRST_LINE + row, 0, FONT_BIG, MENU_HL_FG, MENU_HL_BG, buf);
    else
        draw_text(MENU_FIRST_LINE + row, 0, FONT_BIG, MENU_FG, MENU_BG, buf);
}

/* Show a menu and return the index of the item the user selects. */
static int run_menu(const char *title, const char *items[], int count)
{
    int sel = 0, i;
    uint32_t key;

    GLCD_Clear(MENU_BG);
    draw_text(0, 0, FONT_BIG, Yellow, MENU_BG, "                    ");
    draw_text(1, (20 - (int)strlen(title)) / 2, FONT_BIG, Yellow, MENU_BG, title);
    for (i = 0; i < count; i++)
        draw_item(i, items[i], i == sel);
    draw_text(29, 1, FONT_SMALL, LightGrey, MENU_BG,
              "UP/DOWN: move    SELECT or RIGHT: open");
    LED_Out(1u << sel);

    while (1) {
        key = joy_wait();
        if (key & KBD_UP) {
            draw_item(sel, items[sel], 0);              /* un-highlight old */
            sel = (sel == 0) ? count - 1 : sel - 1;     /* wrap around      */
            draw_item(sel, items[sel], 1);
            LED_Out(1u << sel);
        } else if (key & KBD_DOWN) {
            draw_item(sel, items[sel], 0);
            sel = (sel == count - 1) ? 0 : sel + 1;
            draw_item(sel, items[sel], 1);
            LED_Out(1u << sel);
        } else if (key & (KBD_SELECT | KBD_RIGHT)) {
            LED_Out(0);
            return sel;
        }
    }
}

static void game_center(void)
{
    static const char *items[] = { "2048", "Minesweeper", "Pong",
                                   "* BUGHUNT 3D *", "Back" };
    while (1) {
        switch (run_menu("Game Center", items, 5)) {
            case 0: game_2048_run();   break;
            case 1: minesweeper_run(); break;
            case 2: pong_run();        break;
            case 3: bughunt_run();     break;
            default: return;           /* Back -> Main Menu */
        }
    }
}

int main(void)
{
    static const char *items[] = { "Photo Gallery", "MP3 Player", "Game Center" };

    /* SystemInit() has already run from the startup code */
    sys_init();        /* 1 ms tick                       */
    LED_Init();
    KBD_Init();
    int0_init();
    GLCD_Init();

    while (1) {
        switch (run_menu("Media Center", items, 3)) {
            case 0: gallery_run(); break;
            case 1: mp3_run();     break;
            case 2: game_center(); break;
        }
    }
}
