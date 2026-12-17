#ifndef MUSIC_H
#define MUSIC_H

#include "song.h"

// Music on the ESP32 AY-3-8910 emulator (see ay-emul), connected to J2.

// set up USART1 TX and DMA (system clock must be 48 MHz already)
void music_init(void);

// call at SONG_RATE_HZ from one context only (SysTick)
void music_tick(void);

// what is being played now (call from the main loop only)
void music_get_info(song_info_t * si);

#endif
