;=====================================================================
; FDCTEST.S -- the card's 610 floppy at register level, on drive B with
; pattern.65d (mk65d.py pattern) in slot 2.
;
; 1 the card      2 drive B ready    3 track 0 found
; 4 the index every 200 ms           5-7 every track's header and data
; 8 a sector rewritten in place on track 39 reads back
; 9 the pattern rewritten reads back
; Prints FDCTEST PASS or FDCTEST FAIL <step>.
;=====================================================================

        .include "c1pcon.inc"
        .include "pipe.inc"

FLOPIN  = $C000                 ; PIA port A / DDRA
FLOPCA  = $C001
FLOPOT  = $C002                 ; PIA port B / DDRB
FLOPCB  = $C003
ACIA    = $C010
ACIADAT = $C011

.segment "ZEROPAGE"
track:  .res 1
base:   .res 1
mask:   .res 1
pages:  .res 1
stamp:  .res 1
steps:  .res 1

.segment "STARTUP"

start:  cld
        ldx #$FF
        txs
        jsr con_init
        jsr con_print
        .byte "FDCTEST", 13, 0
        jsr pipe_init
        bcc :+
        lda #'1'
        jmp fail
:       lda #0                  ; PA6 an output, low: drive B
        sta FLOPCA
        lda #$40
        sta FLOPIN
        lda #4
        sta FLOPCA
        lda #0
        sta FLOPIN
        lda #0                  ; port B all outputs, all high
        sta FLOPCB
        lda #$FF
        sta FLOPOT
        lda #4
        sta FLOPCB
        lda #$FF
        sta FLOPOT
        lda FLOPIN
        and #$10
        beq :+
        lda #'2'
        jmp fail

:       lda #90                 ; out to track 0
        sta steps
@home:  lda FLOPIN
        and #$02
        beq @there
        lda #$FF
        sta FLOPOT
        lda #$F7
        sta FLOPOT
        lda #$FF
        sta FLOPOT
        ldx #8
        jsr delay
        dec steps
        bne @home
        lda #'3'
        jmp fail
@there: lda #$7F                ; head down
        sta FLOPOT
        ldx #32
        jsr delay

        jsr hole                ; one revolution, by the pipe's 1 kHz tick
        lda PIPE_TICK
        sta stamp
        jsr hole
        lda PIPE_TICK
        sec
        sbc stamp
        sta stamp
        jsr con_print
        .byte "INDEX ", 0
        lda stamp
        jsr con_hex
        lda #13
        jsr con_putc
        lda stamp
        cmp #195
        bcc @slow
        cmp #206
        bcc @tracks
@slow:  lda #'4'
        jmp fail

@tracks: lda #0
        sta track
        sta mask
@next:  jsr verify
        bcc :+
        jmp fail
:       lda #'.'
        jsr con_putc
        inc track
        lda track
        cmp #40
        beq @write
        jsr stepin
        jmp @next

@write: dec track               ; the head is on 39
        lda #$5A
        jsr rewrite
        lda #$5A
        sta mask
        jsr verify
        bcc :+
        lda #'8'
        jmp fail
:       lda #0
        jsr rewrite
        lda #0
        sta mask
        jsr verify
        bcc :+
        lda #'9'
        jmp fail
:       lda #$FF                ; head up
        sta FLOPOT
        jsr con_print
        .byte 13, "FDCTEST PASS", 13, 0
        jmp halt

stepin: lda #$7B
        sta FLOPOT
        lda #$73
        sta FLOPOT
        lda #$7B
        sta FLOPOT
        ldx #8
        jmp delay

; The index's leading edge.
hole:   lda FLOPIN
        bpl hole
@inside: lda FLOPIN
        bmi @inside
        rts

; RSACIA: the index, then the ACIA reset; then the 4 header bytes.
header: jsr hole
@out:   lda FLOPIN
        bpl @out
        lda #$03
        sta ACIA
        lda #$58
        sta ACIA
        jsr getb
        cmp #$43
        bne @bad
        jsr getb
        cmp #$57
        bne @bad
        jsr getb
        sta stamp
        jsr getb
        lda track               ; the track number in BCD
        ldx #0
@tens:  cmp #10
        bcc @bcd
        sbc #10
        inx
        bne @tens
@bcd:   sta base
        txa
        asl a
        asl a
        asl a
        asl a
        ora base
        cmp stamp
        bne @bad
        clc
        rts
@bad:   sec
        rts

; This track's sector: byte n is (track * 7 + n) EOR mask. Carry set and A
; the step on a mismatch.
verify: jsr header
        bcc :+
        lda #'5'
        rts
:       jsr getb
        cmp #$76
        bne @mark
        jsr getb
        cmp #1
        bne @mark
        jsr getb
        cmp #8
        beq :+
@mark:  lda #'6'
        sec
        rts
:       lda track
        asl a
        asl a
        asl a
        sec
        sbc track
        sta base
        lda #8
        sta pages
        ldy #0
@byte:  jsr getb
        sta stamp
        tya
        clc
        adc base
        eor mask
        cmp stamp
        bne @data
        iny
        bne @byte
        dec pages
        bne @byte
        clc
        rts
@data:  lda #'7'
        sec
        rts

; DSKWRT on this track's sector 1, its bytes (track * 7 + n) EOR A.
rewrite: sta mask
        jsr header
        ldy #160                ; 800 us
        jsr wait5
        lda #$7E                ; write on
        sta FLOPOT
        ldy #40                 ; 200 us
        jsr wait5
        lda #$7C                ; erase on
        sta FLOPOT
        ldy #160
        jsr wait5
        lda #$76
        jsr putb
        lda #1
        jsr putb
        lda #8
        jsr putb
        lda track
        asl a
        asl a
        asl a
        sec
        sbc track
        sta base
        lda #8
        sta pages
        ldy #0
@byte:  tya
        clc
        adc base
        eor mask
        jsr putb
        iny
        bne @byte
        dec pages
        bne @byte
        lda #$47
        jsr putb
        lda #$53
        jsr putb
        ldx #4
        jsr delay
        lda #$7D                ; write off
        sta FLOPOT
        ldy #100
        jsr wait5
        lda #$7F                ; erase off
        sta FLOPOT
        rts

getb:   lda ACIA
        lsr a
        bcc getb
        lda ACIADAT
        rts

putb:   pha
@full:  lda ACIA
        and #$02
        beq @full
        pla
        sta ACIADAT
        rts

; Y times 5 us at 1 MHz.
wait5:  dey
        bne wait5
        rts

; X times about 1.3 ms at 1 MHz.
delay:  ldy #$F8
@inner: dey
        bne @inner
        dex
        bne delay
        rts

fail:   pha
        jsr con_print
        .byte 13, "FDCTEST FAIL ", 0
        pla
        jsr con_putc
        jmp halt
