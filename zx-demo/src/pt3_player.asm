; ProTracker 3 player, the same as pt3_player.c of the firmware.
;
; pt3_start -- go to the beginning of the module at `song`
; pt3_frame -- compute AY registers for the next 1/50 s into `regs`; 0xFF in
;              regs+13: don't write R13
;
; What is being played: pt3_pos, pt3_row, pt3_tick, and for every channel
; HIT, NOTE and SOUND.

; offsets in the module; pointers in it are counted from its start
M_VERSION   EQU 13
M_SPEED     EQU 0x64
M_NUM_POS   EQU 0x65
M_LOOP_POS  EQU 0x66
M_PATTERNS  EQU 0x67
M_SAMPLES   EQU 0x69
M_ORNAMENTS EQU 0xA9
M_POSITIONS EQU 0xC9

    STRUCT CHAN
NEXT    WORD        ; next event in the pattern
SMP     WORD        ; sample
ORN     WORD        ; ornament
SPOS    BYTE        ; position in the sample
OPOS    BYTE        ;     and in the ornament
ON      BYTE
NOTE    BYTE
VOL     BYTE
ENV     BYTE        ; 1 = volume from the envelope generator
SKIP    BYTE        ; rows per event
ROWS    BYTE        ; rows until the next event
; these are cleared by every note
VSLIDE  BYTE        ; volume, noise and envelope slides of the sample
NSLIDE  BYTE
ESLIDE  BYTE
TACC    WORD        ; sum of the tone offsets of the sample
SLIDE   WORD        ; glissando and portamento
SLCNT   BYTE        ; frames until the next step, 0 = not sliding
TCNT    BYTE        ; tremolo: frames until on/off, 0 = no tremolo
; end of the cleared part
SLSTEP  WORD
SLEND   WORD
SLDELAY BYTE
SLTO    BYTE        ; note to slide to
PORTA   BYTE        ; 1 = stop at SLTO
TON     BYTE
TOFF    BYTE
; results
HIT     BYTE        ; 1 = a note has started in this frame
SOUND   BYTE        ; 1 = a note is being played, even in a gap of a tremolo
OTONE   WORD        ; period
OVOL    BYTE        ; volume register
OMIX    BYTE        ; mixer bits as for channel A
    ENDS

pt3_start:
    ld a,(song+M_SPEED)
    ld (pt3_speed),a
    dec a
    ld (pt3_tick),a         ; the first frame moves on to row 0
    ld hl,pt3_vars
    ld de,pt3_vars+1
    ld bc,pt3_vars_end-pt3_vars-1
    ld (hl),0
    ldir
    ld ix,chan_a
    ld b,3
.chan:
    push bc
    ld (ix+CHAN.VOL),15
    ld (ix+CHAN.SKIP),1
    ld (ix+CHAN.ROWS),1
    ld a,2
    call set_sample
    xor a
    call set_ornament
    ld bc,CHAN
    add ix,bc
    pop bc
    djnz .chan
    xor a
    call set_position
    ld a,255
    ld (pt3_row),a
    ret

; A = position in the song
set_position:
    ld (pt3_pos),a
    ld l,a
    ld h,0
    ld de,song+M_POSITIONS
    add hl,de
    ld l,(hl)
    ld h,0
    add hl,hl
    ld de,(song+M_PATTERNS)
    add hl,de
    ld de,song
    add hl,de               ; 3 pointers of the pattern
    ld ix,chan_a
    ld b,3
.chan:
    ld e,(hl)
    inc hl
    ld d,(hl)
    inc hl
    push hl
    ld hl,song
    add hl,de
    ld (ix+CHAN.NEXT),l
    ld (ix+CHAN.NEXT+1),h
    ld de,CHAN
    add ix,de
    pop hl
    djnz .chan
    xor a
    ld (pt3_noise),a
    ld (pt3_row),a
    ret

; A = number * 2; keeps DE
set_sample:
    ld hl,song+M_SAMPLES
    call module_ptr
    ld (ix+CHAN.SMP),l
    ld (ix+CHAN.SMP+1),h
    ret

set_ornament:
    ld hl,song+M_ORNAMENTS
    call module_ptr
    ld (ix+CHAN.ORN),l
    ld (ix+CHAN.ORN+1),h
    ld (ix+CHAN.OPOS),0
    ret

; HL = address of pointer number A/2 in table HL
module_ptr:
    and 0xFE
    ld c,a
    ld b,0
    add hl,bc
    ld a,(hl)
    inc hl
    ld h,(hl)
    ld l,a
    ld bc,song
    add hl,bc
    ret

; A = shape, DE -> period, high byte first
set_envelope:
    ld (regs+13),a
    ld a,(de)
    inc de
    ld (env_period+1),a
    ld a,(de)
    inc de
    ld (env_period),a
    ld hl,0
    ld (env_slide),hl
    xor a
    ld (env_slcnt),a
    ld (ix+CHAN.ENV),1
    ld (ix+CHAN.OPOS),a
    ret

; next event of channel IX
next_event:
    ld e,(ix+CHAN.NEXT)
    ld d,(ix+CHAN.NEXT+1)
    ld a,(ix+CHAN.NOTE)
    ld (old_note),a
    ld l,(ix+CHAN.SLIDE)
    ld h,(ix+CHAN.SLIDE+1)
    ld (old_slide),hl
    ld iy,cmd_buf           ; commands; their parameters follow the note,
                            ; those of the last one first
.next:
    ld a,(de)
    inc de
    cp 0xF0
    jr nc,.ornament_sample
    cp 0xD0
    jp z,.end
    jr nc,.sample
    cp 0xC0
    jp z,.silence
    jr nc,.volume
    cp 0xB2
    jr nc,.envelope
    cp 0xB1
    jr z,.skip
    cp 0xB0
    jr z,.no_envelope
    cp 0x50
    jr nc,.note
    cp 0x40
    jr nc,.ornament
    cp 0x20
    jr nc,.noise
    cp 0x10
    jr nc,.envelope_sample
    or a
    jr z,.next
    ld (iy+0),a
    inc iy
    jr .next

.ornament_sample:           ; and no envelope
    sub 0xF0
    add a,a
    call set_ornament
    ld (ix+CHAN.ENV),0
    ld a,(de)
    inc de
    call set_sample
    jr .next
.sample:
    sub 0xD0
    add a,a
    call set_sample
    jr .next
.volume:
    sub 0xC0
    ld (ix+CHAN.VOL),a
    jr .next
.envelope:
    sub 0xB1
    call set_envelope
    jr .next
.skip:
    ld a,(de)
    inc de
    ld (ix+CHAN.SKIP),a
    jr .next
.no_envelope:
    xor a
    ld (ix+CHAN.ENV),a
    ld (ix+CHAN.OPOS),a
    jr .next
.ornament:
    sub 0x40
    add a,a
    call set_ornament
    jr .next
.noise:
    sub 0x20
    ld (pt3_noise),a
    jr .next
.envelope_sample:           ; or no envelope
    ld (ix+CHAN.ENV),0
    ld (ix+CHAN.OPOS),0
    sub 0x10
    call nz,set_envelope
    ld a,(de)
    inc de
    call set_sample
    jp .next

.silence:
    xor a
    jr .start
.note:
    sub 0x50
    ld (ix+CHAN.NOTE),a
    ld a,1
    ld (ix+CHAN.HIT),a
.start:
    ld (ix+CHAN.ON),a
    xor a
    ld (ix+CHAN.SPOS),a
    ld (ix+CHAN.OPOS),a
    push ix
    pop hl
    ld bc,CHAN.VSLIDE
    add hl,bc
    DUP CHAN.SLSTEP-CHAN.VSLIDE
    ld (hl),a
    inc hl
    EDUP

.end:                       ; now the parameters
    ld a,iyl
    cp low cmd_buf
    jr z,.done
    dec iy
    ld a,(iy+0)
    ld hl,.end
    push hl
    dec a
    jr z,.glissando
    dec a
    jr z,.portamento
    dec a
    jp z,.sample_pos
    dec a
    jp z,.ornament_pos
    dec a
    jp z,.tremolo
    sub 8-5
    jp z,.envelope_slide
    dec a
    ret nz                  ; unknown, has no parameters
    ld a,(de)               ; speed
    inc de
    ld (pt3_speed),a
    ret

.done:
    ld (ix+CHAN.NEXT),e
    ld (ix+CHAN.NEXT+1),d
    ld a,(ix+CHAN.SKIP)
    ld (ix+CHAN.ROWS),a
    ret

.glissando:
    call .slide_delay
    ld (ix+CHAN.PORTA),0
    ld a,(de)
    inc de
    ld (ix+CHAN.SLSTEP),a
    ld a,(de)
    inc de
    ld (ix+CHAN.SLSTEP+1),a
    ld a,(ix+CHAN.SLCNT)
    or a
    ret nz
    ld a,(song+M_VERSION)
    sub '7'
    cp 3
    ret nc
    ld (ix+CHAN.SLCNT),1    ; version 3.7 and later
    ret

.slide_delay:
    ld a,(de)
    inc de
    ld (ix+CHAN.SLDELAY),a
    ld (ix+CHAN.SLCNT),a
    ld (ix+CHAN.TCNT),0
    ret

.portamento:
    call .slide_delay
    ld (ix+CHAN.PORTA),1
    inc de
    inc de
    ld a,(de)
    inc de
    ld c,a
    ld a,(de)
    inc de
    ld b,a                  ; BC = step
    push de
    push bc
    ; from the old note to the new one
    ld a,(old_note)
    call note_period
    ex de,hl
    ld a,(ix+CHAN.NOTE)
    ld (ix+CHAN.SLTO),a
    call note_period
    or a
    sbc hl,de
    ld (ix+CHAN.SLEND),l
    ld (ix+CHAN.SLEND+1),h
    ld a,(old_note)
    ld (ix+CHAN.NOTE),a
    ld a,(song+M_VERSION)
    sub '0'
    cp 6
    jr c,.slide_from_zero
    ld de,(old_slide)       ; version 3.6 and later, Vortex Tracker
    ld (ix+CHAN.SLIDE),e
    ld (ix+CHAN.SLIDE+1),d
.slide_from_zero:
    ld e,(ix+CHAN.SLIDE)
    ld d,(ix+CHAN.SLIDE+1)
    or a
    sbc hl,de               ; end - slide: the step must have the same sign
    ld a,h
    pop bc
    pop de
    xor b
    jp p,.step_ok
    xor a
    sub c
    ld c,a
    sbc a,a
    sub b
    ld b,a
.step_ok:
    ld (ix+CHAN.SLSTEP),c
    ld (ix+CHAN.SLSTEP+1),b
    ret

.sample_pos:
    ld a,(de)
    inc de
    ld (ix+CHAN.SPOS),a
    ret

.ornament_pos:
    ld a,(de)
    inc de
    ld (ix+CHAN.OPOS),a
    ret

.tremolo:
    ld a,(de)
    inc de
    ld (ix+CHAN.TON),a
    ld (ix+CHAN.TCNT),a
    ld a,(de)
    inc de
    ld (ix+CHAN.TOFF),a
    xor a
    ld (ix+CHAN.SLCNT),a
    ld (ix+CHAN.SLIDE),a
    ld (ix+CHAN.SLIDE+1),a
    ret

.envelope_slide:
    ld a,(de)
    inc de
    ld (env_sldelay),a
    ld (env_slcnt),a
    ld a,(de)
    inc de
    ld (env_slstep),a
    ld a,(de)
    inc de
    ld (env_slstep+1),a
    ret

; HL = period of note A; keeps DE, BC
note_period:
    add a,a
    add a,low tones
    ld l,a
    adc a,high tones
    sub l
    ld h,a
    ld a,(hl)
    inc hl
    ld h,(hl)
    ld l,a
    ret

; next frame of channel IX
play_channel:
    ld a,(ix+CHAN.TCNT)
    or (ix+CHAN.ON)
    ld (ix+CHAN.SOUND),a
    xor a
    ld (ix+CHAN.OTONE),a
    ld (ix+CHAN.OTONE+1),a
    ld (ix+CHAN.OVOL),a
    ld (ix+CHAN.OMIX),a
    or (ix+CHAN.ON)
    jp z,.tremolo

    ld l,(ix+CHAN.SPOS)
    ld h,0
    add hl,hl
    add hl,hl
    inc hl
    inc hl
    ld e,(ix+CHAN.SMP)
    ld d,(ix+CHAN.SMP+1)
    add hl,de
    ld b,(hl)               ; B, C = flags, see pt3_player.c
    inc hl
    ld c,(hl)
    inc hl
    ld e,(hl)
    inc hl
    ld d,(hl)

    ; tone
    ld l,(ix+CHAN.TACC)
    ld h,(ix+CHAN.TACC+1)
    add hl,de
    bit 6,c
    jr z,.tone_once
    ld (ix+CHAN.TACC),l
    ld (ix+CHAN.TACC+1),h
.tone_once:
    push hl
    ld e,(ix+CHAN.OPOS)
    ld d,0
    ld l,(ix+CHAN.ORN)
    ld h,(ix+CHAN.ORN+1)
    inc hl
    inc hl
    add hl,de
    ld a,(hl)
    or a
    jp m,.down
    add a,(ix+CHAN.NOTE)
    cp 96
    jr c,.note_ok
    ld a,95
    jr .note_ok
.down:
    add a,(ix+CHAN.NOTE)
    jr c,.note_ok
    xor a
.note_ok:
    call note_period
    pop de
    add hl,de
    ld e,(ix+CHAN.SLIDE)
    ld d,(ix+CHAN.SLIDE+1)
    add hl,de
    ld (ix+CHAN.OTONE),l
    ld a,h
    and 15
    ld (ix+CHAN.OTONE+1),a

    ; glissando and portamento
    ld a,(ix+CHAN.SLCNT)
    or a
    jr z,.no_slide
    dec (ix+CHAN.SLCNT)
    jr nz,.no_slide
    ld a,(ix+CHAN.SLDELAY)
    ld (ix+CHAN.SLCNT),a
    ld l,(ix+CHAN.SLSTEP)
    ld h,(ix+CHAN.SLSTEP+1)
    ld a,h                  ; sign of the step
    add hl,de
    ld (ix+CHAN.SLIDE),l
    ld (ix+CHAN.SLIDE+1),h
    bit 0,(ix+CHAN.PORTA)
    jr z,.no_slide
    ld e,(ix+CHAN.SLEND)
    ld d,(ix+CHAN.SLEND+1)
    or a                    ; C = 0, S = sign of the step
    jp p,.up
    ex de,hl
.up:
    sbc hl,de               ; < 0: not there yet
    jp m,.no_slide
    ld a,(ix+CHAN.SLTO)
    ld (ix+CHAN.NOTE),a
    xor a
    ld (ix+CHAN.SLIDE),a
    ld (ix+CHAN.SLIDE+1),a
    ld (ix+CHAN.SLCNT),a
.no_slide:

    ; volume
    ld a,(ix+CHAN.VSLIDE)
    bit 7,b
    jr z,.vol
    bit 6,b
    jr z,.quieter
    cp 15
    jr z,.vol
    inc a
    jr .new_slide
.quieter:
    cp -15
    jr z,.vol
    dec a
.new_slide:
    ld (ix+CHAN.VSLIDE),a
.vol:
    ld e,a
    ld a,c
    and 15
    add a,e
    jp p,.not_low
    xor a
.not_low:
    cp 16
    jr c,.not_high
    ld a,15
.not_high:
    rlca
    rlca
    rlca
    rlca
    or (ix+CHAN.VOL)
    ld l,a
    ld h,high vol_tab
    ld a,(hl)
    bit 0,b
    jr nz,.no_env
    bit 0,(ix+CHAN.ENV)
    jr z,.no_env
    or 0x10
.no_env:
    ld (ix+CHAN.OVOL),a

    ; noise or envelope
    ld a,b
    rrca
    and 31
    bit 7,c
    jr nz,.envelope
    add a,(ix+CHAN.NSLIDE)
    ld (pt3_noise_add),a
    bit 5,c
    jr z,.mixer
    ld (ix+CHAN.NSLIDE),a
    jr .mixer
.envelope:
    bit 4,a
    jr z,.env_plus
    or 0xE0
.env_plus:
    add a,(ix+CHAN.ESLIDE)
    bit 5,c
    jr z,.env_once
    ld (ix+CHAN.ESLIDE),a
.env_once:
    ld e,a
    rla
    sbc a,a
    ld d,a
    ld hl,(env_sum)
    add hl,de
    ld (env_sum),hl
.mixer:
    ld a,c
    rlca
    and 1
    rlca
    rlca
    rlca                    ; noise off
    bit 4,c
    jr z,.tone_on
    or 1                    ; tone off
.tone_on:
    ld (ix+CHAN.OMIX),a

    ; next lines of the sample and the ornament
    ld l,(ix+CHAN.SMP)
    ld h,(ix+CHAN.SMP+1)
    ld a,(ix+CHAN.SPOS)
    call .advance
    ld (ix+CHAN.SPOS),a
    ld l,(ix+CHAN.ORN)
    ld h,(ix+CHAN.ORN+1)
    ld a,(ix+CHAN.OPOS)
    call .advance
    ld (ix+CHAN.OPOS),a

.tremolo:
    ld a,(ix+CHAN.TCNT)
    or a
    ret z
    dec a
    ld (ix+CHAN.TCNT),a
    ret nz
    ld a,(ix+CHAN.ON)
    xor 1
    ld (ix+CHAN.ON),a
    ld a,(ix+CHAN.TON)
    jr nz,.tremolo_on
    ld a,(ix+CHAN.TOFF)
.tremolo_on:
    ld (ix+CHAN.TCNT),a
    ret

; HL -> loop position, length; A = position
.advance:
    inc a
    inc hl
    cp (hl)
    ret c
    dec hl
    ld a,(hl)
    ret

pt3_frame:
    ld a,255
    ld (regs+13),a
    xor a
    ld (chan_a+CHAN.HIT),a
    ld (chan_b+CHAN.HIT),a
    ld (chan_c+CHAN.HIT),a

    ld hl,pt3_tick
    inc (hl)
    ld a,(pt3_speed)
    dec a
    cp (hl)
    jr nc,.same_row
    ld (hl),0
    ld hl,pt3_row
    inc (hl)

    ld ix,chan_a
    dec (ix+CHAN.ROWS)
    jr nz,.chan_b
    ; the first channel ends the pattern
    ld l,(ix+CHAN.NEXT)
    ld h,(ix+CHAN.NEXT+1)
    ld a,(hl)
    or a
    jr nz,.same_pattern
    ld a,(pt3_pos)
    inc a
    ld hl,song+M_NUM_POS
    cp (hl)
    jr c,.position
    ld a,(song+M_LOOP_POS)
.position:
    call set_position
    ld ix,chan_a
.same_pattern:
    call next_event
.chan_b:
    ld ix,chan_b
    dec (ix+CHAN.ROWS)
    call z,next_event
    ld ix,chan_c
    dec (ix+CHAN.ROWS)
    call z,next_event
.same_row:

    ld hl,(env_period)
    ld de,(env_slide)
    add hl,de
    ld (env_sum),hl
    ld ix,chan_a
    call play_channel
    ld ix,chan_b
    call play_channel
    ld ix,chan_c
    call play_channel

    ; collect the registers
    ld hl,(chan_a+CHAN.OTONE)
    ld (regs+0),hl
    ld hl,(chan_b+CHAN.OTONE)
    ld (regs+2),hl
    ld hl,(chan_c+CHAN.OTONE)
    ld (regs+4),hl
    ld a,(pt3_noise)
    ld hl,pt3_noise_add
    add a,(hl)
    and 31
    ld (regs+6),a
    ld a,(chan_c+CHAN.OMIX)
    add a,a
    ld hl,chan_b+CHAN.OMIX
    or (hl)
    add a,a
    ld hl,chan_a+CHAN.OMIX
    or (hl)
    ld (regs+7),a
    ld a,(chan_a+CHAN.OVOL)
    ld (regs+8),a
    ld a,(chan_b+CHAN.OVOL)
    ld (regs+9),a
    ld a,(chan_c+CHAN.OVOL)
    ld (regs+10),a
    ld hl,(env_sum)
    ld (regs+11),hl

    ; envelope slide
    ld hl,env_slcnt
    ld a,(hl)
    or a
    ret z
    dec (hl)
    ret nz
    ld a,(env_sldelay)
    ld (hl),a
    ld hl,(env_slide)
    ld de,(env_slstep)
    add hl,de
    ld (env_slide),hl
    ret
