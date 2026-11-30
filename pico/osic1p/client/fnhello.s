;=====================================================================
; FNHELLO.S -- find the FujiNet C1P card and make one FujiBus round
; trip. Prints FNHELLO PASS or FNHELLO FAIL <step>.
;=====================================================================

        .include "c1pcon.inc"
        .include "pipe.inc"
        .include "fnbus.inc"

.segment "STARTUP"

start:  cld
        ldx #$FF
        txs
        jsr con_init
        jsr con_print
        .byte "FNHELLO: ", 0
        jsr pipe_init
        bcc :+
        lda #'1'
        jmp fail
:       jsr con_print
        .byte "CARD AT C200", 13, 0
        lda #$70                ; FUJI: GET_ADAPTERCONFIG_EXTENDED
        ldx #$C4
        ldy #0
        jsr fb_new
        jsr fb_call
        bcc :+
        lda #'2'
        jmp fail
:       beq :+
        lda #'3'
        jmp fail
:       jsr con_print
        .byte "FUJINET ", 0
        lda #<(RXBUF + 6 + 125) ; fn_version
        sta str_ptr
        lda #>(RXBUF + 6 + 125)
        sta str_ptr+1
        ldx #15
        jsr con_nstr
        jsr con_print
        .byte 13, "FNHELLO PASS", 13, 0
        jmp halt

fail:   pha
        jsr con_print
        .byte 13, "FNHELLO FAIL ", 0
        pla
        jsr con_putc
        jmp halt
