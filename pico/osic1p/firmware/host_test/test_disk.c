// The 610 model against OS-65D's own disk routines (os65dv33.s): the index, reads
// at the bit rate, DSKWRT's sector rewrite on a packed .65d track, sectors written
// after INIT, whole-track writes, INITTK's erase to the index, and the write protect.
#include "bench.h"

#define TRACK_LEN (4 + 3 + 2048 + 2)

static uint8_t data_at(int track, int idx, int salt)
{
    return (uint8_t)(track * 13 + idx * 7 + salt);
}

// An OS-65D track packed as in a .65d: header, one 8-page sector, trailer.
static void packed_track(uint8_t *img, int track, int salt)
{
    uint8_t *trk = img + track * C1P_TRACK_BYTES;
    memset(trk, 0, C1P_TRACK_BYTES);
    uint8_t head[7] = {0x43, 0x57, (uint8_t)(track / 10 * 16 + track % 10), 0x58, 0x76, 0x01, 0x08};
    memcpy(trk, head, sizeof(head));
    for (int idx = 0; idx < 2048; idx++)
        trk[7 + idx] = data_at(track, idx + 1, salt);
    trk[7 + 2048] = 0x47;
    trk[7 + 2049] = 0x53;
}

static uint8_t port_b = 0xFF;

static void set_b(uint8_t val)
{
    port_b = val;
    poke(0xC002, val);
}

static void step_to(int from, int track)
{
    for (; from != track; from += from < track ? 1 : -1)
    {
        uint8_t dir = from < track ? 0x00 : C1P_PB_TO_TRACK0;
        set_b((uint8_t)((port_b & ~C1P_PB_TO_TRACK0) | dir));
        set_b(port_b & (uint8_t)~C1P_PB_STEP);
        set_b(port_b | C1P_PB_STEP);
        run_us(8000);
    }
}

static void head_down(void)
{
    set_b(port_b & (uint8_t)~C1P_PB_HEAD_UP);
    run_us(40000);
}

// SETSCT for sector 1: the index, then the track header.
static bool read_header(int track)
{
    uint8_t got[4];
    if (!sync_index(1000000))
        return false;
    for (int idx = 0; idx < 4; idx++)
        if (!disk_byte(&got[idx], 10000))
            return false;
    return got[0] == 0x43 && got[1] == 0x57 && got[2] == (uint8_t)(track / 10 * 16 + track % 10);
}

// OS-65D's sector search: bytes up to the next $76.
static bool find_mark(void)
{
    uint8_t val = 0;
    for (int tries = 0; tries < 80; tries++)
        if (!disk_byte(&val, 10000) || val == 0x76)
            return val == 0x76;
    return false;
}

// SETSCT: the header, then each earlier sector skipped without its trailer.
static bool seek_sector(int track, int sector)
{
    if (!read_header(track))
        return false;
    for (int prior = 1; prior < sector; prior++)
    {
        uint8_t num, pages, val;
        if (!find_mark() || !disk_byte(&num, 10000) || !disk_byte(&pages, 10000))
            return false;
        for (int idx = 0; idx < pages * 256; idx++)
            if (!disk_byte(&val, 10000))
                return false;
    }
    return true;
}

static bool sector_reads(int track, int sector, int pages, int salt)
{
    uint8_t num, count, val;
    if (!seek_sector(track, sector) || !find_mark() || !disk_byte(&num, 10000) ||
        !disk_byte(&count, 10000) || num != sector || count != pages)
        return false;
    for (int idx = 0; idx < pages * 256; idx++)
        if (!disk_byte(&val, 10000) || val != data_at(track, idx + sector, salt))
            return false;
    return true;
}

// DSKWRT: write on, 200 us, erase on, 800 us, the sector, then both off.
static void dskwrt(int track, int sector, int pages, int salt)
{
    run_us(800);
    set_b(port_b & (uint8_t)~C1P_PB_READ);
    run_us(200);
    set_b(port_b & (uint8_t)~0x02);
    run_us(800);
    disk_put(0x76);
    disk_put((uint8_t)sector);
    disk_put((uint8_t)pages);
    for (int idx = 0; idx < pages * 256; idx++)
        disk_put(data_at(track, idx + sector, salt));
    disk_put(0x47);
    disk_put(0x53);
    run_us(600 * pages);
    set_b(port_b | C1P_PB_READ);
    run_us(500);
    set_b(port_b | 0x02);
}

static bool image_track_is(uint8_t *img, int track, int salt)
{
    uint8_t want[C1P_TRACK_BYTES];
    packed_track(want, 0, salt);
    want[2] = (uint8_t)(track / 10 * 16 + track % 10);
    for (int idx = 0; idx < 2048; idx++)
        want[7 + idx] = data_at(track, idx + 1, salt);
    return memcmp(img + track * C1P_TRACK_BYTES, want, TRACK_LEN) == 0;
}

// The image holds the sector, its trailer intact, as OS-65D would find it.
static bool image_sector_is(uint8_t *img, int track, int sector, int pages, int salt)
{
    const uint8_t *trk = img + track * C1P_TRACK_BYTES;
    int pos = 4;
    for (int num = 1; num <= sector; num++)
    {
        while (pos < C1P_TRACK_BYTES && trk[pos] != 0x76)
            pos++;
        if (pos + 5 + trk[pos + 2] * 256 > C1P_TRACK_BYTES || trk[pos + 1] != num)
            return false;
        if (num == sector)
            break;
        pos += 3 + trk[pos + 2] * 256 + 2;
    }
    if (trk[pos + 2] != pages)
        return false;
    for (int idx = 0; idx < pages * 256; idx++)
        if (trk[pos + 3 + idx] != data_at(track, idx + sector, salt))
            return false;
    return trk[pos + 3 + pages * 256] == 0x47 && trk[pos + 4 + pages * 256] == 0x53;
}

static uint8_t *img_b;

static void start(uint8_t **img, int writable)
{
    bench_start(true);
    *img = bench_disk(0, 40, writable);
    img_b = bench_disk(1, 40, 1);
    for (int track = 0; track < 40; track++)
    {
        packed_track(*img, track, 0);
        packed_track(img_b, track, 5);
    }
    port_b = 0xFF;
    pia_setup();
    run_us(100000);
}

// OS-65D's select at $29C6 for drive A-D (0-3), then its ready line: true when it's ready.
static bool select_drive(int drive)
{
    poke(0xC000, drive & 1 ? 0x00 : C1P_PA_SELECT_A);
    port_b = drive & 2 ? 0xDF : 0xFF;
    poke(0xC002, port_b);
    uint8_t pins = peek(0xC000);
    return !(pins & (drive & 1 ? C1P_PA_NOT_READY_B : C1P_PA_NOT_READY_A));
}

// Drives A-D with a disk where `mask` has a bit, each with its own bytes.
static void start_four(uint8_t *imgs[4], unsigned mask)
{
    bench_start(true);
    for (int drive = 0; drive < 4; drive++)
    {
        imgs[drive] = NULL;
        if (!((mask >> drive) & 1))
            continue;
        imgs[drive] = bench_disk(drive, 40, drive != 3);
        for (int track = 0; track < 40; track++)
            packed_track(imgs[drive], track, 20 * drive);
    }
    port_b = 0xFF;
    pia_setup();
    poke(0xC001, 0x00);
    poke(0xC000, C1P_PA_SELECT_A);
    poke(0xC001, 0x04);
    run_us(100000);
}

static void test_four_drives(void)
{
    uint8_t *imgs[4];

    // The ready lines are the selected pair's, whichever drives hold a disk and
    // whichever was selected before.
    for (unsigned mask = 0; mask < 16; mask++)
    {
        start_four(imgs, mask);
        for (int from = 0; from < 4; from++)
            for (int drive = 0; drive < 4; drive++)
            {
                select_drive(from);
                run_us(100);
                CHECK_EQ(select_drive(drive), (mask >> drive) & 1);
                run_us(100);
                CHECK_EQ(!(peek(0xC000) & (drive & 1 ? C1P_PA_NOT_READY_B : C1P_PA_NOT_READY_A)),
                         (mask >> drive) & 1);
            }
    }

    // Four heads: each stays where its drive left it, over its own disk.
    static const int cyls[4] = {3, 9, 17, 30};
    start_four(imgs, 15);
    for (int drive = 0; drive < 4; drive++)
    {
        CHECK(select_drive(drive));
        run_us(100);
        CHECK_EQ(peek(0xC000) & C1P_PA_NOT_TRACK0, 0);
        step_to(0, cyls[drive]);
        CHECK(peek(0xC000) & C1P_PA_NOT_TRACK0);
    }
    for (int drive = 3; drive >= 0; drive--)
    {
        CHECK(select_drive(drive));
        run_us(100);
        CHECK_EQ(!(peek(0xC000) & C1P_PA_WRITABLE), drive == 3);
        head_down();
        CHECK(sector_reads(cyls[drive], 1, 8, 20 * drive));
    }

    // A write to C lands on C alone; D is write-protected.
    CHECK(select_drive(2));
    head_down();
    CHECK(seek_sector(17, 1));
    dskwrt(17, 1, 8, 99);
    CHECK(select_drive(3));
    head_down();
    CHECK(seek_sector(30, 1));
    dskwrt(30, 1, 8, 99);
    run_us(300000);
    CHECK(image_track_is(imgs[2], 17, 99));
    CHECK(image_track_is(imgs[3], 30, 60));
    for (int drive = 0; drive < 4; drive++)
        if (drive != 2)
            CHECK(image_track_is(imgs[drive], 17, 20 * drive));
}

int main(void)
{
    uint8_t *img;

    // The index: 5.5 ms low once every 200 ms.
    start(&img, 1);
    CHECK(wait_index(0, 1000000));
    uint32_t fell = now;
    CHECK(wait_index(1, 10000));
    uint32_t rose = now;
    CHECK(wait_index(0, 300000));
    CHECK((rose - fell) >= C1P_HOLE_US - 20 && (rose - fell) <= C1P_HOLE_US + 20);
    CHECK((now - fell) >= C1P_REV_US - 20 && (now - fell) <= C1P_REV_US + 20);

    // The transmitter keeps the ACIA's word: 8N1 sends 2500 bytes a turn, as the
    // floppy test's RPM check counts them; 8E1 2272.
    for (int word = 0; word < 2; word++)
    {
        poke(0xC010, 0x03);
        poke(0xC010, word ? 0x54 : 0x58);
        uint32_t sent = 0, began_at = now;
        while (now - began_at < C1P_REV_US)
        {
            disk_put(0);
            sent++;
        }
        CHECK(sent >= (word ? 2490u : 2262u) && sent <= (word ? 2510u : 2282u));
    }

    // A packed track reads back whole, one byte every 88 us.
    step_to(0, 3);
    head_down();
    uint32_t began = now;
    CHECK(sector_reads(3, 1, 8, 0));
    uint32_t took = now - began;
    CHECK(took > TRACK_LEN * C1P_FRAME_US && took < C1P_REV_US + TRACK_LEN * C1P_FRAME_US);

    // DSKWRT rewrites sector 1 some 20 frames after the header, yet the new sector
    // replaces the old one where it was, verifies, and reaches the image.
    CHECK(seek_sector(3, 1));
    dskwrt(3, 1, 8, 99);
    CHECK(sector_reads(3, 1, 8, 99));
    run_us(300000);
    CHECK(image_track_is(img, 3, 99));
    CHECK(image_track_is(img, 4, 0));

    // The track-0 utility writes from the index with nothing read: slot 0 on.
    step_to(3, 0);
    CHECK(sync_index(1000000));
    set_b(port_b & (uint8_t)~(C1P_PB_READ | 0x02));
    run_us(1000);
    disk_put(0x22);
    disk_put(0x00);
    disk_put(0x08);
    for (int idx = 0; idx < 2048; idx++)
        disk_put((uint8_t)(idx + 3));
    set_b(port_b | C1P_PB_READ | 0x02);
    run_us(300000);
    CHECK_EQ(img[0], 0x22);
    CHECK_EQ(img[3 + 2047], (uint8_t)(2047 + 3));

    // INITTK: the header 1 ms after the index, the gate held to the next index, so
    // the rest of the track is erased.
    step_to(0, 5);
    CHECK(sync_index(1000000));
    set_b(port_b & (uint8_t)~(C1P_PB_READ | 0x02));
    run_us(1000);
    disk_put(0x43);
    disk_put(0x57);
    disk_put(0x05);
    disk_put(0x58);
    CHECK(wait_index(0, 300000));
    set_b(port_b | C1P_PB_READ | 0x02);
    run_us(300000);
    uint8_t *trk5 = img + 5 * C1P_TRACK_BYTES;
    CHECK(trk5[0] == 0x43 && trk5[3] == 0x58);
    int left = 0;
    for (int idx = 4; idx < C1P_TRACK_BYTES; idx++)
        left += trk5[idx] != 0;
    CHECK_EQ(left, 0);

    // Sectors written after INIT go where the head is, trailers and gaps kept, and a
    // rewrite of the middle one lands on its own $76.
    for (int sector = 1; sector <= 3; sector++)
    {
        CHECK(seek_sector(5, sector));
        dskwrt(5, sector, 1, 40 + sector);
    }
    run_us(300000);
    for (int sector = 1; sector <= 3; sector++)
    {
        CHECK(image_sector_is(img, 5, sector, 1, 40 + sector));
        CHECK(sector_reads(5, sector, 1, 40 + sector));
    }
    CHECK(seek_sector(5, 2));
    dskwrt(5, 2, 1, 52);
    run_us(300000);
    CHECK(image_sector_is(img, 5, 1, 1, 41));
    CHECK(image_sector_is(img, 5, 2, 1, 52));
    CHECK(image_sector_is(img, 5, 3, 1, 43));
    CHECK(sector_reads(5, 3, 1, 43));

    // A write-protected disk: PA5 reads low and the write never lands.
    start(&img, 0);
    CHECK_EQ(peek(0xC000) & C1P_PA_WRITABLE, 0);
    step_to(0, 2);
    head_down();
    CHECK(seek_sector(2, 1));
    dskwrt(2, 1, 8, 77);
    run_us(300000);
    CHECK(image_track_is(img, 2, 0));
    CHECK(sector_reads(2, 1, 8, 0));

    // Drive B: PA6 an output and low; its own head position and its own disk.
    start(&img, 1);
    poke(0xC001, 0x00);
    poke(0xC000, C1P_PA_SELECT_A);
    poke(0xC001, 0x04);
    poke(0xC000, 0x00);
    CHECK_EQ(peek(0xC000) & (C1P_PA_NOT_READY_A | C1P_PA_NOT_READY_B), 0);
    head_down();
    CHECK(sector_reads(0, 1, 8, 5));
    step_to(0, 7);
    CHECK(sector_reads(7, 1, 8, 5));

    test_four_drives();

    fe_reset();
    return check_done("test_disk");
}
