; Effect 9, fireworks: rockets climb from the bottom and burst into growing balls
; of light; see fireworks.c.
;
; A rocket is launched with every bass note and bursts exactly on the next one.
; The higher the melody at launch, the higher it flies. Sleigh bells make the
; bursts crackle.

FLIGHT_TICKS  EQU 128   ; 2 beats
BURST_TICKS   EQU 230
DIST_TICKS    EQU 112
    ASSERT FLIGHT_TICKS+DIST_TICKS > BURST_TICKS
RADIUS        EQU 4*256+128 ; final radius of a burst, 1/256 LED pitch
FLASH_TICKS   EQU 16    ; the whole tree is lit with the burst
ROW_LOW       EQU 9     ; row where the rockets burst for the lowest note
CRACKLE_DECAY EQU 36

NUM_RINGS     EQU 6     ; a burst reaches LEDs at distances 0..5
    ASSERT RADIUS < 256*(NUM_RINGS-1)

dist          EQU fx_a  ; LEDs from the centre of a burst, fx_a and fx_b

fireworks_start:
    xor a
    ld (bursts+BURST.LED),a
    ld (bursts+BURST+BURST.LED),a
    ld (next_burst),a
    ld (path_len),a
    ld (crackle),a
    ret

fireworks_step:
    ld hl,flight
    ld a,(hl)
    add a,TICKS
    jr c,.landed
    ld (hl),a
.landed:
    ; the old burst is over: get ready for the next one, this takes time
    cp DIST_TICKS
    call z,find_dist
    ld ix,bursts
    call .age
    ld ix,bursts+BURST
    call .age

    ld hl,crackle
    ld a,(hl)
    sub CRACKLE_DECAY
    jr nc,.crackle
    xor a
.crackle:
    ld (hl),a
    ld a,(bell)
    or a
    jr z,.no_bell
    ld (hl),255
    call rnd
    ld (crackle_seed),a
    ld a,(bell)
    cp 2
    jr nz,.no_bell
    ld a,(bass)
    or a
    jr z,.no_bell
    ld a,(path_len)
    or a
    call nz,explode
    call launch
.no_bell:

    xor a
    call fill_leds
    ld a,(path_len)
    or a
    call nz,draw_rocket
    ; the older one first
    ld a,(next_burst)
    call draw_burst
    ld a,(next_burst)
    xor 1
    jp draw_burst

.age:
    ld a,(ix+BURST.AGE)
    add a,TICKS
    ld (ix+BURST.AGE),a
    cp BURST_TICKS
    ret c
    ld (ix+BURST.LED),0
    ld (ix+BURST.AGE),BURST_TICKS
    ret

launch:
    ; random LED in the right row or next to it
    ld a,(pitch)
    srl a
    ld c,a
    ld a,ROW_LOW+1
    sub c
    ld c,a
    call rnd_led
    ld l,a
    ld h,high t_row
.find:
    ld a,c
    sub (hl)                ; 0..2 is good
    cp 3
    jr c,.found
    inc l
    ld a,l
    cp NUM_LED+1
    jr nz,.find
    ld l,1
    jr .find
.found:
    ; way down from there, towards the middle of the bottom row
    ld de,path
    ld b,0
.down:
    ld a,l
    ld (de),a
    inc de
    inc b
    ld h,high t_col
    ld a,(hl)
    cp 8
    jr c,.right
    jr nz,.left
    call rnd
    rra
    jr c,.right
.left:
    ld h,high t_dl
    ld a,(hl)
    inc h
    jr .next
.right:
    ld h,high t_dr
    ld a,(hl)
    dec h
.next:
    or a
    jr nz,.step
    ld a,(hl)
.step:
    ld l,a
    or a
    jr nz,.down
    ld a,b
    ld (path_len),a
    xor a
    ld (flight),a
    ret

explode:
    ld hl,next_burst
    ld a,(hl)
    ld c,a
    xor 1
    ld (hl),a
    ld a,c
    call burst_ix
    ld a,(path)
    ld (ix+BURST.LED),a
    ld (ix+BURST.AGE),0
    ; random colour, but not the last one
.color:
    call rnd
    and 7
    ld de,burst_color
    add a,e
    ld e,a
    ld a,(de)
    ld hl,last_color
    cp (hl)
    jr z,.color
    ld (hl),a
    ld (ix+BURST.COLOR),a
    ret

; number of steps on the triangular lattice from the place of the next burst to every
; LED
find_dist:
    ld a,(path_len)
    or a
    ret z
    ld a,(next_burst)
    add a,high dist
    ld b,a                  ; BC -> dist
    ld c,1
    ld a,(path)
    ld l,a
    ld h,high t_col
    ld d,(hl)
    inc h
    ld e,(hl)
.led:
    ld h,high t_row
    ld l,c
    ld a,(hl)
    sub e
    jr nc,.dy
    neg
.dy:
    dec h
    push de
    ld e,a                  ; E = dy
    ld a,(hl)
    sub d
    jr nc,.dx
    neg
.dx:
    cp e
    jr c,.steep
    add a,e                 ; dx > dy: (dx + dy) / 2
    rra
    ld e,a
.steep:
    ld a,e
    pop de
    ld (bc),a
    inc c
    ld a,c
    cp NUM_LED+1
    jr nz,.led
    ret

; IX -> burst A; changes DE
burst_ix:
    ld ix,bursts
    or a
    ret z
    ld ix,bursts+BURST
    ret

draw_rocket:
    ; it slows down on the way: the rest of the path is (1-t)^2
    ld a,(flight)
    cp FLIGHT_TICKS
    ld a,0
    jr nc,.arrived
    ld a,(flight)
    add a,a
    cpl
.arrived:
    ld h,a
    ld e,a
    call mul
    ld e,h
    ld a,(path_len)
    dec a
    ld h,a
    call mul                ; H = LEDs from the top, L = 1/256
    ld c,l
    ld a,h
    ld hl,path
    add a,l
    ld l,a                  ; the LED it is coming to
    ld a,(path_len)
    add a,low path
    ld b,a                  ; end of the path
    ld d,high leds

    ; the head fades in here, and the tail follows; levels are 1/16 each
    ld a,c
    rrca
    rrca
    rrca
    rrca
    and 15
    ld c,a
    ld a,12
    sub c
    jr c,.not_yet
    call .level
.not_yet:
    inc l
    ld a,15
    call .level
    inc l
    ld a,c
    srl a
    add a,5
    call .level
    inc l
    ld a,c
    srl a
    srl a
    inc a
.level:
    push hl
    ld hl,ramp_ember
    add a,l
    ld l,a
    ld a,(hl)
    pop hl
    push af
    ld a,l
    cp b
    jr nc,.no_led
    ld e,(hl)
    pop af
    ld (de),a
    ret
.no_led:
    pop af
    ret

; burst A
draw_burst:
    ld c,a
    call burst_ix
    ld a,(ix+BURST.LED)
    or a
    ret z
    ld a,high dist
    add a,c
    ld (.dist+1),a

    ; L' = left = 255 - age * 9/8
    ld a,(ix+BURST.AGE)
    ld c,a
    rrca
    rrca
    rrca
    and 31
    add a,c
    jr nc,.left
    ld a,255
.left:
    cpl
    ld (.level+1),a
    ; it grows fast, then slower: radius = RADIUS * (1 - left^2)
    ld h,a
    ld e,a
    call mul
    ld l,h                  ; left^2, 0..254
    ld h,0
    ld e,l
    srl e                   ; D = 0
    add hl,hl
    add hl,hl
    add hl,de
    ex de,hl
    ld hl,RADIUS
    or a
    sbc hl,de               ; HL = radius

    ; colours by the distance; HL = depth inside the ball at this distance
    ld de,ring
.ring:
    push de
    push hl
    ld a,h
    or a
    jp m,.outside
    ; inside: 255 - depth/7, brightest at the surface
    ld c,h
    ld e,l
    add hl,hl
    add hl,hl
    add hl,hl
    ld d,c
    or a
    add hl,de
    add hl,hl
    add hl,hl               ; * 36 / 256 = * 1/7.1
    ld a,h
    cpl
    jr .level
.outside:
    ld c,0
    inc a
    jr nz,.dark
    ld a,l                  ; just coming
.level:
    ld e,0                  ; left
    ld h,a
    call mul
    ld c,h                  ; C = level
.dark:
    ld e,c
    ld a,c
    ld c,(ix+BURST.COLOR)
    call shade
    ld b,a
    ld a,(crackle)
    ld h,a
    call mul
    ld a,h
    cp 48
    ld a,b
    jr c,.no_crackle
    ld a,h
    ld c,WHITE
    call shade
.no_crackle:
    pop hl
    pop de
    set 4,e                 ; ring_crackle
    ld (de),a
    res 4,e
    ld a,b
    ld (de),a
    dec h
    inc e
    ld a,e
    cp low (ring+NUM_RINGS)
    jr nz,.ring             ; the others are always 0

    ; the flash lights what is dark
    ld a,(ix+BURST.AGE)
    cp FLASH_TICKS
    ld b,OFF
    jr nc,.no_flash
    add a,a
    add a,a                 ; 90 - age*4, it fades
    ld b,a
    ld a,90
    sub b
    ld c,(ix+BURST.COLOR)
    call shade
    ld b,a
.no_flash:
    ld a,b
    ld ixl,a

.dist:
    ld d,0                  ; dist or dist+0x100
    ld e,1
    ld a,(crackle_seed)
    ld c,a
.led:
    ld a,(de)               ; 0..15
    ld hl,ring
    add a,l
    ld l,a
    ; every 4th LED crackles, others with every stroke
    ld a,e
    add a,c
    and 3
    jr nz,.ball
    set 4,l
.ball:
    ld a,(hl)
    ld h,high leds
    ld l,e
    or a
    jr nz,.set
    or (hl)
    jr nz,.next
    ld a,ixl
.set:
    ld (hl),a
.next:
    inc e
    ld a,e
    cp NUM_LED+1
    jr nz,.led
    ret
