/* bench.h -- a card on the host: the CPU's reads and writes go through the same
 * inline bus side core1 runs, each costing a few microseconds of the 0.98 MHz
 * 6502's time, with core0's service every 50 us; fake_esp.h stands in for the
 * ESP32. */
#ifndef BENCH_H
#define BENCH_H

#include "c1p_card.h"
#include "check.h"
#include "fake_esp.h"

static c1p_card_t card;
static uint32_t now = 1000;
static uint32_t serviced = 1000;

static inline void service_due(void)
{
    while ((int32_t)(now - serviced) >= 50)
    {
        serviced += 50;
        c1p_card_service(&card, serviced);
        fe_pump(&card.link, serviced);
    }
}

/* Lets `micros` of time pass. */
static inline void run_us(uint32_t micros)
{
    uint32_t end = now + micros;
    while ((int32_t)(end - now) > 0)
    {
        c1p_bus_idle(&card, now);
        now += 10;
        service_due();
    }
}

/* A read as the CPU makes it; `cost` us of the instruction around it. */
static inline uint8_t peek_cost(uint16_t addr, uint32_t cost)
{
    uint8_t val = 0xFF;
    c1p_bus_idle(&card, now);
    if (c1p_peek(&card, addr, now, &val))
        c1p_after_read(&card, addr);
    else
        val = 0xFF;
    now += cost;
    service_due();
    return val;
}

static inline uint8_t peek(uint16_t addr)
{
    return peek_cost(addr, 4);
}

static inline void poke(uint16_t addr, uint8_t val)
{
    c1p_bus_idle(&card, now);
    c1p_write(&card, addr, val, now);
    now += 4;
    service_due();
}

/* A card with everything on and empty slots; the link up or not. */
static inline void bench_start(bool link_up)
{
    fe_reset();
    c1p_settings_t settings = {C1P_SET_ALL, 0};
    serviced = now;
    c1p_card_init(&card, &settings, 0, fe_tx, NULL, now);
    if (link_up)
        fuji_iolink_set_up(&card.link, true, now);
}

/* A .65d in `slot`: `tracks` of nine blocks, each track filled by fill_track(). */
static inline uint8_t *bench_disk(int slot, uint32_t tracks, int writable)
{
    fe_disk(slot, tracks, C1P_BLOCKS, writable);
    return fe.disk[slot].img;
}

/* Polls PA until bit 7 reads `want`, as WAITIH does; false after `limit` us. */
static inline bool wait_index(uint8_t want, uint32_t limit)
{
    uint32_t start = now;
    while ((uint32_t)(now - start) < limit)
        if (((peek_cost(0xC000, 7) & 0x80) != 0) == want)
            return true;
    return false;
}

/* DSKBYT: polls RDRF, then reads RDR; false after `limit` us. */
static inline bool disk_byte(uint8_t *val, uint32_t limit)
{
    uint32_t start = now;
    while ((uint32_t)(now - start) < limit)
        if (peek_cost(0xC010, 9) & C1P_ACIA_RDRF)
        {
            *val = peek(0xC011);
            return true;
        }
    return false;
}

/* DKWTX: polls TDRE, then writes TDR. */
static inline void disk_put(uint8_t val)
{
    while (!(peek_cost(0xC010, 10) & C1P_ACIA_TDRE))
        ;
    poke(0xC011, val);
}

/* The ROM's PIA set-up at $FC0C: port A in, port B out and all high. */
static inline void pia_setup(void)
{
    poke(0xC001, 0x00);
    poke(0xC000, 0x00);
    poke(0xC001, 0x04);
    poke(0xC003, 0x00);
    poke(0xC002, 0xFF);
    poke(0xC003, 0x04);
    poke(0xC002, 0xFF);
}

/* RSACIA after WAITIH: the index, then the ACIA reset. */
static inline bool sync_index(uint32_t limit)
{
    if (!wait_index(0, limit) || !wait_index(1, limit))
        return false;
    poke(0xC010, 0x03);
    poke(0xC010, 0x58);
    return true;
}

#endif /* BENCH_H */
