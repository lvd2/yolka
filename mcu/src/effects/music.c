// Sends the song to the ESP32 AY-3-8910 emulator over the serial connector.
//
// PA2 -- USART1 TX -> J2 pin 1 -> ESP32 GPIO16
//
// USART1 TX uses DMA channel 2 with the lowest priority, so it never holds up
// the LED data (SPI1 TX, channel 3, top priority).

#include <string.h>

#include "hw/stm32f0xx.h"
#include "ay_link.h"
#include "music.h"
#include "pt3_player.h"
#include "song.h"

#define SYSCLK_HZ   (48000000)
#define BAUD        (921600) // AY_UART_BAUD of the emulator
#define START_TICKS (SONG_RATE_HZ) // 1 s

static uint8_t  tx_buf[64]; // one tick: RESET + CONFIG + FRAME = 34 bytes
static uint32_t tx_len;

// volume steps, emulator level 0..255: 3 dB each, then silence
static const uint8_t volumes[] = { 0, 11, 16, 23, 32, 45, 64, 90, 128, 181, 255 };
#define NUM_VOLUMES ( (int)(sizeof(volumes)/sizeof(volumes[0])) )

static volatile uint8_t volume = NUM_VOLUMES-1; // index in volumes[]
static volatile uint8_t new_volume;             // 1 = the emulator doesn't know it yet

static volatile uint8_t playing;  // see music_playing()
static volatile uint8_t hush = 1; // silence the chip; also needed after our reset,
                                  // as it may still hold the last notes

// ay_link callback: collect the frames of this tick
static int tx_write(void * user, const uint8_t * data, size_t len)
{
	(void)user;

	if( len > sizeof(tx_buf) - tx_len )
		return -1;

	memcpy( tx_buf + tx_len, data, len );
	tx_len += len;
	return 0;
}

void music_init(void)
{
	RCC->APB2ENR |= RCC_APB2ENR_USART1EN;
	RCC->APB2RSTR = RCC_APB2RSTR_USART1RST;
	RCC->APB2RSTR = 0;

	// 8N1, transmitter only, TX through DMA
	USART1->BRR = (SYSCLK_HZ + BAUD/2) / BAUD;
	USART1->CR3 = USART_CR3_DMAT;
	USART1->CR1 = USART_CR1_TE | USART_CR1_UE;

	// PA2 <- AF1 (USART1_TX); done last, so the line goes straight to idle (high)
	GPIOA->AFR[0] = (GPIOA->AFR[0] & (~GPIO_AFRL_AFRL2_Msk)) | (1UL << GPIO_AFRL_AFRL2_Pos);
	GPIOA->OTYPER &= ~GPIO_OTYPER_OT_2; // push-pull
	GPIOA->OSPEEDR |= (1UL << GPIO_OSPEEDR_OSPEEDR2_Pos);
	GPIOA->MODER = (GPIOA->MODER & (~GPIO_MODER_MODER2_Msk)) | (2UL << GPIO_MODER_MODER2_Pos);

	DMA1_Channel2->CCR  = 0;
	DMA1_Channel2->CPAR = (uint32_t)(&(USART1->TDR));
	DMA1_Channel2->CMAR = (uint32_t)(tx_buf);

	ay_link_init( tx_write, 0 );
}

void music_start(void)
{
	// music_tick() runs in an interrupt
	__disable_irq();
	song_start();
	playing = 1;
	__enable_irq();
}

void music_stop(void)
{
	__disable_irq();
	playing = 0;
	hush    = 1;
	__enable_irq();
}

void music_volume(int delta)
{
	int v = volume + delta;
	if( v < 0 || v >= NUM_VOLUMES )
		return;

	volume     = v;
	new_volume = 1;
}

int music_playing(void)
{
	return playing;
}

void music_tick(void)
{
	static int wait = START_TICKS; // for the ESP32 to boot

	// previous tick still being sent (34 bytes take 0.4 ms, so never happens)
	if( (DMA1_Channel2->CCR & DMA_CCR_EN) && DMA1_Channel2->CNDTR )
		return;

	tx_len = 0;

	if( wait )
		wait--;

	if( playing && !wait )
	{
		uint8_t regs[14];
		song_info_t si;

		song_get_info( &si );
		int first = song_frame( regs );

		if( first && si.playing )
		{
			// back at the beginning: the song is over
			playing = 0;
			hush    = 1;
		}
		else
		{
			// set the emulator up at every start of the song, so it recovers
			// if it was restarted or used by someone else meanwhile
			if( first )
			{
				ay_reset();
				hush = 0;
			}
			if( first || new_volume )
			{
				// if only the volume changes, the sound goes on
				new_volume = 0;
				ay_config( SONG_CLOCK, AY_CHIP_AY, AY_STEREO_ABC, volumes[volume] );
			}

			ay_frame( regs, regs[13] != PT3_R13_KEEP );
		}
	}

	if( hush )
	{
		hush = 0;
		ay_reset();
	}

	if( tx_len )
	{
		DMA1_Channel2->CCR   = 0;
		DMA1_Channel2->CNDTR = tx_len;
		DMA1_Channel2->CCR   = DMA_CCR_MINC | DMA_CCR_DIR | DMA_CCR_EN; // 8 bit, low priority
	}
}

void music_get_info(song_info_t * si)
{
	// music_tick() runs in an interrupt
	__disable_irq();
	song_get_info( si );
	__enable_irq();
}
