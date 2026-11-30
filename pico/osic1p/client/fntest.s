;=====================================================================
; FNTEST.S -- the basic FujiNet test for the C1P card.
;
; 1 find the card   2 adapter config (SSID, IP, version)
; 3 host slots      4 open N1:HTTP://127.0.0.1:8061/FNTEST.TXT, which
;                     run.sh's `; http` serves
; 5 read it         6 compare it with the expected text
; Prints FNTEST PASS or FNTEST FAIL <step>.
;=====================================================================

        .include "c1pcon.inc"
        .include "pipe.inc"
        .include "fnbus.inc"

FUJI    = $70
NET1    = $71

.segment "ZEROPAGE"
tries:  .res 1
avail:  .res 2
host:   .res 1
hptr:   .res 2

.segment "STARTUP"

start:  cld
        ldx #$FF
        txs
        jsr con_init
        jsr con_print
        .byte "FNTEST", 13, 0
        jsr pipe_init
        bcc :+
        lda #'1'
        jmp fail

:       lda #FUJI               ; GET_ADAPTERCONFIG_EXTENDED
        ldx #$C4
        ldy #0
        jsr fb_new
        jsr call
        bcc :+
        lda #'2'
        jmp fail
:       jsr con_print
        .byte "SSID ", 0
        lda #<(RXBUF + 6)
        ldy #>(RXBUF + 6)
        ldx #18
        jsr field
        jsr con_print
        .byte 13, "IP   ", 0
        lda #<(RXBUF + 6 + 140)
        ldy #>(RXBUF + 6 + 140)
        ldx #16
        jsr field
        jsr con_print
        .byte 13, "VER  ", 0
        lda #<(RXBUF + 6 + 125)
        ldy #>(RXBUF + 6 + 125)
        ldx #15
        jsr field

        lda #FUJI               ; READ_HOST_SLOTS: 8 x 32 bytes
        ldx #$F4
        ldy #0
        jsr fb_new
        jsr call
        bcc :+
        lda #'3'
        jmp fail
:       lda #0
        sta host
@hosts: lda host
        asl a
        asl a
        asl a
        asl a
        asl a
        clc
        adc #<(RXBUF + 6)
        sta hptr
        lda #>(RXBUF + 6)
        adc #0
        sta hptr+1
        ldy #0
        lda (hptr),y
        beq @nexth
        jsr con_print           ; (it moves str_ptr)
        .byte 13, "HOST ", 0
        lda host
        clc
        adc #'1'
        jsr con_putc
        lda #' '
        jsr con_putc
        lda hptr
        sta str_ptr
        lda hptr+1
        sta str_ptr+1
        ldx #17
        jsr con_nstr
@nexth: inc host
        lda host
        cmp #8
        bne @hosts

        lda #NET1               ; OPEN: mode 4 = read, no translation
        ldx #'O'
        ldy #2
        jsr fb_new
        lda #4
        jsr fb_byte
        lda #0
        jsr fb_byte
        lda #<url
        sta str_ptr
        lda #>url
        sta str_ptr+1
        jsr fb_str
        jsr call
        bcc :+
        lda #'4'
        jmp fail

:       lda #40                 ; STATUS until bytes are waiting: avail u16 first
        sta tries
@stat:  lda #NET1
        ldx #'S'
        ldy #0
        jsr fb_new
        jsr call
        bcs @nost
        lda RXBUF + 6
        sta avail
        lda RXBUF + 7
        sta avail+1
        ora avail
        bne @read
        ldx #40
        jsr delay
        dec tries
        bne @stat
@nost:  lda #'5'
        jmp fail

@read:  lda #NET1               ; READ avail bytes: one u16 param
        ldx #'R'
        ldy #5
        jsr fb_new
        lda avail
        jsr fb_byte
        lda avail+1
        jsr fb_byte
        jsr call
        bcc :+
        lda #'5'
        jmp fail
:       lda fb_len+1            ; compare with the expected text
        bne @diff
        lda fb_len
        cmp #explen
        bne @diff
        ldy #0
@cmp:   lda RXBUF + 6,y
        cmp expect,y
        bne @diff
        iny
        cpy #explen
        bne @cmp
        jsr con_print
        .byte 13, "READ ", 0
        lda #<expect
        sta str_ptr
        lda #>expect
        sta str_ptr+1
        ldx #explen - 2
        jsr con_nstr

        lda #NET1               ; CLOSE
        ldx #'C'
        ldy #0
        jsr fb_new
        jsr fb_call
        jsr con_print
        .byte 13, "FNTEST PASS", 13, 0
        jmp halt
@diff:  lda #'6'
        jmp fail

; fb_call, carry set on no reply or a NAK.
call:   jsr fb_call
        bcs @none
        beq @yes
        sec
@none:  rts
@yes:   clc
        rts

; Prints up to X bytes at A (low), Y (high).
field:  sta str_ptr
        sty str_ptr+1
        jmp con_nstr

; X times about 1.3 ms at 1 MHz.
delay:  ldy #$F8
@inner: dey
        bne @inner
        dex
        bne delay
        rts

fail:   pha
        jsr con_print
        .byte 13, "FNTEST FAIL ", 0
        pla
        jsr con_putc
        jmp halt

url:    .byte "N1:HTTP://127.0.0.1:8061/FNTEST.TXT", 0
expect: .byte "FUJINET C1P FNTEST OK", 13, 10
explen = * - expect
