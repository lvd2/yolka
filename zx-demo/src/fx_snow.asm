; Effect 2, snowfall: flakes drift down the tree, pile up, then melt; see snow.c.
;
; A new flake appears on every beat, all of them step down with the sleigh bells.
; The bells also make the lying snow glint, and it gets brighter with the bass.

NUM_FLAKES  EQU 31      ; flakes per snowfall
STEP_TICKS  EQU 32      ; ticks of fading from one LED to the next
HOLD_FRAMES EQU 50      ; before the snow starts melting
MELT_FRAMES EQU 3       ; between spots starting to melt
SNOW_LEVEL  EQU 150     ; lying snow; 255 = fresh
GLINT_DECAY EQU 28
TRIES       EQU 16      ; to find a random place for a flake or a glint

snow        EQU fx_a    ; level of lying snow by LED
occupied    EQU fx_b    ; 1 = there is a flying flake

snow_start:
    ld hl,snow+1
    xor a
    call fill_array
    ld hl,occupied+1
    call fill_array
    ld hl,flakes
    ld b,FLAKE*MAX_FLYING
.clear:
    ld (hl),a
    inc hl
    djnz .clear
    ld (snow_spawned),a
    ld (snow_melting),a
    ld (glint),a
    ret

snow_step:
    ; fresh snow dims to the level of lying snow
    ld hl,snow+1
    ld b,NUM_LED
.fresh:
    ld a,(hl)
    cp SNOW_LEVEL+1
    jr c,.lying
    sub TICKS
    cp SNOW_LEVEL
    jr nc,.dim
    ld a,SNOW_LEVEL
.dim:
    ld (hl),a
.lying:
    inc l
    djnz .fresh

    ; glint of a random spot of lying snow
    ld hl,glint
    ld a,(hl)
    sub GLINT_DECAY
    jr nc,.glint
    xor a
.glint:
    ld (hl),a
    ld a,(bell)
    or a
    jr z,.no_glint
    ld b,TRIES
    ld h,high snow
.try:
    call rnd_led
    ld l,a
    ld a,(hl)
    cp SNOW_LEVEL
    jr nc,.found
    djnz .try
    jr .no_glint
.found:
    ld a,l
    ld (glint_led),a
    ld a,255
    ld (glint),a
.no_glint:

    ld a,(snow_melting)
    or a
    jr nz,.melt
    call snow_fall
    jr nz,.draw
    ld hl,snow_melting
    inc (hl)
    ld a,HOLD_FRAMES
    ld (snow_wait),a
    jr .draw
.melt:
    call snow_melt
    call z,snow_start

.draw:
    ; up to 1/8 + 1/64 of the full level brighter with the bass
    ld a,(bass)
    rrca
    rrca
    rrca
    and 31
    ld c,a
    rrca
    rrca
    rrca
    and 3
    add a,c
    ld c,a
    ld de,leds+1
.led:
    ld h,high snow
    ld l,e
    ld a,(hl)
    cp SNOW_LEVEL
    jr c,.level
    add a,c
    jr nc,.level
    ld a,255
.level:
    RAMP ramp_snow
    ld (de),a
    inc e
    ld a,e
    cp NUM_LED+1
    jr nz,.led

    ld h,high leds
    ld a,(glint)
    cp 100
    jr c,.no_bright
    ld a,(glint_led)
    ld l,a
    ld (hl),BRT|WHITE
.no_bright:

    ; a flying flake fades over from the previous LED to the current one
    ld ix,flakes
    ld b,MAX_FLYING
.flake:
    ld a,(ix+FLAKE.LED)
    or a
    jr z,.next
    ld e,a
    ld d,high leds
    ld a,(ix+FLAKE.T)
    add a,a
    add a,a
    add a,a
    jr nc,.in
    ld a,255
.in:
    ld c,a
    RAMP ramp_snow
    ld (de),a
    ld e,(ix+FLAKE.PREV)
    inc e
    dec e
    jr z,.next
    ld a,c
    cpl
    RAMP ramp_snow
    cp SKY                  ; don't hide another flake or the snow
    jr z,.next
    ld (de),a
.next:
    ld de,FLAKE
    add ix,de
    djnz .flake
    ret

; returns Z when all flakes have landed
snow_fall:
    ld c,0                  ; number of flying flakes
    ld ix,flakes
    ld b,MAX_FLYING
.flake:
    ld a,(ix+FLAKE.LED)
    or a
    jr z,.next
    inc c
    push bc
    call snow_move
    pop bc
.next:
    ld de,FLAKE
    add ix,de
    djnz .flake

    ld a,(snow_spawned)
    cp NUM_FLAKES
    jr nc,.enough
    ld a,(bell)
    cp 2
    ret nz
    ld b,TRIES
.try:
    call snow_spawn
    jr c,.spawned
    djnz .try
    or 1
    ret
.spawned:
    ld hl,snow_spawned
    inc (hl)
    or 1
    ret
.enough:
    ld a,c
    or a
    ret

; try to start a new flake; returns C = 1 if it is done
snow_spawn:
    call rnd_led
    ld l,a
    ; there must be nothing above it on at least one side
    ld h,high t_ul
    ld a,(hl)
    or a
    jr z,.edge
    ld h,high t_ur
    ld a,(hl)
    or a
    ret nz
.edge:
    ; but something below it
    ld h,high t_dl
    ld a,(hl)
    ld h,high t_dr
    or (hl)
    ret z
    ld h,high snow
    ld a,(hl)
    ld h,high occupied
    or (hl)
    ret nz

    ld de,FLAKE
    ld ix,flakes
    ld c,MAX_FLYING
.find:
    ld a,(ix+FLAKE.LED)
    or a
    jr z,.free
    add ix,de
    dec c
    jr nz,.find
    or a
    ret
.free:
    ld (hl),1
    ld (ix+FLAKE.LED),l
    ld (ix+FLAKE.PREV),a
    ld (ix+FLAKE.T),a
    scf
    ret

; flake IX
snow_move:
    ld a,(ix+FLAKE.T)
    cp STEP_TICKS
    jr nc,.faded
    add a,TICKS
    ld (ix+FLAKE.T),a
.faded:
    ld a,(bell)
    or a
    ret z

    ; D, E = free places below, 0 = none; C = 1 if another flake is in the way
    ld c,0
    ld l,(ix+FLAKE.LED)
    ld h,high t_dl
    call .look
    ld d,a
    ld l,(ix+FLAKE.LED)
    ld h,high t_dr
    call .look
    ld e,a
    or d
    jr z,.stuck
    ; both: take a random one
    ld a,d
    or a
    jr z,.right
    ld a,e
    or a
    jr z,.left
    call rnd
    rra
    jr c,.right
.left:
    ld e,d
.right:
    ld h,high occupied
    ld l,(ix+FLAKE.LED)
    ld (hl),0
    ld (ix+FLAKE.PREV),l
    ld l,e
    ld (hl),1
    ld (ix+FLAKE.LED),l
    ld (ix+FLAKE.T),0
    ret
.stuck:
    dec c
    ret z                   ; wait for the other flake to go away
    ld h,high occupied
    ld l,(ix+FLAKE.LED)
    ld (hl),0
    ld h,high snow
    ld (hl),255
    ld (ix+FLAKE.LED),0
    ret

; HL -> neighbour; A = neighbour or 0 if it is not free
.look:
    ld a,(hl)
    or a
    ret z
    ld l,a
    ld h,high snow
    ld a,(hl)
    or a
    jr nz,.busy
    ld h,high occupied
    or (hl)
    ld a,l
    ret z
    ld c,1
.busy:
    xor a
    ret

; returns Z when there is no snow left
snow_melt:
    ; next spot: the first one not melting yet, from a random place on
    ld hl,snow_wait
    dec (hl)
    jr nz,.wait
    ld (hl),MELT_FRAMES
    call rnd_led
    ld l,a
    ld h,high snow
    ld b,NUM_LED
.find:
    ld a,(hl)
    cp SNOW_LEVEL
    jr z,.found
    inc l
    ld a,l
    cp NUM_LED+1
    jr nz,.no_wrap
    ld l,1
.no_wrap:
    djnz .find
    jr .wait
.found:
    dec (hl)
.wait:
    ld hl,snow+1
    ld bc,NUM_LED << 8
.led:
    ld a,(hl)
    or a
    jr z,.next
    cp SNOW_LEVEL
    jr nc,.left
    sub TICKS
    jr nc,.melting
    xor a
.melting:
    ld (hl),a
.left:
    or c
    ld c,a
.next:
    inc l
    djnz .led
    ld a,c
    or a
    ret
