; Effect 4, decorated tree: green tree with twinkling baubles and a golden star;
; see tree.c.
;
; Half of the baubles light up with the bass, the other half with the chords. The
; star flashes with every melody note.

; once at the start of the program: baubles start at different points
init_tree:
    ld hl,bauble_ph
    ld de,0
    ld b,NUM_BAUBLES
.bauble:
    ld (hl),e
    inc hl
    ld (hl),d
    inc hl
    push hl
    ld hl,197
    add hl,de
    ex de,hl
    pop hl
    djnz .bauble
tree_start:
    ret

tree_step:
    ld hl,leaves
    ld de,leds+1
    ld bc,NUM_LED
    ldir

    ld hl,bauble_ph
    ld de,baubles
    ld bc,NUM_BAUBLES << 8 | 4
.bauble:
    ; one twinkle takes 1.3 to 2.6 s: phase += 4..8, it is 9 bits long
    ld a,(hl)
    add a,c
    ld (hl),a
    inc hl
    jr nc,.no_carry
    inc (hl)
.no_carry:
    bit 0,(hl)
    inc hl
    jr z,.rising
    cpl
.rising:
    push hl
    push bc
    ld c,a                  ; 0..255
    ld a,(de)
    inc de
    ld l,a                  ; LED
    ld a,(de)
    inc de
    ld b,a                  ; ink
    ld a,(de)
    inc de
    or a
    ld a,(bass)
    jr z,.bass
    ld a,(chord)
.bass:
    ; the bauble itself glows between 30 and 220, the music adds up to 255
    ld h,a
    ld a,c
    rrca
    and 127
    add a,c
    rra                     ; * 3/4
    add a,30
    cp h
    jr nc,.own
    ld a,h
.own:
    ld c,b
    ld b,l
    call shade
    ld h,high leds
    ld l,b
    ld (hl),a
.next:
    pop bc
    pop hl
    inc c
    ld a,c
    cp 9
    jr nz,.speed
    ld c,4
.speed:
    djnz .bauble

    ; star
    ld hl,star_ph
    ld a,(hl)
    add a,4
    ld (hl),a
    ld b,BRT|D75|YELLOW
    cp 64
    jr c,.star
    ld b,BRT|YELLOW
    cp 192
    jr c,.star
    ld b,BRT|D75|WHITE
.star:
    ld a,(note)
    cp 100
    jr c,.no_flash
    ld b,BRT|D75|WHITE
    cp 170
    jr c,.no_flash
    ld b,BRT|WHITE
.no_flash:
    ld a,b
    ld (leds+TOP_LED),a
    ret
