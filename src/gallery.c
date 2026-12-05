/*----------------------------------------------------------------------------
 * gallery.c  -  Photo Gallery (carousel)
 *
 *  LEFT / RIGHT : previous / next picture (wraps around)
 *  SELECT       : back to the Main Menu
 *  LEDs         : show which picture is on screen
 *  Each picture has a title (max 20 characters) shown under it.
 *
 *  The pictures are C files exported from GIMP (see the build guide):
 *    photo1.c, photo2.c, photo3.c  with prefixed names photo1, photo2, photo3
 *    200 x 150 pixels, RGB565, flipped vertically before export.
 *---------------------------------------------------------------------------*/
#include <string.h>
#include "LPC17xx.h"
#include "GLCD.h"
#include "KBD.h"
#include "LED.h"
#include "gfx.h"
#include "gallery.h"

/* GIMP writes "guint8", a type Keil does not know. Instead of editing each
 * file by hand, we tell the compiler that guint8 means unsigned char.    */
typedef unsigned char guint8;

/* The GIMP files are "static", so they are #included here rather than
 * referenced with "extern". Do NOT also compile them on their own
 * (see the build guide: "Include in Target Build" must be unticked).    */
#include "photo1.c"
#include "photo2.c"
#include "photo3.c"

/* GIMP's "macros" export defines <NAME>_WIDTH, <NAME>_HEIGHT and
 * <NAME>_PIXEL_DATA, where <NAME> is the prefixed name in capitals.
 * If your files use different names, change only this table.           */
typedef struct {
    const char    *caption;
    unsigned int   w, h;
    unsigned char *data;
} Picture;

static Picture pics[] = {
    { "Me & my friend", PHOTO1_WIDTH, PHOTO1_HEIGHT, PHOTO1_PIXEL_DATA },
    { "Mount Fuji, Japan", PHOTO2_WIDTH, PHOTO2_HEIGHT, PHOTO2_PIXEL_DATA },
    { "Beach Sunset", PHOTO3_WIDTH, PHOTO3_HEIGHT, PHOTO3_PIXEL_DATA },
};
#define NUM_PICS ((int)(sizeof(pics) / sizeof(pics[0])))

#define GAL_BG Black

static void show_picture(int i)
{
    char info[24];
    unsigned int x = (SCREEN_W - pics[i].w) / 2;      /* centre horizontally */
    unsigned int y = 30;

    GLCD_Clear(GAL_BG);
    draw_text(0, 0, FONT_BIG, White, GAL_BG, "   Photo Gallery");
    GLCD_Bitmap(x, y, pics[i].w, pics[i].h, pics[i].data);

    /* title: big font (max 20 characters), centred under the picture */
    draw_text(8, (20 - (int)strlen(pics[i].caption)) / 2, FONT_BIG,
              Yellow, GAL_BG, pics[i].caption);

    /* position, e.g. "(2/3)" */
    info[0] = '(';
    info[1] = (char)('1' + i);
    info[2] = '/';
    info[3] = (char)('0' + NUM_PICS);
    info[4] = ')';
    info[5] = '\0';
    draw_text(28, 46, FONT_SMALL, Yellow, GAL_BG, info);
    draw_text(29, 1, FONT_SMALL, LightGrey, GAL_BG,
              "< LEFT    RIGHT >         SELECT: menu");

    LED_Out(1u << i);
}

void gallery_run(void)
{
    int cur = 0;
    uint32_t key;

    show_picture(cur);
    while (1) {
        key = joy_wait();
        if (key & KBD_RIGHT) {
            cur = (cur + 1) % NUM_PICS;
            show_picture(cur);
        } else if (key & KBD_LEFT) {
            cur = (cur == 0) ? NUM_PICS - 1 : cur - 1;
            show_picture(cur);
        } else if (key & KBD_SELECT) {
            LED_Out(0);
            return;
        }
    }
}
