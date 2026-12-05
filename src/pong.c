/*----------------------------------------------------------------------------
 * pong.c  -  Pong (player vs computer)
 *
 *  Joystick UP/DOWN : move your paddle (left side)
 *  SELECT           : quit to the Game Center
 *  First to 5 points wins.
 *
 *  Real-time: unlike 2048 and Minesweeper, the game does not wait for the
 *  player. A loop runs every FRAME_MS milliseconds (about 40 frames per
 *  second). Each frame it reads the joystick, moves the paddles and the
 *  ball, checks for collisions, and redraws ONLY the objects that moved
 *  (erase old position, draw new one). Redrawing the whole screen each
 *  frame would be far too slow and would flicker.
 *---------------------------------------------------------------------------*/
#include <stdio.h>
#include "LPC17xx.h"
#include "GLCD.h"
#include "KBD.h"
#include "LED.h"
#include "gfx.h"
#include "pong.h"

#define FRAME_MS     25
#define WIN_SCORE    5

#define TOP          26              /* play area starts below the score */
#define BOTTOM       SCREEN_H
#define PADDLE_W     6
#define PADDLE_H     40
#define PLAYER_X     8
#define CPU_X        (SCREEN_W - 8 - PADDLE_W)
#define BALL         6
#define PLAYER_SPEED 5
#define CPU_SPEED    3               /* slower than the ball: beatable  */

#define BG       Black
#define FG       White

static int player_y, cpu_y;          /* top edge of each paddle         */
static int ball_x, ball_y, vx, vy;   /* ball position and velocity      */
static int score_p, score_c;

static void draw_score(void)
{
    char buf[21];
    sprintf(buf, "  You %d     CPU %d  ", score_p, score_c);
    draw_text(0, 0, FONT_BIG, Yellow, BG, buf);
    fill_rect(0, TOP - 2, SCREEN_W, 2, DarkGrey);       /* top wall line */
}

/* Move a paddle from old_y to new_y, erasing only the strip it left. */
static void move_paddle(int x, int old_y, int new_y)
{
    if (new_y == old_y) return;
    if (new_y > old_y)          /* moved down: erase strip at the top    */
        fill_rect(x, old_y, PADDLE_W, new_y - old_y, BG);
    else                        /* moved up: erase strip at the bottom   */
        fill_rect(x, new_y + PADDLE_H, PADDLE_W, old_y - new_y, BG);
    fill_rect(x, new_y, PADDLE_W, PADDLE_H, FG);
}

static int clamp_paddle(int y)
{
    if (y < TOP) return TOP;
    if (y > BOTTOM - PADDLE_H) return BOTTOM - PADDLE_H;
    return y;
}

static void serve(int toward_player)
{
    ball_x = SCREEN_W / 2 - BALL / 2;
    ball_y = (TOP + BOTTOM) / 2;
    vx = toward_player ? -3 : 3;
    vy = (rand_next() & 1) ? 2 : -2;
}

/* Ball hit a paddle: bounce, and change the angle depending on where it
 * hit (edges of the paddle send it off more steeply).                   */
static void bounce_off(int paddle_y)
{
    int offset = (ball_y + BALL / 2) - (paddle_y + PADDLE_H / 2);  /* -23..23 */
    vx = -vx;
    vy = offset / 6;                 /* -3..3 */
    if (vy == 0) vy = (rand_next() & 1) ? 1 : -1;
}

void pong_run(void)
{
    uint32_t next_frame, held;
    int new_py, new_cy, old_bx, old_by, target;

    score_p = score_c = 0;
    player_y = cpu_y = (TOP + BOTTOM - PADDLE_H) / 2;

    GLCD_Clear(BG);
    draw_score();
    fill_rect(PLAYER_X, player_y, PADDLE_W, PADDLE_H, FG);
    fill_rect(CPU_X, cpu_y, PADDLE_W, PADDLE_H, FG);
    serve(0);
    next_frame = millis();

    while (score_p < WIN_SCORE && score_c < WIN_SCORE) {
        /* ---- wait for the next frame (fixed speed) ---- */
        while ((int32_t)(millis() - next_frame) < 0) { }
        next_frame += FRAME_MS;

        /* ---- input ---- */
        if (joy_pressed() & KBD_SELECT) return;
        held = joy_held();
        new_py = player_y;
        if (held & KBD_UP)   new_py -= PLAYER_SPEED;
        if (held & KBD_DOWN) new_py += PLAYER_SPEED;
        new_py = clamp_paddle(new_py);
        move_paddle(PLAYER_X, player_y, new_py);
        player_y = new_py;

        /* ---- computer paddle follows the ball ---- */
        target = ball_y + BALL / 2 - PADDLE_H / 2;
        new_cy = cpu_y;
        if (target > cpu_y + 2) new_cy += CPU_SPEED;
        if (target < cpu_y - 2) new_cy -= CPU_SPEED;
        new_cy = clamp_paddle(new_cy);
        move_paddle(CPU_X, cpu_y, new_cy);
        cpu_y = new_cy;

        /* ---- ball ---- */
        old_bx = ball_x;
        old_by = ball_y;
        ball_x += vx;
        ball_y += vy;

        if (ball_y <= TOP)            { ball_y = TOP;            vy = -vy; }
        if (ball_y >= BOTTOM - BALL)  { ball_y = BOTTOM - BALL;  vy = -vy; }

        /* player paddle */
        if (vx < 0 && ball_x <= PLAYER_X + PADDLE_W && ball_x >= PLAYER_X - BALL &&
            ball_y + BALL >= player_y && ball_y <= player_y + PADDLE_H) {
            ball_x = PLAYER_X + PADDLE_W;
            bounce_off(player_y);
            LED_Out(0x0F);
        }
        /* computer paddle */
        if (vx > 0 && ball_x + BALL >= CPU_X && ball_x <= CPU_X + PADDLE_W &&
            ball_y + BALL >= cpu_y && ball_y <= cpu_y + PADDLE_H) {
            ball_x = CPU_X - BALL;
            bounce_off(cpu_y);
            LED_Out(0xF0);
        }

        fill_rect(old_bx, old_by, BALL, BALL, BG);          /* erase old ball */

        /* ---- point scored? ---- */
        if (ball_x < 0) {
            score_c++;
            draw_score();
            serve(1);
            delay_ms(600);
            next_frame = millis();
        } else if (ball_x > SCREEN_W - BALL) {
            score_p++;
            draw_score();
            serve(0);
            delay_ms(600);
            next_frame = millis();
        }

        fill_rect(ball_x, ball_y, BALL, BALL, FG);          /* draw new ball  */

        /* the ball may have clipped a paddle while erasing: redraw them */
        if (ball_x < PLAYER_X + PADDLE_W + BALL)
            fill_rect(PLAYER_X, player_y, PADDLE_W, PADDLE_H, FG);
        if (ball_x + BALL > CPU_X - BALL)
            fill_rect(CPU_X, cpu_y, PADDLE_W, PADDLE_H, FG);
        if (old_by < TOP + 2)
            fill_rect(0, TOP - 2, SCREEN_W, 2, DarkGrey);
    }

    LED_Out(0);
    if (score_p >= WIN_SCORE)
        draw_text(4, 0, FONT_BIG, Black, Green, "      YOU WIN!      ");
    else
        draw_text(4, 0, FONT_BIG, White, Red,   "    CPU WINS...     ");
    delay_ms(1500);
    joy_pressed();
    joy_wait();
}
