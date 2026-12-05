/*----------------------------------------------------------------------------
 * save.c  -  Save/load using the LPC1768 IAP flash routines (see save.h)
 *
 *  IAP commands used (LPC17xx User Manual, chapter 32):
 *    50 Prepare sector(s) for write   - must be called before 51 and 52
 *    52 Erase sector(s)               - flash bits can only go 1 -> 0, so the
 *                                       sector is erased (all 0xFF) first
 *    51 Copy RAM to flash             - writes 256 bytes from a RAM buffer
 *  Interrupts are disabled during IAP because flash cannot be read
 *  (no code or vector table fetches) while it is being programmed.
 *---------------------------------------------------------------------------*/
#include <string.h>
#include <stddef.h>
#include "LPC17xx.h"
#include "save.h"

#define IAP_ENTRY     0x1FFF1FF1u   /* IAP routine in boot ROM (Thumb)    */
#define SAVE_SECTOR   29u           /* last 32 KB sector                  */
#define SAVE_ADDR     0x00078000u   /* start address of sector 29         */
#define SAVE_MAGIC    0x42554748u   /* "BUGH"                             */
#define SAVE_VERSION  1u

#define IAP_PREPARE   50u
#define IAP_COPY      51u
#define IAP_ERASE     52u

typedef void (*iap_fn)(unsigned int *cmd, unsigned int *res);

/* 256-byte, word-aligned RAM buffer: the size and alignment IAP requires */
static union {
    SaveData d;
    uint32_t raw[64];
} buf;

static unsigned int iap(unsigned int c0, unsigned int c1, unsigned int c2,
                        unsigned int c3, unsigned int c4)
{
    unsigned int cmd[5], res[5];
    cmd[0] = c0; cmd[1] = c1; cmd[2] = c2; cmd[3] = c3; cmd[4] = c4;
    res[0] = 1;
    ((iap_fn)IAP_ENTRY)(cmd, res);
    return res[0];                  /* 0 = CMD_SUCCESS                    */
}

/* Simple rotate-XOR checksum over every word before the checksum field */
static uint32_t calc_sum(const SaveData *d)
{
    const uint32_t *w = (const uint32_t *)d;
    uint32_t n = offsetof(SaveData, checksum) / 4, i, s = 0x718u;
    for (i = 0; i < n; i++)
        s = ((s << 5) | (s >> 27)) ^ w[i];
    return s;
}

int save_read(SaveData *out)
{
    const SaveData *f = (const SaveData *)SAVE_ADDR;   /* flash is memory-mapped */
    if (f->magic != SAVE_MAGIC || f->version != SAVE_VERSION) return 0;
    if (f->checksum != calc_sum(f)) return 0;
    memcpy(out, f, sizeof(SaveData));
    return 1;
}

int save_write(const SaveData *in)
{
    unsigned int khz, rc;

    memset(&buf, 0xFF, sizeof buf);
    memcpy(&buf.d, in, sizeof(SaveData));
    buf.d.magic    = SAVE_MAGIC;
    buf.d.version  = SAVE_VERSION;
    buf.d.checksum = calc_sum(&buf.d);

    SystemCoreClockUpdate();
    khz = SystemCoreClock / 1000;   /* IAP needs the CPU clock in kHz      */

    __disable_irq();
    rc = iap(IAP_PREPARE, SAVE_SECTOR, SAVE_SECTOR, 0, 0);
    if (rc == 0) rc = iap(IAP_ERASE,   SAVE_SECTOR, SAVE_SECTOR, khz, 0);
    if (rc == 0) rc = iap(IAP_PREPARE, SAVE_SECTOR, SAVE_SECTOR, 0, 0);
    if (rc == 0) rc = iap(IAP_COPY, SAVE_ADDR, (unsigned int)buf.raw, 256, khz);
    __enable_irq();

    return rc == 0;
}
