/* c1p_card.h -- the FujiNet Challenger 1P card: an RP2354B on the 600 board's J1,
 * where a Model 610 would plug in.
 *
 *   $2000-$7FFF  three 8K RAM blocks                      (one enable each)
 *   $C000-$C003  the 610's floppy PIA  \  drives A and B  (floppy enable)
 *   $C010-$C011  the 610's floppy ACIA /  are slots 1-2
 *   $C200-$C203  the FujiBus pipe (fuji_pipe.h)
 *
 * CONTROL (the pipe's +1) also takes the card's settings: a block turned on
 * answers at once, one turned off goes quiet at the next reset. A DIP switch
 * forces RAM or the floppy off whatever is saved. Reads are a peek, driven onto
 * the bus, then their side effects; core1, MAME and the host tests share them.
 */
#ifndef C1P_CARD_H
#define C1P_CARD_H

#include <stdbool.h>
#include <stdint.h>

#include "c1p_disk.h"
#include "c1p_inline.h"
#include "fuji_iolink.h"
#include "fuji_pipe.h"
#include "fuji_tcache.h"

/* ---- RP2354B pins, as FujiNet-C1P Rev0 wires them: GPIO 0-31 are one read ---- */
#define C1P_PIN_A0     0  /* A0-A15 in */
#define C1P_PIN_D0     16 /* BD0-BD7, through a 74LVC245 */
#define C1P_PIN_RW     24 /* R/W in */
#define C1P_PIN_PHI2   25 /* Phi2 in; odd, so PWM B can count it */
#define C1P_PIN_DRIVE  26 /* '245 DIR; OE* and DD = NAND(DRIVE, Phi2, R/W) in gates */
#define C1P_PIN_IRQ    28 /* IRQ*, open drain, unused */
#define C1P_PIN_NMI    29 /* NMI*, open drain, unused */
#define C1P_PIN_DIP0   33 /* RAM off, floppy off: closed forces it off */
#define C1P_PIN_TXD    44 /* debug UART */
#define C1P_PIN_RXD    45
#define C1P_PIN_LED    47

/* ---- the address map ---- */
#define C1P_RAM_BASE   0x2000
#define C1P_RAM_SIZE   0x6000
#define C1P_RAM_BLOCK  0x2000
#define C1P_IO_PAGE    0xC000
#define C1P_PIPE_BASE  0xC200
#define C1P_VECTOR_LO  0xFFFC /* the reset vector: J1 has no RESET line */

/* ---- settings ---- */
#define C1P_SET_RAM0   0x01 /* $2000-$3FFF */
#define C1P_SET_RAM1   0x02 /* $4000-$5FFF */
#define C1P_SET_RAM2   0x04 /* $6000-$7FFF */
#define C1P_SET_RAM    (C1P_SET_RAM0 | C1P_SET_RAM1 | C1P_SET_RAM2)
#define C1P_SET_FLOPPY 0x08
#define C1P_SET_ALL    (C1P_SET_RAM | C1P_SET_FLOPPY)

/* CONFIG's preferences, kept on the card since $D800 can't be read back */
#define C1P_PREF_48X12 0x01
#define C1P_PREF_COLOR 0x02
#define C1P_PREF_32X28 0x04
#define C1P_PREF_ALL   0x07

#define C1P_CTL_ON    0x40 /* | C1P_SET_*: on now, and saved */
#define C1P_CTL_OFF   0x50 /* | C1P_SET_*: off from the next reset, and saved */
#define C1P_CTL_INFO  0x60 /* the card's info into GETC: C1P_INFO_LEN bytes */
#define C1P_CTL_PREFS 0x68 /* | C1P_PREF_*: saved */
#define C1P_CTL_SETMSK  0xF0
#define C1P_CTL_PREFMSK 0xF8
#define C1P_INFO_LEN  6    /* 'C', '1', saved, forced off, in force, prefs */
#define C1P_MARK_INFO 0x200 /* in from_host */

typedef struct {
    uint8_t enabled; /* C1P_SET_* */
    uint8_t prefs;   /* C1P_PREF_* */
} c1p_settings_t;

typedef struct {
    c1p_settings_t settings; /* in force */
    uint8_t saved;           /* C1P_SET_*, as CONTROL last left them */
    uint8_t forced_off;      /* C1P_SET_*, the DIP switches */
    uint8_t save_due;        /* atomic: saved or prefs changed, for core0 to keep */
    uint8_t info_left;       /* core0: info bytes still to stream */
    c1p_disk_t disk;
    fuji_pipe_t pipe;
    fuji_tcache_t cache;
    fuji_iolink_t link;
    uint8_t ram[C1P_RAM_SIZE];
} c1p_card_t;

/* ---- bus side ---- */

C1P_INLINE bool c1p_on(const c1p_card_t *card, uint8_t what)
{
    return (card->settings.enabled & what) != 0;
}

/* The enable bit of the RAM block holding addr, or 0 outside the card's RAM. */
C1P_INLINE uint8_t c1p_ram_bit(uint16_t addr)
{
    uint16_t offset = (uint16_t)(addr - C1P_RAM_BASE);
    return offset < C1P_RAM_SIZE ? (uint8_t)(C1P_SET_RAM0 << (offset / C1P_RAM_BLOCK)) : 0;
}

/* True when the card answers a read of addr; *val is what it drives. */
C1P_INLINE bool c1p_peek(c1p_card_t *card, uint16_t addr, uint32_t now, uint8_t *val)
{
    uint8_t ram = c1p_ram_bit(addr);
    if (ram)
    {
        *val = card->ram[addr - C1P_RAM_BASE];
        return c1p_on(card, ram);
    }
    if ((addr & 0xFF00) == C1P_IO_PAGE)
        return c1p_on(card, C1P_SET_FLOPPY) && c1p_disk_peek(&card->disk, (uint8_t)addr, now, val);
    if ((addr & 0xFFFC) != C1P_PIPE_BASE)
        return false;
    switch (addr & 3)
    {
    case FUJI_PIPE_GETC:
        *val = fuji_pipe_peekc(&card->pipe);
        break;
    case FUJI_PIPE_STATUS:
        *val = fuji_pipe_status(&card->pipe);
        break;
    case FUJI_PIPE_TICK:
        *val = fuji_pipe_tick(&card->pipe, now);
        break;
    default:
        *val = 0xFF;
        break;
    }
    return true;
}

/* The side effects of a read c1p_peek() answered. */
C1P_INLINE void c1p_after_read(c1p_card_t *card, uint16_t addr)
{
    if ((addr & 0xFF00) == C1P_IO_PAGE)
        c1p_disk_after_read(&card->disk, (uint8_t)addr);
    else if (addr == C1P_PIPE_BASE + FUJI_PIPE_GETC)
        fuji_pipe_getc(&card->pipe);
}

C1P_INLINE void c1p_control(c1p_card_t *card, uint8_t val)
{
    uint8_t blocks = val & C1P_SET_ALL;
    if (val == FUJI_PIPE_CTL_FLUSH)
        fuji_pipe_flush(&card->pipe);
    else if (val == C1P_CTL_INFO)
        fuji_pipe_mark(&card->pipe, C1P_MARK_INFO);
    else if ((val & C1P_CTL_PREFMSK) == C1P_CTL_PREFS)
    {
        card->settings.prefs = val & C1P_PREF_ALL;
        __atomic_store_n(&card->save_due, 1, __ATOMIC_RELEASE);
    }
    else if ((val & C1P_CTL_SETMSK) == C1P_CTL_ON)
    {
        card->saved |= blocks;
        card->settings.enabled |= (uint8_t)(blocks & ~card->forced_off);
        __atomic_store_n(&card->save_due, 1, __ATOMIC_RELEASE);
    }
    else if ((val & C1P_CTL_SETMSK) == C1P_CTL_OFF)
    {
        card->saved &= (uint8_t)~blocks;
        __atomic_store_n(&card->save_due, 1, __ATOMIC_RELEASE);
    }
}

C1P_INLINE void c1p_write(c1p_card_t *card, uint16_t addr, uint8_t val, uint32_t now)
{
    uint8_t ram = c1p_ram_bit(addr);
    if (ram)
    {
        if (c1p_on(card, ram))
            card->ram[addr - C1P_RAM_BASE] = val;
        return;
    }
    if ((addr & 0xFF00) == C1P_IO_PAGE)
    {
        if (c1p_on(card, C1P_SET_FLOPPY))
            c1p_disk_write(&card->disk, (uint8_t)addr, val, now);
        return;
    }
    if (addr == C1P_PIPE_BASE + FUJI_PIPE_PUTC)
        fuji_pipe_putc(&card->pipe, val);
    else if (addr == C1P_PIPE_BASE + FUJI_PIPE_CONTROL)
        c1p_control(card, val);
}

/* Between cycles. */
C1P_INLINE void c1p_bus_idle(c1p_card_t *card, uint32_t now)
{
    c1p_disk_chore(&card->disk, now);
}

/* RESET (the CPU fetched its reset vector): the PIA clears, the saved settings take
 * hold; RAM and the pipe stay. */
C1P_INLINE void c1p_bus_reset(c1p_card_t *card, uint32_t now)
{
    card->settings.enabled = (uint8_t)(card->saved & ~card->forced_off);
    c1p_disk_reset(&card->disk, now);
}

/* ---- core0 ---- */

/* `settings` are the saved ones; forced_off the DIP switches. */
void c1p_card_init(c1p_card_t *card, const c1p_settings_t *settings, uint8_t forced_off,
                   fuji_tx_fn send, void *send_ctx, uint32_t now);
/* The disk engine and the link; call it often. */
void c1p_card_service(c1p_card_t *card, uint32_t now);
/* The DIP switches moved: what they force off goes off at once. */
void c1p_card_force_off(c1p_card_t *card, uint8_t forced_off);
/* True once after CONTROL changed the saved settings or prefs, for keeping them. */
bool c1p_card_take_save(c1p_card_t *card);
/* The C1P has just been switched on: its RAM is gone, and CONFIG goes back into
 * slot 1, as on a FujiNet the computer powers. */
void c1p_card_power_on(c1p_card_t *card);

#endif /* C1P_CARD_H */
