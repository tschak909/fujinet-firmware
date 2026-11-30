;=====================================================================
; RAMTEST.S -- the card's three 8K RAM blocks, loaded at $0300 so it runs
; with any of them off. With block 2 ($6000) on, it tests all three, turns
; block 2 off for the next reset and asks for one; booted again, it finds
; $6000 gone, tests the others, turns block 2 back on at once and tests
; it. Prints RAMTEST RESET NOW, then RAMTEST PASS, or RAMTEST FAIL <step>.
;=====================================================================

        .include "c1pcon.inc"
        .include "pipe.inc"

CTL_INFO = $60
CTL_ON   = $40
CTL_OFF  = $50
SET_RAM2 = $04

.segment "ZEROPAGE"
ptr:    .res 2
pages:  .res 1
salt:   .res 1

.segment "BSS"
info:   .res 6

.segment "STARTUP"

start:  cld
        ldx #$FF
        txs
        jsr con_init
        jsr con_print
        .byte "RAMTEST", 13, 0
        jsr pipe_init
        bcc :+
        lda #'1'
        jmp fail
:       lda #CTL_INFO           ; 'C' '1' saved forced on prefs
        sta PIPE_STATUS
        ldx #0
@info:  jsr pipe_get
        bcc :+
        lda #'2'
        jmp fail
:       sta info,x
        inx
        cpx #6
        bne @info
        lda info
        cmp #'C'
        bne @bad
        lda info+1
        cmp #'1'
        beq @shown
@bad:   lda #'2'
        jmp fail
@shown: jsr con_print
        .byte "SAVED ", 0
        lda info+2
        jsr con_hex
        jsr con_print
        .byte " ON ", 0
        lda info+4
        jsr con_hex
        lda #13
        jsr con_putc

        lda info+4
        and #SET_RAM2
        beq second

        lda #$20                ; first boot: all three, then $6000 off at reset
        ldx #'A'
        jsr block
        lda #$40
        ldx #'B'
        jsr block
        lda #$60
        ldx #'C'
        jsr block
        lda #CTL_OFF | SET_RAM2
        sta PIPE_STATUS
        jsr con_print
        .byte "RAMTEST RESET NOW", 13, 0
        jmp halt

second: lda #$55                ; $6000 must not hold what's written now
        sta $6000
        lda $6000
        cmp #$55
        bne :+
        lda #'D'
        jmp fail
:       lda #$20
        ldx #'A'
        jsr block
        lda #$40
        ldx #'B'
        jsr block
        lda #CTL_ON | SET_RAM2  ; on at once
        sta PIPE_STATUS
        lda #$60
        ldx #'C'
        jsr block
        jsr con_print
        .byte "RAMTEST PASS", 13, 0
        jmp halt

; The 8K block at page A: a pattern written through, then read back; a
; mismatch fails with step X.
block:  sta ptr+1
        stx salt
        jsr fill
        ldx salt
        lda ptr+1
        sec
        sbc #$20                ; back to the block's start
        sta ptr+1
        lda #32
        sta pages
        ldy #0
@check: tya
        eor ptr+1
        eor salt
        cmp (ptr),y
        bne @wrong
        iny
        bne @check
        inc ptr+1
        dec pages
        bne @check
        rts
@wrong: txa
        jmp fail

fill:   lda #0
        sta ptr
        lda #32
        sta pages
        ldy #0
@write: tya
        eor ptr+1
        eor salt
        sta (ptr),y
        iny
        bne @write
        inc ptr+1
        dec pages
        bne @write
        rts

fail:   pha
        jsr con_print
        .byte 13, "RAMTEST FAIL ", 0
        pla
        jsr con_putc
        jmp halt
