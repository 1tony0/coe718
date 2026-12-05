/*----------------------------------------------------------------------------
 * save.h  -  Persistent save slot in the LPC1768's own FLASH memory
 *
 *  The game is saved into flash sector 29 (address 0x00078000, the last
 *  32 KB of the chip) using the IAP (In-Application Programming) routines
 *  built into the LPC1768's boot ROM. Because it is flash, the save and the
 *  high score survive a reset, a power-off, and even downloading a new
 *  program from Keil (Keil only erases the sectors the program uses).
 *
 *  IMPORTANT: the scatter file must keep the program out of this sector
 *  (ROM size 0x78000) and leave the top 32 bytes of RAM free for IAP
 *  (RAM size 0x7FE0). The DMA.sct in the project folder does both.
 *---------------------------------------------------------------------------*/
#ifndef SAVE_H
#define SAVE_H

#include <stdint.h>

#define SAVE_MAX_ENEMIES 8
#define SAVE_MAX_ITEMS   8

typedef struct {
    uint32_t magic;                 /* identifies a valid save            */
    uint32_t version;
    uint32_t has_game;              /* 1 = a game is saved                */
    uint32_t high_score;            /* kept even with no game saved       */
    int32_t  level, hp, ammo, score;
    float    px, py, ang;           /* player position and direction      */
    float    ex[SAVE_MAX_ENEMIES];  /* enemy positions                    */
    float    ey[SAVE_MAX_ENEMIES];
    int8_t   ehp[SAVE_MAX_ENEMIES]; /* enemy health (0 = squashed)        */
    uint8_t  taken[SAVE_MAX_ITEMS]; /* pickups already collected          */
    uint32_t checksum;              /* detects a corrupted/erased sector  */
} SaveData;

int  save_read(SaveData *out);         /* 1 = valid data was read          */
int  save_write(const SaveData *in);   /* 1 = written to flash OK          */

#endif
