/*----------------------------------------------------------------------------
 * gfx.c  -  Shared helpers (see gfx.h)
 *---------------------------------------------------------------------------*/
#include "gfx.h"

/*============================ TIME ========================================*/
static volatile uint32_t ms_ticks = 0;

/* Called by hardware every 1 ms once SysTick is configured */
void SysTick_Handler(void)
{
    ms_ticks++;
}

void sys_init(void)
{
    SystemCoreClockUpdate();                 /* make sure the clock value is current */
    SysTick_Config(SystemCoreClock / 1000);  /* interrupt every 1 ms                */
}

uint32_t millis(void)
{
    return ms_ticks;
}

void delay_ms(uint32_t ms)
{
    uint32_t start = ms_ticks;
    while ((ms_ticks - start) < ms) { /* wait */ }
}

/*============================ DRAWING =====================================*/
/* The GLCD library has no "filled rectangle" function, but GLCD_Bargraph
 * fills a w x h window: the first part in TextColor and the rest in
 * BackColor. Setting both colours to the same value gives a solid box,
 * and it is fast because it writes the whole window in one burst.       */
void fill_rect(uint16_t x, uint16_t y, uint16_t w, uint16_t h, uint16_t color)
{
    if (w == 0 || h == 0) return;
    GLCD_SetTextColor(color);
    GLCD_SetBackColor(color);
    GLCD_Bargraph(x, y, w, h, 1024);
}

void draw_text(uint16_t line, uint16_t col, unsigned char font,
               uint16_t fg, uint16_t bg, const char *s)
{
    GLCD_SetTextColor(fg);
    GLCD_SetBackColor(bg);
    GLCD_DisplayString(line, col, font, (unsigned char *)s);
}

/*============================ JOYSTICK ====================================*/
/* get_button() (from KBD.c in the common folder) returns a bit for every
 * joystick direction currently held: KBD_UP, KBD_DOWN, KBD_LEFT,
 * KBD_RIGHT, KBD_SELECT.                                                 */
static uint32_t joy_prev = 0;

uint32_t joy_held(void)
{
    return get_button();
}

/* Report a button only on the moment it goes from "not held" to "held",
 * so holding the joystick does not repeat the action every loop.        */
uint32_t joy_pressed(void)
{
    uint32_t now  = get_button();
    uint32_t edge = now & ~joy_prev;
    joy_prev = now;
    return edge;
}

uint32_t joy_wait(void)
{
    uint32_t b;
    do {
        b = joy_pressed();
        delay_ms(10);                 /* also acts as a simple debounce */
    } while (b == 0);
    rand_mix(millis());               /* human timing = good randomness */
    return b;
}

/*============================ INT0 BUTTON =================================*/
/* INT0 is the push button connected to P2.10. It reads 0 when pressed.  */
static int int0_prev = 0;

void int0_init(void)
{
    LPC_PINCON->PINSEL4 &= ~(3u << 20);   /* P2.10 as plain GPIO  */
    LPC_GPIO2->FIODIR   &= ~(1u << 10);   /* input                */
}

int int0_pressed(void)
{
    int now  = (LPC_GPIO2->FIOPIN & (1u << 10)) ? 0 : 1;
    int edge = now && !int0_prev;
    int0_prev = now;
    return edge;
}

/*============================ RANDOM ======================================*/
/* xorshift32: tiny, fast pseudo-random generator */
static uint32_t rng = 2463534242u;

uint32_t rand_next(void)
{
    rng ^= rng << 13;
    rng ^= rng >> 17;
    rng ^= rng << 5;
    return rng;
}

void rand_mix(uint32_t x)
{
    rng ^= (x * 2654435761u);
    if (rng == 0) rng = 2463534242u;      /* xorshift must never be 0 */
}
