# COE718 Embedded Media Center (MCB1700 / LPC1768)

Final project for COE718: Embedded Systems Design, Toronto Metropolitan University (Fall 2026).

A media center for the Keil MCB1700 board (NXP LPC1768, ARM Cortex-M3) with:

- A joystick-driven **main menu** and **game center**, with LED feedback
- A **photo gallery** (three 200×150 RGB565 images)
- An **MP3 player**: the board enumerates as a USB Audio Class speaker; the PC streams audio, Timer 0 plays it through the DAC at 32 kHz, and the potentiometer sets the volume
- Four games: **2048**, **Minesweeper**, **Pong**, and **BUGHUNT 3D**, a raycast first-person shooter with delta rendering and save/load/high score stored in flash sector 29 through IAP

## Files

| File | Contents |
| --- | --- |
| `src/main.c` | Start-up, Main Menu and Game Center controller |
| `src/gfx.c`, `gfx.h` | SysTick clock, fast drawing, text, joystick edge detection, INT0, random numbers |
| `src/gallery.c`, `gallery.h` | Photo carousel |
| `src/mp3.c`, `mp3.h` | MP3 player screen and `audio_stop()` |
| `src/game_2048.c`, `minesweeper.c`, `pong.c` (+ headers) | The 2D games |
| `src/bughunt.c`, `bughunt.h` | BUGHUNT 3D: raycaster, sprites, game logic, menus |
| `src/save.c`, `save.h` | Flash save and load through the boot-ROM IAP routines |
| `src/usbdmain.c` | Modified course USBAudio example: `main()` turned into `audio_start()`, level meter, mute |
| `src/usbhw.c` | Modified course USB driver: register names updated, `FRAME_INT` cleared in `USB_IRQHandler` |
| `src/DMA.sct` | Scatter file: USB DMA RAM at 0x20080000, program below 0x78000, top 32 B of RAM kept for IAP |
| `images/photo1.c`–`photo3.c` | Gallery images as C arrays (excluded from the build; `gallery.c` includes them) |

## Building

- Keil µVision 5, ARM Compiler 5 (V5.06u6), C99 mode, MicroLIB
- Run-Time Environment: CMSIS CORE and Device Startup (no RTOS); stack 0x800
- Options for Target → Linker: untick *Use Memory Layout from Target Dialog* and select `.\DMA.sct`
- Also add the unmodified course files: `usbcore.c`, `usbuser.c`, `usbdesc.c`, `adcuser.c`, `KBD.c`, `LED.c`, and `GLCD_SPI_LPC1700.c` (with its delay counter made `volatile`)

## Controls

| Screen | Controls |
| --- | --- |
| Menus | UP/DOWN move; SELECT or RIGHT opens |
| Gallery | LEFT/RIGHT browse; SELECT back |
| MP3 player | UP mute/unmute; potentiometer volume; SELECT back (disconnects USB) |
| 2048 | Joystick slides tiles; SELECT quits |
| Minesweeper | Joystick moves; SELECT reveals; INT0 flags; hold SELECT 1 s to quit |
| Pong | UP/DOWN moves the paddle; SELECT quits |
| BUGHUNT 3D | UP/DOWN walk; LEFT/RIGHT turn; SELECT fires; INT0 pause (save, load, map, quit) |

Author: Antonio Souza
