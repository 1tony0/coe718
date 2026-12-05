/*----------------------------------------------------------------------------
 * mp3.c  -  MP3 Player (USB audio streamed from the PC)
 *
 *  How it works:
 *   The board does not store any MP3 files. When this option is opened,
 *   the board connects to the PC over USB and appears as a USB speaker.
 *   Whatever the PC plays (an MP3, a voice message, a YouTube video) is
 *   streamed to the board and played on the speaker under the LCD.
 *   The USB audio code is the course USBAudio example (usbdmain.c etc.),
 *   whose main() was turned into audio_start().
 *
 *  Screen (all LIVE, driven by the real audio):
 *   - status: STREAMING / WAITING FOR AUDIO / MUTED
 *   - 16-segment VU meter with peak hold, from the audio samples the
 *     Timer 0 interrupt is sending to the DAC (VU_Raw in usbdmain.c)
 *   - volume bar from the potentiometer (PotVal, read by the ADC)
 *   - the 8 LEDs act as a second VU meter
 *   - listening timer that PICKS UP WHERE YOU LEFT OFF each time you
 *     come back to the player (kept in RAM until reset)
 *
 *  Controls:  UP      mute / unmute the board speaker
 *             SELECT  disconnect USB and return to the Main Menu
 *
 *  The song position itself is held by the media player on the PC: pause
 *  it there before leaving, press play when you come back.
 *---------------------------------------------------------------------------*/
#include <stdio.h>
#include "LPC17xx.h"
#include "GLCD.h"
#include "KBD.h"
#include "LED.h"
#include "gfx.h"
#include "mp3.h"

extern void audio_start(void);          /* usbdmain.c (was main())          */
extern void USB_Connect(uint32_t con);  /* usbhw.c: 1 = connect, 0 = off    */
extern volatile uint16_t VU_Raw;        /* usbdmain.c: audio level          */
extern volatile uint8_t  BoardMute;     /* usbdmain.c: local mute           */
extern uint16_t PotVal;                 /* usbdmain.c: pot 0..256           */
extern uint8_t  DataRun;                /* usbdmain.c: 1 while PC streams   */

#define MP3_BG   Black
#define RGB565_DIM(c) ((uint16_t)(((c) >> 2) & 0x39E7))   /* 1/4 brightness: "off" segment */
#define SEGS     16
#define SEG_W    14
#define SEG_GAP  2
#define VU_X     32
#define VU_Y     104
#define VU_H     36
#define VOL_Y    168

static uint32_t listen_ms = 0;          /* survives leaving the player      */

static uint16_t seg_color(int i)
{
    if (i < 10) return Green;
    if (i < 13) return Yellow;
    return Red;
}

static void draw_static(void)
{
    char b[48];
    GLCD_Clear(MP3_BG);
    draw_text(0, 0, FONT_BIG, Yellow, MP3_BG, "     MP3 PLAYER     ");
    draw_text(11, 4, FONT_SMALL, LightGrey, MP3_BG, "LEVEL");
    draw_text(19, 4, FONT_SMALL, LightGrey, MP3_BG, "VOLUME (turn the potentiometer)");
    fill_rect(VU_X - 2, VOL_Y - 2, 256 + 4, 14, DarkGrey);
    if (listen_ms > 0) {
        sprintf(b, "Welcome back! Resuming at %02lu:%02lu",
                (unsigned long)(listen_ms / 60000), (unsigned long)((listen_ms / 1000) % 60));
        draw_text(24, 4, FONT_SMALL, Cyan, MP3_BG, b);
    }
    draw_text(26, 1, FONT_SMALL, LightGrey, MP3_BG, "Play a song on the PC (output: USB speaker).");
    draw_text(27, 1, FONT_SMALL, LightGrey, MP3_BG, "Tip: pause on the PC before leaving.");
    draw_text(29, 1, FONT_SMALL, Yellow, MP3_BG, "UP: mute/unmute       SELECT: back to menu");
}

static void audio_stop(void)
{
    USB_Connect(0);                    /* PC sees the "speaker" unplugged  */
    NVIC_DisableIRQ(USB_IRQn);         /* stop USB interrupts              */
    NVIC_DisableIRQ(TIMER0_IRQn);      /* stop the sample-output timer     */
    LPC_TIM0->TCR = 0;                 /* halt Timer 0                     */
    LPC_DAC->DACR = 0x00008000;        /* DAC to mid-scale = silence       */
}

void mp3_run(void)
{
    uint32_t last = millis(), tick = 0, now;
    int shown = -1, peak = 0, peak_shown = -1, vol_shown = -1, state_shown = -1;
    uint32_t peak_ms = 0, time_shown = 0xFFFFFFFF;
    char b[40];
    int i;

    draw_static();
    BoardMute = 0;
    audio_start();                     /* USB connect + audio running      */

    while (1) {
        uint32_t k = joy_pressed();
        if (k & KBD_SELECT) break;
        if (k & KBD_UP) BoardMute = !BoardMute;

        now = millis();
        if (DataRun && !BoardMute) listen_ms += now - last;     /* timer   */
        last = now;

        if (now - tick < 40) continue;                          /* ~25 Hz  */
        tick = now;

        /* ---- status line ---- */
        {
            int st = BoardMute ? 2 : (DataRun ? 1 : 0);
            if (st != state_shown) {
                if (st == 1)      draw_text(2, 0, FONT_BIG, Green,  MP3_BG, "  >> STREAMING <<   ");
                else if (st == 2) draw_text(2, 0, FONT_BIG, Red,    MP3_BG, "      MUTED         ");
                else              draw_text(2, 0, FONT_BIG, Yellow, MP3_BG, " WAITING FOR AUDIO  ");
                state_shown = st;
            }
        }

        /* ---- VU meter (only redraw segments that changed) ---- */
        {
            int lvl = (DataRun && !BoardMute) ? (VU_Raw >> 2) : 0;
            if (lvl > SEGS) lvl = SEGS;
            if (lvl >= peak) { peak = lvl; peak_ms = now; }
            else if (now - peak_ms > 700 && peak > 0) { peak--; peak_ms = now - 600; }

            if (shown < 0) {
                for (i = 0; i < SEGS; i++)
                    fill_rect(VU_X + i * (SEG_W + SEG_GAP), VU_Y, SEG_W, VU_H, RGB565_DIM(seg_color(i)));
                shown = 0;
            }
            for (i = 0; i < SEGS; i++) {
                int on_now  = (i < lvl) || (i == peak - 1);
                int on_then = (i < shown) || (i == peak_shown - 1);
                if (on_now != on_then)
                    fill_rect(VU_X + i * (SEG_W + SEG_GAP), VU_Y, SEG_W, VU_H,
                              on_now ? seg_color(i) : RGB565_DIM(seg_color(i)));
            }
            shown = lvl; peak_shown = peak;
            LED_Out(lvl >= 16 ? 0xFF : (1u << (lvl / 2)) - 1);  /* LED VU */
        }

        /* ---- volume bar from the potentiometer ---- */
        {
            int v = PotVal > 256 ? 256 : PotVal;
            if (v != vol_shown) {
                if (vol_shown < 0) vol_shown = 0;
                if (v > vol_shown) fill_rect((uint16_t)(VU_X + vol_shown), VOL_Y, (uint16_t)(v - vol_shown), 10, Cyan);
                else               fill_rect((uint16_t)(VU_X + v), VOL_Y, (uint16_t)(vol_shown - v), 10, MP3_BG);
                vol_shown = v;
            }
        }

        /* ---- listening timer ---- */
        if (listen_ms / 1000 != time_shown) {
            time_shown = listen_ms / 1000;
            sprintf(b, "  Listening  %02lu:%02lu  ",
                    (unsigned long)(time_shown / 60), (unsigned long)(time_shown % 60));
            draw_text(3, 0, FONT_BIG, White, MP3_BG, b);
        }
    }

    audio_stop();                      /* REQUIRED: disconnect on exit     */
    BoardMute = 0;
    LED_Out(0);
}
