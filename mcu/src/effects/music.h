#ifndef MUSIC_H
#define MUSIC_H

#include "song.h"

// Music on the ESP32 AY-3-8910 emulator (see ay-emul), connected to J2.

// set up USART1 TX and DMA (system clock must be 48 MHz already)
void music_init(void);

// play the song once from the beginning; right after reset it waits for the
// ESP32 to boot (call from the main loop only)
void music_start(void);

// silence (call from the main loop only)
void music_stop(void);

// change the volume by delta steps (+1/-1), from silence to full; it is full
// after reset (call from the main loop only)
void music_volume(int delta);

// 1 from music_start() till the end of the song or music_stop()
int music_playing(void);

// call at SONG_RATE_HZ from one context only (SysTick)
void music_tick(void);

// what is being played now (call from the main loop only)
void music_get_info(song_info_t * si);

#endif
