; Effect 3, candles: flames flicker on the branch tips of a green tree; see
; candles.c.
;
; Every melody note makes a pair of flames leap up, the higher the note the higher
; the tier. The light around the flames swells with the bass.

LEVEL_MIN   EQU 130     ; usual flame levels
LEVEL_MAX   EQU 200
LEVEL_LOW   EQU 90      ; ducked flame
LOW_ODDS    EQU 21      ; of 256: this many moves are ducks

glow        EQU fx_a    ; light of the flames by LED

tip_led:                ; tips of the 4 tiers from the top
    DB 62,64,59,56,13,51,5,44

candles_start:
    ; light up from dark
    ld ix,flames
    ld b,NUM_CANDLES
.flame:
    ld (ix+FLAME.LEVEL),0
    ld (ix+FLAME.TARGET),LEVEL_MIN
    call .speed
    ld de,FLAME
    add ix,de
    djnz .flame
    ret

; random speed, 4, 8 or 12 levels per frame
.speed:
    push de
    ld e,3
    call rnd_mod
    pop de
    inc a
    add a,a
    add a,a
    ld (ix+FLAME.SPEED),a
    ret

candles_step:
    ld a,(new_note)
    or a
    jr z,.no_note
    ; tier = 3 - pitch/4
    ld a,(pitch)
    rrca
    rrca
    and 3
    ld l,a
    ld a,3
    sub l
    add a,a                 ; number of the first flame
    ld l,a
    add a,a
    add a,l                 ; * FLAME
    ld e,a
    ld d,0
    ld hl,flames
    add hl,de
    ld b,2
.leap:
    ld (hl),255
    inc hl
    ld (hl),LEVEL_MAX
    inc hl
    ld (hl),8
    inc hl
    djnz .leap
.no_note:

    ld hl,glow+1
    xor a
    call fill_array

    ; light around the flames: level/3 + bass/5
    ld a,(bass)
    rrca
    rrca
    rrca
    and 31
    ld c,a
    rrca
    and 15
    add a,c
    ld c,a
    ld ix,flames
    ld de,tip_led
    ld b,NUM_CANDLES
.flame:
    push bc
    push de
    call .flicker
    pop de
    pop bc
    ld a,(ix+FLAME.LEVEL)
    rrca
    rrca
    and 63
    ld l,a
    rrca
    rrca
    and 15
    add a,l
    add a,c
    push bc
    ld c,a
    ld a,(de)
    ld h,high t_dl
    ld b,6
.neighbour:
    ld l,a
    ld l,(hl)
    inc l
    dec l
    jr z,.none
    push hl
    ld h,high glow
    push af
    ld a,(hl)
    add a,c
    jr nc,.sum
    ld a,255
.sum:
    ld (hl),a
    pop af
    pop hl
.none:
    inc h
    djnz .neighbour
    pop bc
    inc de
    push de
    ld de,FLAME
    add ix,de
    pop de
    djnz .flame

    ld de,leds+1
.led:
    ld h,high glow
    ld l,e
    ld a,(hl)
    RAMP ramp_glow
    ld (de),a
    inc e
    ld a,e
    cp NUM_LED+1
    jr nz,.led

    ; the flames themselves
    ld ix,flames
    ld bc,tip_led
    ld d,high leds
.tip:
    ld a,(bc)
    ld e,a
    ld a,(ix+FLAME.LEVEL)
    RAMP ramp_flame
    ld (de),a
    inc ix
    inc ix
    inc ix
    inc bc
    ld a,c
    cp low (tip_led+NUM_CANDLES)
    jr nz,.tip
    ret

; next level of flame IX
.flicker:
    ld a,(ix+FLAME.LEVEL)
    ld c,(ix+FLAME.TARGET)
    ld e,(ix+FLAME.SPEED)
    cp c
    jr c,.up
    sub e
    jr c,.reached
    cp c
    jr c,.reached
    jr z,.reached
    ld (ix+FLAME.LEVEL),a
    ret
.up:
    add a,e
    jr c,.reached
    cp c
    jr nc,.reached
    ld (ix+FLAME.LEVEL),a
    ret
.reached:
    ld (ix+FLAME.LEVEL),c
    call rnd
    cp LOW_ODDS
    ld a,LEVEL_LOW
    jr c,.target
    ld e,LEVEL_MAX-LEVEL_MIN+1
    call rnd_mod
    add a,LEVEL_MIN
.target:
    ld (ix+FLAME.TARGET),a
    jp candles_start.speed
