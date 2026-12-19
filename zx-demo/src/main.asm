; Yolka: simulation of the LED tree for the ZX Spectrum.
;
; The board is the loading screen. Every LED is a character cell with a round dot
; in it. The look of a LED is one byte: an attribute that has the density of the dot
; (see dots) instead of the paper, which is always black.
;
; Once a frame: LEDs and AY registers computed in the last frame go out, then
; the next ones are computed. All of it fits in a frame.

    DEVICE ZXSPECTRUM48

; ---- looks of LEDs ----

BRT     EQU 0x40
OFF     EQU 0
BLUE    EQU 1
RED     EQU 2
MAGENTA EQU 3
GREEN   EQU 4
CYAN    EQU 5
YELLOW  EQU 6
WHITE   EQU 7

; density of the dot in place of the paper; nothing = full
D75     EQU 1<<3
D50     EQU 2<<3
D25     EQU 3<<3

NUM_LED   EQU 64
NUM_ROWS  EQU 15
TOP_LED   EQU 63
TICKS     EQU 4     ; ticks of the firmware (5 ms) per frame

; ---- memory above the program ----

; arrays by LED number (1..64, 0 = no LED), one page each: the low byte of the
; address is the LED, the high byte is the array
t_col     EQU 0xE000    ; column, 0..16
t_row     EQU 0xE100    ; row, 0 (top) .. 14
t_dl      EQU 0xE200    ; neighbours
t_dr      EQU 0xE300
t_ul      EQU 0xE400
t_ur      EQU 0xE500
t_l       EQU 0xE600
t_r       EQU 0xE700
leds      EQU 0xE800    ; looks of the LEDs
shown     EQU 0xED00    ; the same on the screen; density is kept for LEDs that are off
fx_a      EQU 0xE900    ; for the effects
fx_b      EQU 0xEA00
fx_c      EQU 0xEB00
fx_d      EQU 0xEC00
vars      EQU 0xF000
stack     EQU 0xFD00
int_entry EQU 0xFDFD
int_table EQU 0xFE00

    ORG 0x8000

start:
    di
    ld sp,stack
    xor a
    out (0xFE),a

    ld hl,vars
    ld de,vars+1
    ld bc,vars_end-vars-1
    ld (hl),a
    ldir
    ld hl,fx_a
    ld de,fx_a+1
    ld bc,0x3FF
    ld (hl),a
    ldir

    ; interrupts only wake the CPU up
    ld hl,int_table
    ld de,int_table+1
    ld bc,256
    ld (hl),high int_entry
    ldir
    ld hl,0xC9FB            ; EI, RET
    ld (int_entry),hl
    ld a,high int_table
    ld i,a
    im 2

    call init_tables
    call init_tree
    ld hl,shown+1
    ld a,0x38               ; no such density: draw all the dots anew
    call fill_array

show:                       ; from the beginning
    call music_stop
    xor a
    ld (manual),a
    ld (finale),a
    ld (text_cur),a
    call select_effect      ; effect 0 = text
    ei

main_loop:
    halt
    call ay_out             ; first, as it must be done at regular intervals
    call show_leds
    call read_keys
    call music_tick

    ; buttons
    ld a,(key_press)
    ld b,a
    bit 2,b
    call nz,volume_up
    bit 3,b
    call nz,volume_down
    ld a,(cur_effect)
    bit 0,b
    jr z,.not_prev
    sub 1
    jr nc,.chosen
    ld a,9
    jr .chosen
.not_prev:
    bit 1,b
    jr z,.not_chosen
    inc a
    cp 10
    jr c,.chosen
    xor a
.chosen:
    ld hl,manual
    ld (hl),1
    call select_effect
    jr .step
.not_chosen:

    or a
    jr z,.step              ; text: no music
    ld c,a
    ld a,(playing)
    or a
    jr nz,.playing
    ; the song is over: play it again for an effect that was chosen with the
    ; buttons, else end the show with the last text
    ld a,(manual)
    or a
    jr nz,.again
    inc a
    ld (finale),a
    ld (text_cur),a
    dec a
    call select_effect
    jr .step
.again:
    call music_start
    jr .step
.playing:
    ; every part of the song has its own effect
    ld a,(manual)
    or a
    jr nz,.step
    ld a,(cue_playing)
    or a
    jr z,.step
    ld a,(part)
    cp c
    call nz,select_effect

.step:
    xor a
    ld (done),a
    ld hl,steps
    call call_effect

    ; after the first text the song starts, with its first effect; after the
    ; last one the show is over
    ld a,(done)
    or a
    jp z,main_loop
    ld a,(manual)
    ld hl,cur_effect
    or (hl)
    jp nz,main_loop
    ld a,(finale)
    or a
    jr nz,the_end
    inc a
    call select_effect
    jp main_loop

; dark and silent, until any key is pressed
the_end:
    halt
    xor a
    call fill_leds
    call show_leds
    call music_stop
    call ay_out
    call clear_digit
.wait_release:
    halt
    call any_key
    jr nz,.wait_release
.wait_press:
    halt
    call any_key
    jr z,.wait_press
    call read_keys          ; this key does nothing else
    jp show

any_key:                    ; NZ = pressed
    xor a
    in a,(0xFE)
    cpl
    and 31
    ret

; A = 0..9
select_effect:
    ld (cur_effect),a
    call show_digit
    ld hl,starts
    call call_effect
    ld a,(cur_effect)
    or a
    jp z,music_stop         ; the text is silent
    ld a,(playing)
    or a
    ret nz
    jp music_start

call_effect:
    ld a,(cur_effect)
    add a,a
    ld e,a
    ld d,0
    add hl,de
    ld a,(hl)
    inc hl
    ld h,(hl)
    ld l,a
    jp (hl)

starts:
    DW text_start, lights_start, snow_start, candles_start, tree_start
    DW comet_start, plasma_start, garland_start, fire_start, fireworks_start
steps:
    DW text_step, lights_step, snow_step, candles_step, tree_step
    DW comet_step, plasma_step, garland_step, fire_step, fireworks_step

volume_up:
    ld hl,volume
    ld a,(hl)
    or a
    ret z
    dec (hl)
    ret

volume_down:
    ld hl,volume
    ld a,(hl)
    cp NUM_VOLUMES-1
    ret z
    inc (hl)
    ret

; ---- keyboard ----

; cursor keys (5 8 7 6) or O P Q A
; keys: bit 0 = previous effect, 1 = next, 2 = volume up, 3 = volume down
read_keys:
    ld e,0
    ld a,0xF7
    in a,(0xFE)
    bit 4,a                 ; 5
    jr nz,.no_5
    set 0,e
.no_5:
    ld a,0xEF
    in a,(0xFE)
    bit 2,a                 ; 8
    jr nz,.no_8
    set 1,e
.no_8:
    bit 3,a                 ; 7
    jr nz,.no_7
    set 2,e
.no_7:
    bit 4,a                 ; 6
    jr nz,.no_6
    set 3,e
.no_6:
    ld a,0xDF
    in a,(0xFE)
    bit 1,a                 ; O
    jr nz,.no_o
    set 0,e
.no_o:
    rra                     ; P
    jr c,.no_p
    set 1,e
.no_p:
    ld a,0xFB
    in a,(0xFE)
    rra                     ; Q
    jr c,.no_q
    set 2,e
.no_q:
    ld a,0xFD
    in a,(0xFE)
    rra                     ; A
    jr c,.no_a
    set 3,e
.no_a:
    ld hl,keys
    ld a,(hl)
    ld (hl),e
    cpl
    and e
    ld (key_press),a

    ; pressed buttons light up on the board
    ld hl,BTN_LF
    call .button
    ld hl,BTN_RT
    call .button
    ld hl,BTN_UP
    call .button
    ld hl,BTN_DN
.button:
    ld a,WHITE
    rr e
    jr nc,.released
    ld a,BRT | WHITE
.released:
    ld (hl),a
    inc l
    ld (hl),a
    ld bc,32
    add hl,bc
    ld (hl),a
    dec l
    ld (hl),a
    ret

; ---- indicator ----

DIGIT_ADR EQU 0x4000 | (DIGIT_ROW & 0x18) << 8 | (DIGIT_ROW & 7) << 5 | DIGIT_COL

clear_digit:
    ld de,digits
    ld c,0                  ; mask
    jr draw_digit

; A = 0..9
show_digit:
    ; 96 bytes per digit
    ld l,a
    ld h,0
    add hl,hl
    add hl,hl
    add hl,hl
    add hl,hl
    add hl,hl
    ld d,h
    ld e,l
    add hl,hl
    add hl,de
    ld de,digits
    add hl,de
    ex de,hl
    ld c,255

draw_digit:                 ; DE -> 3 x 32 bytes
    ld hl,DIGIT_ADR
    ld b,4
.row:
    push bc
    ld b,8
.line:
    DUP 2
    ld a,(de)
    and c
    ld (hl),a
    inc de
    inc l
    EDUP
    ld a,(de)
    and c
    ld (hl),a
    inc de
    dec l
    dec l
    inc h
    djnz .line
    ld bc,32-0x800
    add hl,bc
    pop bc
    djnz .row
    ret

; ---- LEDs ----

; leds -> screen: show_leds in tables.inc does this for every LED
    MACRO SHOW_LED n,adr
    ld a,(leds+n)
    ld hl,shown+n
    cp (hl)
    jr z,.same
    ld de,adr
    call show_led
.same:
    ENDM

; A = look, HL -> shown, DE = address of the attribute
show_led:
    ld c,a
    and BRT|7
    ld (de),a
    jr z,.off
    ld a,c
    xor (hl)
    ld (hl),c
    and 0x38
    ret z                   ; the same density
    ; address of the second row of pixels
    ld a,d
    add a,a
    add a,a
    add a,a
    and 0x18
    or 0x41
    ld d,a
    ld a,c
    and 0x38
    add a,low dots
    ld l,a
    ld h,high dots
    DUP 5
    ld a,(hl)
    ld (de),a
    inc l
    inc d
    EDUP
    ld a,(hl)
    ld (de),a
    ret
.off:
    ld a,(hl)
    and 0x38
    ld (hl),a
    ret

; unpack the tables to pages
init_tables:
    ld hl,led_tables
    ld de,t_col
    ld a,8
.table:
    ld e,1
    ld bc,NUM_LED
    ldir
    inc d
    dec a
    jr nz,.table
    ret

; all LEDs the same colour A
fill_leds:
    ld hl,leds+1
; 64 bytes at HL = A
fill_array:
    ld d,h
    ld e,l
    inc e
    ld bc,NUM_LED-1
    ld (hl),a
    ldir
    ret

; ---- maths ----

; A = random byte; keeps everything else
rnd:
    push hl
    ld hl,(seed)
    ld a,h
    rra
    ld a,l
    rra
    xor h
    ld h,a
    ld a,l
    rra
    ld a,h
    rra
    xor l
    ld l,a
    xor h
    ld h,a
    ld (seed),hl
    pop hl
    ret

; A = random LED
rnd_led:
    call rnd
    and 63
    inc a
    ret

; A = random number, 0..E-1; changes DE, HL
rnd_mod:
    call rnd
    ld h,a
    call mul
    ld a,h
    ret

; HL = H * E; changes D
mul:
    ld d,0
    ld l,d
    DUP 8
    add hl,hl
    jr nc,$+3
    add hl,de
    EDUP
    ret

; A = level, C = ink -> A = look of a LED; changes HL
shade:
    and 0xF0
    or c
    rrca
    rrca
    rrca
    rrca
    ld l,a
    ld h,high shades
    ld a,(hl)
    ret

; A = level, E = pitch -> look in the colour of this note; changes HL, C
pitch_shade:
    ld hl,pitch_ink
    ld c,a
    ld a,e
    add a,l
    ld l,a
    ld a,c
    ld c,(hl)
    jr shade

; colour of level A: ramps are tables of 16 colours; changes HL
    MACRO RAMP table
    rrca
    rrca
    rrca
    rrca
    and 15
    ld hl,table
    add a,l
    ld l,a
    ld a,(hl)
    ENDM

    INCLUDE "pt3_player.asm"
    INCLUDE "music.asm"
    INCLUDE "fx_text.asm"
    INCLUDE "fx_lights.asm"
    INCLUDE "fx_snow.asm"
    INCLUDE "fx_candles.asm"
    INCLUDE "fx_tree.asm"
    INCLUDE "fx_comet.asm"
    INCLUDE "fx_plasma.asm"
    INCLUDE "fx_garland.asm"
    INCLUDE "fx_fire.asm"
    INCLUDE "fx_fireworks.asm"

    INCLUDE "tables.inc"

; tables of colours; they must not cross a page
    ALIGN 256
ramps:
    INCLUDE "ramps.asm"
    ASSERT low shades == 0
    ASSERT high ramps == high ($-1)

seed:
    DW 0x2F35

song:
    INCBIN "../../mcu/src/effects/xmas_song.pt3"

program_end:
    ASSERT $ <= t_col

    INCLUDE "vars.asm"

; ---- tape ----

; 10 BORDER 0: PAPER 0: INK 0: CLEAR 32767: POKE 23739,111 (don't print the
; names of the files): LOAD ""SCREEN$: LOAD ""CODE: RANDOMIZE USR 32768
    ORG 0x5E00
    MACRO NUMBER n
    DB "0",14,0,0
    DW n
    DB 0
    ENDM
basic:
    DB 0,10
    DW .end-.line
.line:
    DB 0xE7
    NUMBER 0
    DB ":",0xDA
    NUMBER 0
    DB ":",0xD9
    NUMBER 0
    DB ":",0xFD
    NUMBER start-1
    DB ":",0xF4
    NUMBER 23739
    DB ","
    NUMBER 111
    DB ":",0xEF,34,34,0xAA
    DB ":",0xEF,34,34,0xAF
    DB ":",0xF9,0xC0
    NUMBER start
    DB 13
.end:

    ORG 0x4000
    INCBIN "yolka.scr"

    EMPTYTAP "../yolka.tap"
    SAVETAP "../yolka.tap",BASIC,"yolka",basic,basic.end-basic,10
    SAVETAP "../yolka.tap",CODE,"screen",0x4000,6912
    SAVETAP "../yolka.tap",CODE,"code",start,program_end-start
