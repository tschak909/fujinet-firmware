// The SYN600 ROM's disk boot ($FC00-$FC90) against the card: with no ESP32 yet,
// then once the link comes up with a .65d in slot 1.
#include "bench.h"

static uint8_t memory[0x10000];

// Steps once away, then in to track 0 with 30 ms between steps, loads the head,
// waits out the index and loads the pages track 0 names. False if it hung.
static bool rom_boot(uint32_t limit, uint16_t *entry)
{
    pia_setup();
    uint8_t port_b = 0xFB;
    for (int steps = 0; steps < 90; steps++)
    {
        poke(0xC002, port_b);
        poke(0xC002, port_b & 0xF7);
        poke(0xC002, port_b | 0x08);
        run_us(30500);
        if (!(peek(0xC000) & 0x02))
            break;
        port_b = 0xFF;
    }
    if (peek(0xC000) & 0x02)
        return false;
    poke(0xC002, 0x7F);
    run_us(161000);
    if (!sync_index(limit))
        return false;
    uint8_t high, low, pages;
    if (!disk_byte(&high, limit) || !disk_byte(&low, limit) || !disk_byte(&pages, limit))
        return false;
    uint16_t addr = (uint16_t)(high << 8 | low);
    for (uint32_t idx = 0; idx < pages * 256u; idx++)
        if (!disk_byte(&memory[(uint16_t)(addr + idx)], limit))
            return false;
    poke(0xC002, 0xFF);
    *entry = addr;
    return true;
}

// Track 0 as OS-65D's: $2200, 8 pages, then a pattern.
static void os65d_track0(uint8_t *img)
{
    img[0] = 0x22;
    img[1] = 0x00;
    img[2] = 0x08;
    for (int idx = 0; idx < 2048; idx++)
        img[3 + idx] = (uint8_t)(idx * 5 + 1);
}

static bool loaded_right(void)
{
    for (int idx = 0; idx < 2048; idx++)
        if (memory[0x2200 + idx] != (uint8_t)(idx * 5 + 1))
            return false;
    return true;
}

int main(void)
{
    uint16_t entry = 0;

    // No ESP32: drive A is ready but its track never arrives, so no index comes
    // and the ROM waits, as it would for a drive spinning up.
    bench_start(false);
    os65d_track0(bench_disk(0, 40, 1));
    CHECK(!rom_boot(1000000, &entry));
    CHECK_EQ(peek(0xC000) & C1P_PA_NOT_READY_A, 0);

    // The link comes up: the same wait ends and the boot completes.
    fuji_iolink_set_up(&card.link, true, now);
    CHECK(sync_index(3000000));
    uint8_t high = 0;
    CHECK(disk_byte(&high, 100000));
    CHECK_EQ(high, 0x22);

    // A fresh boot with the link already up.
    bench_start(true);
    os65d_track0(bench_disk(0, 40, 1));
    run_us(50000);
    memset(memory, 0, sizeof(memory));
    CHECK(rom_boot(3000000, &entry));
    CHECK_EQ(entry, 0x2200);
    CHECK(loaded_right());

    // An empty slot 1: drive A reads not ready and never shows an index.
    bench_start(true);
    pia_setup();
    run_us(1500000);
    CHECK(peek(0xC000) & C1P_PA_NOT_READY_A);
    CHECK(!wait_index(0, 500000));

    fe_reset();
    return check_done("test_rom_boot");
}
