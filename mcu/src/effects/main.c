#include <stdint.h>
#include "hw/stm32f0xx.h"
#include "config.h"
#include "effects.h"
#include "music.h"
#include "beat.h"
#include "song.h"

// WS2812 output:
// PB6 -- set to 1 (fet gate)
// PB1 -- gen 3.2MHz clock (TIM14)
// PA5 -- input of 3.2 MHz for SPI1
// PA6 -- MISO from SPI1 (to ws2818)
//
// 7-segment indicator LED65 (KCSA02-105, common anode to +3V3),
// segment is lit when its pin is LOW:
// SEG_A..G -- PA0, PA1, PA4, PA10, PA11, PA12, PA15
// SEG_DP   -- PB7
//
// Buttons (external pull-up, pressed = LOW):
// SW4 "lf" (BTN3) -- PB3 -- previous effect
// SW5 "rt" (BTN4) -- PB5 -- next effect
// SW2 "up" (BTN1) -- PF0 -- next colour of current effect
// SW3 "dn" (BTN2) -- PF1 -- previous colour of current effect
//
// Music (see music.c):
// PA2 -- USART1 TX to the ESP32 AY-3-8910 emulator

//#define USE_XTAL 1
#define DO_DMA 1
#define DO_4BITS 1

#define DELAY    (1)

#define DEBOUNCE_TICKS (4) // 4 x 5 ms
#define TICKS_PER_SEC  (200) // SysTick rate
#define HALT_TICKS     (40)  // 200 ms to send the last frame and silence the sound chip

// by number on the indicator; 1..SONG_PARTS follow the parts of the song
static const effect_t * const effects[] =
{
#if SHOW_TEXTS
	&effect_text, // no music
#else
	0,
#endif
	&effect_lights, &effect_snow, &effect_candles, &effect_tree, &effect_comet, &effect_plasma,
	&effect_garland, &effect_fire, &effect_fireworks
};
#define EFFECT_TEXT  (0)
#define FIRST_EFFECT ( SHOW_TEXTS ? EFFECT_TEXT : EFFECT_TEXT+1 )
#define LAST_EFFECT  ( (int)(sizeof(effects)/sizeof(effects[0])) - 1 ) // at most 9, see show_digit();
                                                                       // should be SONG_PARTS

volatile uint32_t phase = 0;
volatile uint32_t regen_leds = 0;
volatile int32_t  btn_event = 0; // effect: +1 next, -1 previous, 0 none
volatile int32_t  col_event = 0; // colour: +1 next, -1 previous, 0 none

volatile uint8_t rgb[3*NUM_LED];
volatile uint8_t map_color[1024];

volatile uint32_t   send_ctr;
volatile uint16_t   send_arr[ 3 + ((3*4*NUM_LED)+1)/2 ];
volatile uint16_t * send_ptr;

#ifdef DO_4BITS
	const uint32_t mapmul = 4;
#else
	const uint32_t mapmul = 3;
#endif

void init_leds(void);

void init_dma_chan3(void);

void init_indicator(void);
void show_digit(uint32_t d);
void show_off(void);


static int cur_effect; // index in effects[], shown on the indicator
static int manual;     // 1 = effect chosen with SW4/SW5, no auto switching
static int finale;     // 1 = the last text of the show, the device halts after it
static int halted;     // ticks left till the CPU stops, 0 = running

static void select_effect(int e)
{
	if( e > LAST_EFFECT )  e = FIRST_EFFECT;
	if( e < FIRST_EFFECT ) e = LAST_EFFECT;
	cur_effect = e;
	effects[cur_effect]->start();
	show_digit(cur_effect);

	// the text is silent, and the song starts anew after it
	if( cur_effect == EFFECT_TEXT )
		music_stop();
	else if( !music_playing() )
		music_start();
}

// the end of the show: dark and silent till reset
static void halt(void)
{
	music_stop();
	show_off();
	for( int i=0 ; i < NUM_LED*3 ; i++ )
		rgb[i] = 0;

	halted = HALT_TICKS;
}


void main(void)
{
	// enable clocks: GPIOA, GPIOB, GPIOF, DMA
	RCC->AHBENR |= RCC_AHBENR_GPIOAEN | RCC_AHBENR_GPIOBEN | RCC_AHBENR_GPIOFEN | RCC_AHBENR_DMAEN;

	// reset GPIOA, GPIOB, GPIOF
	RCC->AHBRSTR = RCC_AHBRSTR_GPIOARST | RCC_AHBRSTR_GPIOBRST | RCC_AHBRSTR_GPIOFRST;
	RCC->AHBRSTR = 0;

	// enable clocks: TIM14, SPI1
	RCC->APB1ENR |= RCC_APB1ENR_TIM14EN;
	RCC->APB2ENR |= RCC_APB2ENR_SPI1EN;

	// reset: TIM14, SPI1
	RCC->APB1RSTR = RCC_APB1RSTR_TIM14RST;
	RCC->APB2RSTR = RCC_APB2RSTR_SPI1RST;
	RCC->APB1RSTR = 0;
	RCC->APB2RSTR = 0;



	// turn on prefetch and configure 1 flash wait state for 48MHz clock
	FLASH->ACR = (FLASH->ACR & (~(FLASH_ACR_LATENCY_Msk))) | FLASH_ACR_PRFTBE | (1UL<<FLASH_ACR_LATENCY_Pos);


	// configure PLL for 48MHz and switch to it
	//
	// switch HSI on
	RCC->CR |= RCC_CR_HSION;
	// wait for completion
	while( !(RCC->CR & RCC_CR_HSIRDY) );

	// switch to HSI clock, AHB clk /1, APB clk /1, no output clock
	RCC->CFGR = RCC_CFGR_SW_HSI | RCC_CFGR_HPRE_DIV1 | RCC_CFGR_PPRE_DIV1;
	// wait for switch to finish
	while( (RCC->CFGR & RCC_CFGR_SWS) != RCC_CFGR_SWS_HSI );

	// turn off PLL
	RCC->CR &= ~(RCC_CR_PLLON);

	// turn off HSE bypass, CSS, on or off HSE
	RCC->CR &= ~(RCC_CR_HSEON | RCC_CR_HSEBYP | RCC_CR_CSSON);
#ifdef USE_XTAL
	RCC->CR |= RCC_CR_HSEON;
	//
	// wait for HSE
	while( !(RCC->CR & RCC_CR_HSERDY) );
#endif

	// wait for PLL to unlock
	while( RCC->CR & RCC_CR_PLLRDY );

	// configure PLL to get 48MHz clock:
	//
	RCC->CFGR2 = RCC_CFGR2_PREDIV_DIV2; // divide HSE by 2; PLL input always 4MHz (either HSI/2 or HSE/2)
	RCC->CFGR = (RCC->CFGR & (~(RCC_CFGR_PLLMUL_Msk | RCC_CFGR_PLLSRC_Msk))) | RCC_CFGR_PLLMUL12
#ifdef USE_XTAL
	            | RCC_CFGR_PLLSRC_HSE_PREDIV;
#else
	            | RCC_CFGR_PLLSRC_HSI_DIV2;
#endif

	// turn on PLL
	RCC->CR |= RCC_CR_PLLON;
	// wait for it turning on
	while( !(RCC->CR & RCC_CR_PLLRDY) );

	// switch to PLL clock
	RCC->CFGR = (RCC->CFGR & (~(RCC_CFGR_SW_Msk))) | RCC_CFGR_SW_PLL;
	// wait for switch
	while( (RCC->CFGR & RCC_CFGR_SWS) != RCC_CFGR_SWS_PLL );



	// indicator segments and buttons
	init_indicator();



	// PB6 as output emitting 1
	GPIOB->MODER &= ~GPIO_MODER_MODER6_Msk;
	GPIOB->MODER |= 1UL<<GPIO_MODER_MODER6_Pos; // general purpose output
	//
	GPIOB->OTYPER &= ~GPIO_OTYPER_OT_6; // push-pull
	//
	GPIOB->OSPEEDR = (GPIOB->OSPEEDR & (~GPIO_OSPEEDR_OSPEEDR6_Msk))
	                 | (2UL<<GPIO_OSPEEDR_OSPEEDR6_Pos); // speed 2
	//
	GPIOB->BSRR = GPIO_BSRR_BS_6; // output 1

	// PA5 -- SPI1 SCK (input)
	// PA6 -- SPI1 MISO (output)
	GPIOA->MODER &= ~ (GPIO_MODER_MODER5 | GPIO_MODER_MODER6);
	GPIOA->MODER |= (2UL << GPIO_MODER_MODER5_Pos) |
	                (2UL << GPIO_MODER_MODER6_Pos) ;
	//
	GPIOA->OTYPER &= ~GPIO_OTYPER_OT_6; // push-pull (PA6)
	//
	GPIOA->OSPEEDR &= ~(GPIO_OSPEEDR_OSPEEDR5_Msk | GPIO_OSPEEDR_OSPEEDR6_Msk);   // 3rd speed grade
	GPIOA->OSPEEDR |= (2UL << GPIO_OSPEEDR_OSPEEDR6_Pos);                         //
	//
	GPIOA->AFR[0] = (GPIOA->AFR[0] & (~(GPIO_AFRL_AFRL5_Msk | GPIO_AFRL_AFRL6_Msk))) | (0UL << GPIO_AFRL_AFRL5_Pos) |  (0UL << GPIO_AFRL_AFRL6_Pos); // PA5,6 <- AF0



	// configure PB1 as output, controlled by TIM14
	GPIOB->MODER = (GPIOB->MODER & (~GPIO_MODER_MODER1_Msk)) | (2UL << GPIO_MODER_MODER1_Pos); // PB1 alternate function
	//
	GPIOB->OTYPER &= ~( GPIO_OTYPER_OT_1 );
	//
	GPIOB->OSPEEDR = (GPIOB->OSPEEDR & (~GPIO_OSPEEDR_OSPEEDR1_Msk)) | (2UL << GPIO_OSPEEDR_OSPEEDR1_Pos);
	//
	GPIOB->AFR[0] = (GPIOB->AFR[0] & (~GPIO_AFRL_AFRL1_Msk)) | (0UL << GPIO_AFRL_AFRL1_Pos); // PB1 <- AF0



	// configure TIMER14 (running at APB @ 48 MHz):
	//  timer reload period must be 3.2MHz, there must be single compare event per period, compare should flip output value
	TIM14->PSC  =  1 - 1;
#ifdef DO_4BITS
	TIM14->ARR  = 15 - 1;
#else
	TIM14->ARR  = 20 - 1;
#endif
	TIM14->CCR1 = TIM14->ARR>>1;
	//
	TIM14->EGR = TIM_EGR_CC1G; // generate compare event
	TIM14->CCMR1 = (0x7UL << TIM_CCMR1_OC1M_Pos) | // PWM
	               (0x0UL << TIM_CCMR1_CC1S_Pos) ; // CC1 is output
	TIM14->CCER =  TIM_CCER_CC1E; // OC1 active
	//
	TIM14->CR1 = TIM_CR1_CEN; // start timer


	// init rgb array
	init_leds();

#ifdef DO_DMA
	// configure DMA to work with SPI1_TX: channel 3
	//
	// stop channel 3
	DMA1_Channel3->CCR &= ~(DMA_CCR_EN);
	while( DMA1_Channel3->CCR & DMA_CCR_EN );
	// general DMA cfg
	DMA1_Channel3->CCR = (3UL << DMA_CCR_PL_Pos)    | // top priority
	                     (1UL << DMA_CCR_MSIZE_Pos) | // 16bit
	                     (1UL << DMA_CCR_PSIZE_Pos) | //      transfers
	                     DMA_CCR_MINC               | // memory increment
	                     DMA_CCR_DIR                | // read from mem
	                     DMA_CCR_TCIE               ; // transfer complete indication enable
	// clear IRQ flags for this stream
	DMA1->IFCR = DMA_IFCR_CTCIF3 | DMA_IFCR_CHTIF3 | DMA_IFCR_CTEIF3 | DMA_IFCR_CGIF3;
	//
	init_dma_chan3();

#endif

	// configure SPI1 in slave mode, internal NSS
	SPI1->CR1 = SPI_CR1_BIDIMODE | SPI_CR1_BIDIOE | SPI_CR1_SSM | SPI_CR1_SSI | SPI_CR1_CPHA | SPI_CR1_LSBFIRST; // | 16bit SPI_CR1_DFF;
	SPI1->CR2 = (15UL<<SPI_CR2_DS_Pos); // 16 bits

	SPI1->CR1 |= SPI_CR1_SPE;
	SPI1->CR1 &= ~SPI_CR1_SSI;

	// send initial zeros (and let it repeat until real send). Send so many zeros as to fill whole FIFO with zeros
	for(int i=0;i<3;i++)
	{
		while( !(SPI1->SR & SPI_SR_TXE) );
		SPI1->DR = 0;
	}

#ifdef DO_DMA
	// enable TX DMA interop
	SPI1->CR2 |= SPI_CR2_TXDMAEN;
#else
	// initialize and enable TXE interrupt
	SPI1->CR2 = SPI_CR2_TXEIE;
	// NVIC cfg
	NVIC_SetPriority(SPI1_IRQn,0);
	NVIC_EnableIRQ(SPI1_IRQn);
#endif

	// USART1 to the sound chip emulator
	music_init();

	// init systick for 200 Hz interrupts
	SysTick->LOAD = 480000/8/2-1;
	SysTick->VAL  = 0;
	SysTick->CTRL = /*SysTick_CTRL_CLKSOURCE_Msk |*/ SysTick_CTRL_TICKINT_Msk | SysTick_CTRL_ENABLE_Msk;

	// enable systick interrupt
	NVIC_SetPriority(SysTick_IRQn, 8);



	int dma_ran = 0;

#if SHOW_TEXTS
	text_select( TEXT_DIHALT );
#endif
	select_effect(FIRST_EFFECT);

	__SEV();
	__WFE();
	while(1)
	{
		__WFE();

		if( regen_leds )
		{

			regen_leds = 0;


			if( halted )
			{
				// the black frame and the silence are on their way:
				// stop, once they are sent
				if( !--halted )
				{
					while( !(DMA1->ISR & DMA_ISR_TCIF3) );
					SysTick->CTRL = 0;
					while(1)
						__WFI();
				}
			}
			else
			{
				// buttons: switch effect immediately
				__disable_irq();
				int32_t ev = btn_event;
				int32_t cev = col_event;
				btn_event = 0;
				col_event = 0;
				__enable_irq();

				if( ev )
				{
					manual = 1;
					select_effect( cur_effect + ev );
				}

				// colour buttons: change colour of current effect
				if( cev )
					effects[cur_effect]->color( cev );

				// what the song is doing now, for the effects
				beat_update();

				if( cur_effect != EFFECT_TEXT )
				{
					if( !music_playing() )
					{
						// the song is over: just play it again if this effect
						// was chosen manually, else end the show with the
						// last text, or start the next round
						if( manual )
							music_start();
						else
						{
						#if SHOW_TEXTS
							text_select( TEXT_NEW_YEAR );
							finale = 1;
						#endif
							select_effect( FIRST_EFFECT );
						}
					}
					else if( !manual && beat.playing && 1+beat.part != cur_effect )
						select_effect( 1+beat.part ); // every part has its own effect
				}

				// render current effect
				int done = effects[cur_effect]->step();

				// after the first text the song starts, with its first
				// effect; after the last one the device halts
				if( done && !manual && cur_effect == EFFECT_TEXT )
				{
					if( finale )
						halt();
					else
						select_effect( EFFECT_TEXT+1 );
				}
			}

			int i;

			// generate values
			uint8_t * cols = (uint8_t *)rgb;
			uint8_t * vals = ((uint8_t *) send_arr)+2;

			for(i=0;i<NUM_LED*3;i++)
			{
				uint32_t c = (*(cols++)) * mapmul;
				*(vals++) = map_color[ c     ];
				*(vals++) = map_color[ c + 1 ];
				*(vals++) = map_color[ c + 2 ];
#ifdef DO_4BITS
				*(vals++) = map_color[ c + 3 ];
#endif
			}

		#ifdef DO_DMA
			// prepare DMA send
			if( dma_ran )
				while( ! (DMA1->ISR & DMA_ISR_TCIF3) ); // wait for transfer complete
			DMA1_Channel3->CCR &= ~(DMA_CCR_EN); // disable DMA channel
			DMA1->IFCR = DMA_IFCR_CTCIF3 | DMA_IFCR_CHTIF3 | DMA_IFCR_CTEIF3; // clear interrupt flags
			init_dma_chan3(); // init ptrs/cntrs
			DMA1_Channel3->CCR |= DMA_CCR_EN; // rerun DMA
			dma_ran = 1;
		#else
			send_ptr = send_arr;
			send_ctr = sizeof(send_arr)/sizeof(send_arr[0]);
		#endif


		}
	}
}


// returns 1 once per debounced press
static int debounce(uint8_t * cnt, uint8_t * state, int pressed)
{
	if( pressed != *state )
	{
		if( ++(*cnt) >= DEBOUNCE_TICKS )
		{
			*state = pressed;
			*cnt = 0;
			return pressed;
		}
	}
	else
		*cnt = 0;

	return 0;
}

__attribute__ ((used)) void handler_SysTick(void)
{
	static uint8_t cnt_l, st_l, cnt_r, st_r, cnt_u, st_u, cnt_d, st_d;

	uint32_t idr  = GPIOB->IDR;
	uint32_t idrf = GPIOF->IDR;

	if( debounce(&cnt_l, &st_l, !(idr  & GPIO_IDR_3)) ) btn_event = -1; // SW4
	if( debounce(&cnt_r, &st_r, !(idr  & GPIO_IDR_5)) ) btn_event = +1; // SW5
	if( debounce(&cnt_u, &st_u, !(idrf & GPIO_IDR_0)) ) col_event = +1; // SW2
	if( debounce(&cnt_d, &st_d, !(idrf & GPIO_IDR_1)) ) col_event = -1; // SW3


	phase++;

	if( phase>=DELAY )
	{
		__SEV();
		phase = 0;
		regen_leds = 1;
	}

	// music runs from here and not from the main loop, so that the tempo
	// doesn't depend on how long an effect takes to render
	static uint32_t music_phase;
	if( ++music_phase >= TICKS_PER_SEC/SONG_RATE_HZ )
	{
		music_phase = 0;
		music_tick();
	}
}


#ifndef DO_DMA
__attribute__ ((used)) void handler_SPI1(void)
{
	if( send_ctr )
	{
		SPI1->DR = *send_ptr++;
		send_ctr--;
	}
	else
		SPI1->DR = 0;
}
#endif



void init_leds(void)
{
	uint8_t * p = (uint8_t *)map_color;
	int i;

#ifdef DO_4BITS
	for(i=0;i<256;i++)
	{
		// 00110001 etc.
		// 0001 for low
		// 0011 for high

		*(p++) = 0x11 | ( (i&128) ? 0x02 : 0x00 ) | ( (i& 64) ? 0x20 : 0x00 );
		*(p++) = 0x11 | ( (i& 32) ? 0x02 : 0x00 ) | ( (i& 16) ? 0x20 : 0x00 );
		*(p++) = 0x11 | ( (i&  8) ? 0x02 : 0x00 ) | ( (i&  4) ? 0x20 : 0x00 );
		*(p++) = 0x11 | ( (i&  2) ? 0x02 : 0x00 ) | ( (i&  1) ? 0x20 : 0x00 );
	}
#else
	for(i=0;i<256;i++)
	{
		uint8_t a,b,c;
		// 01001001 10010010 00100100
		a = 0x49;
		b = 0x92;
		c = 0x24;

		if( i & 128 ) a |= 0x02;
		if( i &  64 ) a |= 0x10;
		if( i &  32 ) a |= 0x80;
		if( i &  16 ) b |= 0x40;
		if( i &   8 ) b |= 0x20;
		if( i &   4 ) c |= 0x01;
		if( i &   2 ) c |= 0x08;
		if( i &   1 ) c |= 0x40;

		*(p++) = a;
		*(p++) = b;
		*(p++) = c;
	}
#endif

	for( i=0 ; i < (sizeof(send_arr)/sizeof(send_arr[0])) ; i++ )
	{
		send_arr[i]=0;
	}
	send_ctr = 0;
	send_ptr = 0;

	for(i=0;i<NUM_LED*3;i++)
	{
		rgb[i] = 0;
	}
}


void init_dma_chan3(void)
{
	// length (always the same)
	DMA1_Channel3->CNDTR = sizeof(send_arr)/sizeof(send_arr[0]);
	// periph addr
	DMA1_Channel3->CPAR = (uint32_t)(&(SPI1->DR));
	// memory addr
	DMA1_Channel3->CMAR = (uint32_t)(send_arr);
}



// ---- effect helpers ----

uint32_t rnd(void)
{
	static uint32_t st = 0x2545F491;

	uint32_t x = st;
	x ^= x << 13;
	x ^= x >> 17;
	x ^= x << 5;
	return st = x;
}

void fill_base(void)
{
	for( int i=0 ; i < NUM_LED*3 ; i++ )
		rgb[i] = BASE_VAL;
}

void set_led(int led, uint8_t r, uint8_t g, uint8_t b)
{
	volatile uint8_t * p = &rgb[ 3*(led-1) ]; // GRB order
	p[0] = g;
	p[1] = r;
	p[2] = b;
}

void wheel_color(uint32_t h, uint8_t * r, uint8_t * g, uint8_t * b)
{
	uint8_t f = h & 255;

	switch( (h >> 8) % 6 )
	{
		case 0:  *r = 255;   *g = f;     *b = 0;     break; // red    -> yellow
		case 1:  *r = 255-f; *g = 255;   *b = 0;     break; // yellow -> green
		case 2:  *r = 0;     *g = 255;   *b = f;     break; // green  -> cyan
		case 3:  *r = 0;     *g = 255-f; *b = 255;   break; // cyan   -> blue
		case 4:  *r = f;     *g = 0;     *b = 255;   break; // blue   -> magenta
		default: *r = 255;   *g = 0;     *b = 255-f; break; // magenta-> red
	}
}

void hue_color(int n, uint8_t * r, uint8_t * g, uint8_t * b)
{
	wheel_color( (uint32_t)n * (HUE_MAX/NUM_HUES), r, g, b );
}

int wrap_color(int c, int delta, int num)
{
	c += delta;
	if( c >= num ) c = 0;
	if( c < 0 )    c = num-1;
	return c;
}



// ---- 7-segment indicator ----

#define SEGA_PINS ( GPIO_ODR_0 | GPIO_ODR_1 | GPIO_ODR_4 | GPIO_ODR_10 | \
                    GPIO_ODR_11 | GPIO_ODR_12 | GPIO_ODR_15 )

// segment -> GPIOA pin, in order a,b,c,d,e,f,g
static const uint16_t seg_pin[7] = {
	GPIO_ODR_0, GPIO_ODR_1, GPIO_ODR_4, GPIO_ODR_10,
	GPIO_ODR_11, GPIO_ODR_12, GPIO_ODR_15
};

// digit -> segments, bit0 = a ... bit6 = g
static const uint8_t digit_segs[10] = {
	0x3F, 0x06, 0x5B, 0x4F, 0x66, 0x6D, 0x7D, 0x07, 0x7F, 0x6F
};

void init_indicator(void)
{
	// all segments off before switching pins to outputs
	GPIOA->BSRR = SEGA_PINS;
	GPIOB->BSRR = GPIO_BSRR_BS_7;

	// PA0,1,4,10,11,12,15 -- push-pull outputs (PA13/PA14 SWD untouched)
	GPIOA->OTYPER &= ~SEGA_PINS;
	GPIOA->MODER = (GPIOA->MODER & ~( GPIO_MODER_MODER0_Msk  | GPIO_MODER_MODER1_Msk  |
	                                  GPIO_MODER_MODER4_Msk  | GPIO_MODER_MODER10_Msk |
	                                  GPIO_MODER_MODER11_Msk | GPIO_MODER_MODER12_Msk |
	                                  GPIO_MODER_MODER15_Msk ))
	                                | (1UL << GPIO_MODER_MODER0_Pos)  | (1UL << GPIO_MODER_MODER1_Pos)
	                                | (1UL << GPIO_MODER_MODER4_Pos)  | (1UL << GPIO_MODER_MODER10_Pos)
	                                | (1UL << GPIO_MODER_MODER11_Pos) | (1UL << GPIO_MODER_MODER12_Pos)
	                                | (1UL << GPIO_MODER_MODER15_Pos);

	// PB7 (DP) -- push-pull output, kept off
	GPIOB->OTYPER &= ~GPIO_OTYPER_OT_7;
	GPIOB->MODER = (GPIOB->MODER & ~GPIO_MODER_MODER7_Msk) | (1UL << GPIO_MODER_MODER7_Pos);

	// PB3, PB5, PF0, PF1 -- button inputs, no internal pulls (external 10k pull-ups)
	GPIOB->MODER &= ~(GPIO_MODER_MODER3_Msk | GPIO_MODER_MODER5_Msk);
	GPIOB->PUPDR &= ~(GPIO_PUPDR_PUPDR3_Msk | GPIO_PUPDR_PUPDR5_Msk);
	GPIOF->MODER &= ~(GPIO_MODER_MODER0_Msk | GPIO_MODER_MODER1_Msk);
	GPIOF->PUPDR &= ~(GPIO_PUPDR_PUPDR0_Msk | GPIO_PUPDR_PUPDR1_Msk);
}

void show_off(void)
{
	GPIOA->BSRR = SEGA_PINS; // all HIGH
}

void show_digit(uint32_t d)
{
	uint32_t on = 0;
	uint8_t s = digit_segs[d % 10];

	for( int i=0 ; i<7 ; i++ )
		if( s & (1U<<i) ) on |= seg_pin[i];

	// lit segments -> LOW, others -> HIGH
	GPIOA->BSRR = (on << 16) | (SEGA_PINS & ~on);
}
