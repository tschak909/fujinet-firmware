;=====================================================================
; PIPE.INC -- the card's FujiBus pipe at $C200 (fuji_pipe.h).
;
; An NMOS 6502 reads the target of STA abs,X and of an indexed read that
; crosses a page, and RMW instructions write twice, so the pipe is only
; ever read with LDA/BIT abs and written with STA abs: a stray read of
; GETC loses a byte.
;
;   pipe_init  carry clear when the card answers; its pipe is flushed
;   pipe_put   send A; keeps X and Y
;   pipe_get   A = the next byte; carry set after FBWAIT ms with none;
;              keeps Y
;=====================================================================

PIPE_DATA   = $C200             ; GETC / PUTC
PIPE_STATUS = $C201             ; STATUS / CONTROL
PIPE_TICK   = $C202             ; 1 kHz
ST_AVAIL    = $80
ST_SIG      = $2C
ST_SIGMASK  = $7E
ST_TXFULL   = $01
CTL_FLUSH   = $08
FBWAIT      = 3000

.segment "ZEROPAGE"
wait_ms:   .res 2
last_tick: .res 1
tick_delta: .res 1

.segment "CODE"

pipe_init:
        lda PIPE_STATUS
        and #ST_SIGMASK
        cmp #ST_SIG
        bne @none
        lda #CTL_FLUSH
        sta PIPE_STATUS
        clc
        rts
@none:  sec
        rts

pipe_put:
        pha
@full:  lda PIPE_STATUS
        and #ST_TXFULL
        bne @full
        pla
        sta PIPE_DATA
        rts

pipe_get:
        lda #<FBWAIT
        sta wait_ms
        lda #>FBWAIT
        sta wait_ms+1
        lda PIPE_TICK
        sta last_tick
@poll:  lda PIPE_STATUS
        bmi @have
        lda PIPE_TICK
        cmp last_tick
        beq @poll
        tax
        sec
        sbc last_tick           ; the milliseconds gone by
        stx last_tick
        sta tick_delta
        lda wait_ms
        sec
        sbc tick_delta
        sta wait_ms
        lda wait_ms+1
        sbc #0
        sta wait_ms+1
        bcs @poll
        sec                     ; time is up
        rts
@have:  lda PIPE_DATA
        clc
        rts
