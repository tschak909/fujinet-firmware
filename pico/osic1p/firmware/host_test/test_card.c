// The card's address map, RAM blocks, settings, reset and pipe.
#include "bench.h"

static bool answers(uint16_t addr)
{
    uint8_t val;
    return c1p_peek(&card, addr, now, &val);
}

static void read_info(uint8_t *info)
{
    poke(C1P_PIPE_BASE + FUJI_PIPE_CONTROL, C1P_CTL_INFO);
    run_us(1000);
    for (int idx = 0; idx < C1P_INFO_LEN; idx++)
    {
        CHECK(peek(C1P_PIPE_BASE + FUJI_PIPE_STATUS) & FUJI_PIPE_ST_AVAIL);
        info[idx] = peek(C1P_PIPE_BASE + FUJI_PIPE_GETC);
    }
}

int main(void)
{
    bench_start(true);

    // What the 600 board decodes is never answered, whatever is on.
    const uint16_t onboard[] = {0x0000, 0x1FFF, 0xA000, 0xBFFF, 0xD000, 0xD3FF, 0xD400,
                                0xD800, 0xDF00, 0xF000, 0xF001, 0xF7C0, 0xF800, 0xFFFC};
    for (unsigned idx = 0; idx < sizeof(onboard) / sizeof(onboard[0]); idx++)
        CHECK(!answers(onboard[idx]));
    // Nor the 610's unused I/O, nor the rest of $C000.
    CHECK(!answers(0xC004));
    CHECK(!answers(0xC012));
    CHECK(!answers(0xC0FF));
    CHECK(!answers(0xC100));
    CHECK(!answers(0xC204));
    CHECK(!answers(0x8000));
    CHECK(answers(0xC000) && answers(0xC003) && answers(0xC010) && answers(0xC011));
    CHECK(answers(0xC200) && answers(0xC203));

    // 24K of RAM at $2000.
    poke(0x2000, 0x11);
    poke(0x3FFF, 0x22);
    poke(0x4000, 0x33);
    poke(0x7FFF, 0x44);
    CHECK_EQ(peek(0x2000), 0x11);
    CHECK_EQ(peek(0x3FFF), 0x22);
    CHECK_EQ(peek(0x4000), 0x33);
    CHECK_EQ(peek(0x7FFF), 0x44);

    // A block turned off goes quiet only at the next reset; one turned on answers now.
    poke(C1P_PIPE_BASE + FUJI_PIPE_CONTROL, C1P_CTL_OFF | C1P_SET_RAM2);
    CHECK(answers(0x6000));
    CHECK(c1p_card_take_save(&card));
    CHECK(!c1p_card_take_save(&card));
    c1p_bus_reset(&card, now);
    CHECK(!answers(0x6000));
    CHECK(answers(0x4000));
    poke(0x6000, 0x55); // dropped
    poke(C1P_PIPE_BASE + FUJI_PIPE_CONTROL, C1P_CTL_ON | C1P_SET_RAM2);
    CHECK(answers(0x6000));
    CHECK(peek(0x6000) != 0x55);

    // The floppy off: the PIA and ACIA go quiet.
    poke(C1P_PIPE_BASE + FUJI_PIPE_CONTROL, C1P_CTL_OFF | C1P_SET_FLOPPY);
    c1p_bus_reset(&card, now);
    CHECK(!answers(0xC000) && !answers(0xC010));
    CHECK(answers(0xC200));

    // A DIP switch forces a block off, and CONTROL can't bring it back.
    c1p_card_force_off(&card, C1P_SET_RAM0);
    CHECK(!answers(0x2000));
    poke(C1P_PIPE_BASE + FUJI_PIPE_CONTROL, C1P_CTL_ON | C1P_SET_RAM0);
    CHECK(!answers(0x2000));

    // INFO: the signature, saved, forced off, in force and the prefs.
    poke(C1P_PIPE_BASE + FUJI_PIPE_CONTROL, C1P_CTL_PREFS | C1P_PREF_48X12 | C1P_PREF_COLOR);
    uint8_t info[C1P_INFO_LEN];
    read_info(info);
    CHECK(info[0] == 'C' && info[1] == '1');
    CHECK_EQ(info[2], C1P_SET_RAM); // floppy saved off
    CHECK_EQ(info[3], C1P_SET_RAM0);
    CHECK_EQ(info[4], C1P_SET_RAM1 | C1P_SET_RAM2);
    CHECK_EQ(info[5], C1P_PREF_48X12 | C1P_PREF_COLOR);

    // The pipe's signature, and a FujiBus frame through it gets its reply.
    uint8_t status = peek(C1P_PIPE_BASE + FUJI_PIPE_STATUS);
    CHECK_EQ(status & FUJI_PIPE_ST_SIGMSK, FUJI_PIPE_ST_SIG);
    uint8_t frame[64];
    size_t len = fujibus_build_request(0x70, 0xE8, NULL, 0, NULL, 0, frame, sizeof(frame));
    for (size_t idx = 0; idx < len; idx++)
        poke(C1P_PIPE_BASE + FUJI_PIPE_PUTC, frame[idx]);
    run_us(20000);
    CHECK(peek(C1P_PIPE_BASE + FUJI_PIPE_STATUS) & FUJI_PIPE_ST_AVAIL);
    CHECK_EQ(peek(C1P_PIPE_BASE + FUJI_PIPE_GETC), 0xC0);
    CHECK_EQ(fe.last_fuji, 0xE8);

    // TICK counts milliseconds.
    uint8_t tick = peek(C1P_PIPE_BASE + FUJI_PIPE_TICK);
    run_us(10000);
    CHECK_EQ((uint8_t)(peek(C1P_PIPE_BASE + FUJI_PIPE_TICK) - tick), 10);

    // Power on: card RAM is cleared and CONFIG goes back into slot 1.
    bench_start(true);
    poke(0x2000, 0x99);
    c1p_card_power_on(&card);
    run_us(20000);
    CHECK_EQ(peek(0x2000), 0);
    CHECK_EQ(fe.last_fuji, CMD_FUJI_SET_BOOT_MODE);

    fe_reset();
    return check_done("test_card");
}
