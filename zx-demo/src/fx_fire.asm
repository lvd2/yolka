; Effect 8, fire: flames rise from the bottom of the tree; see fire.c.
;
; The bottom row is the fuel, it burns hotter in some places than in others. Every
; other LED takes the heat from the two LEDs below it, mostly from a random one,
; and loses a random part.
;
; The flames leap up on every beat, higher with the bass. Every melody note throws
; up an ember, low notes on the left, high notes on the right.
;
; The heat rises by one row in 2 frames, half of the LEDs in each.

FUEL_MIN    EQU 90
FUEL_VAR    EQU 135
FUEL_ODDS   EQU 51      ; of 256: it changes that often per row
COOL_MAX    EQU 46      ; heat lost per row is random, less than that
COOL_BEAT   EQU 34      ;     and less by this much on the beat
EMBER_TICKS EQU 9       ; per row
EMBER_DIM   EQU 14      ; levels per row

heat        EQU fx_a    ; by LED
heat_old    EQU fx_b
fuel        EQU fx_c    ; the same for the bottom row, without the beat
burning     EQU fx_d    ; follows heat smoothly

fire_start:
    xor a
    ld hl,heat+1
    call fill_array
    ld hl,fuel+1
    call fill_array
    ld hl,burning+1
    call fill_array
    ld hl,embers
    ld b,EMBER*NUM_EMBERS
.clear:
    ld (hl),a
    inc hl
    djnz .clear
    xor a                   ; not in this frame, it is busy enough
    ld (fire_half),a
    ret

fire_step:
    ld a,(chord)
    srl a
    ld b,a
    ld a,(bass)
    cp b
    jr nc,.lift
    ld a,b
.lift:
    ld (fire_lift),a

    call fire_rise
    ld a,(new_note)
    or a
    call nz,throw_ember

    ; brighter on the beat at once, the leap itself takes time to rise: 1/4 or
    ; 1/8 of the level more
    ld a,(fire_lift)
    ld c,%00111111
    cp 170
    jr nc,.boost
    ld c,%00011111
    cp 85
    jr nc,.boost
    ld c,0
.boost:
    ld de,burning+1
.led:
    ld h,high heat
    ld l,e
    ld a,(de)
    add a,(hl)
    rra
    ld (de),a
    ld b,a
    rrca
    rrca
    bit 5,c
    jr nz,.quarter
    rrca
.quarter:
    and c
    add a,b
    jr nc,.level
    ld a,255
.level:
    RAMP ramp_fire
    ld b,a
    ld h,high leds
    ld l,e
    ld (hl),b
    inc e
    ld a,e
    cp NUM_LED+1
    jr nz,.led

    ld ix,embers
    ld b,NUM_EMBERS
.ember:
    ld a,(ix+EMBER.LED)
    or a
    call nz,move_ember
    ld de,EMBER
    add ix,de
    djnz .ember
    ret

; heat goes up by one row
fire_rise:
    ld hl,fire_half
    ld a,(hl)
    xor 1
    ld (hl),a
    ld c,NUM_LED/2+1
    jr z,.led               ; second half
    ; random losses to choose from: 0 .. cool-1
    ld a,(fire_lift)
    ld h,a
    ld e,COOL_BEAT
    call mul
    ld a,COOL_MAX
    sub h
    rrca
    rrca
    rrca
    rrca
    ld c,a
    and 0xF0
    ld e,a
    ld a,c
    and 15
    ld d,a                  ; DE = cool / 16
    ld hl,0
    ld bc,fire_cool
.cool:
    ld a,h
    ld (bc),a
    inc bc
    add hl,de
    ld a,c
    cp low (fire_cool+16)
    jr nz,.cool

    ld hl,heat+1
    ld de,heat_old+1
    ld bc,NUM_LED
    ldir

    ld c,1                  ; LED
.led:
    ld h,high t_dl
    ld l,c
    ld e,(hl)
    inc h                   ; t_dr
    ld l,(hl)
    ld a,e
    or l
    jr z,.fuel
    ; at the edges of the tiers there may be only one LED below
    ld a,e
    or a
    jr nz,.left
    ld e,l
.left:
    inc l
    dec l
    jr nz,.right
    ld l,e
.right:
    ld h,high heat_old
    ld d,h
    call rnd
    ld b,a
    rra
    jr c,.swap
    ex de,hl
.swap:
    ; 7/8 of (HL) and 1/8 of (DE)
    ld a,(de)
    sub (hl)
    rra
    sra a
    sra a
    add a,(hl)
    ld e,a
    ld a,b
    rra
    and 15
    ld hl,fire_cool
    add a,l
    ld l,a
    ld a,e
    sub (hl)
    jr nc,.set
    xor a
.set:
    ld h,high heat
    ld l,c
    ld (hl),a
    inc c
    ld a,c
    and NUM_LED/2-1
    cp 1
    jr nz,.led
    ret

.fuel:
    ld h,high fuel
    ld l,c
    ld a,(hl)
    or a
    jr z,.new_fuel
    call rnd
    cp FUEL_ODDS
    jr nc,.old_fuel
.new_fuel:
    push hl
    ld e,FUEL_VAR
    call rnd_mod
    pop hl
    add a,FUEL_MIN
    ld (hl),a
.old_fuel:
    ld a,(fire_lift)
    rrca
    rrca
    rrca
    rrca
    and 15
    add a,(hl)
    jr .set

; new ember at the bottom
throw_ember:
    ld hl,next_ember
    ld a,(hl)
    inc a
    and NUM_EMBERS-1
    ld (hl),a
    add a,a
    add a,a
    ld e,a
    ld d,0
    ld ix,embers
    add ix,de
    ld a,(pitch)
    ld e,a
    ld hl,ember_led
    add hl,de
    ld a,(hl)
    ld (ix+EMBER.LED),a
    ld (ix+EMBER.PREV),0
    ld (ix+EMBER.T),0
    ld (ix+EMBER.LEVEL),255
    ret

; A = LED, IX -> ember; moves and draws it; keeps B
move_ember:
    ld l,a
    ld a,(ix+EMBER.T)
    add a,TICKS
    cp EMBER_TICKS
    jr c,.same_row
    sub EMBER_TICKS
    ld (ix+EMBER.T),a
    ; up-left or up-right at random, if there is a choice
    ld (ix+EMBER.PREV),l
    ld h,high t_ul
    ld d,(hl)
    inc h                   ; t_ur
    ld e,(hl)
    call rnd
    rra
    ld a,d
    jr c,.left
    ld a,e
.left:
    or a
    jr nz,.up
    ld a,d
    or e
.up:
    ld (ix+EMBER.LED),a
    ret z                   ; at the top: gone
    ld l,a
    ld a,(ix+EMBER.LEVEL)
    sub EMBER_DIM
    ld (ix+EMBER.LEVEL),a
    jr .draw
.same_row:
    ld (ix+EMBER.T),a
.draw:
    ; where it is brighter: here or where it came from
    ld a,(ix+EMBER.T)
    cp EMBER_TICKS/2
    jr nc,.here
    ld a,(ix+EMBER.PREV)
    or a
    jr z,.here
    ld l,a
.here:
    ld c,l
    ld a,(ix+EMBER.LEVEL)
    RAMP ramp_ember
    ld h,high leds
    ld l,c
    ld (hl),a
    ret
