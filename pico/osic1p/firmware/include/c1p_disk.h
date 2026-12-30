/* c1p_disk.h -- the Model 610's mini-floppy interface: the 6820 PIA at $C000 and
 * the 6850 ACIA at $C010, playing .65d tracks at the drive's bit rate.
 *
 * A revolution is 200 ms: the index hole, LEAD, then the track's bytes, one 88 us
 * frame each (8E1 at 125 kbit/s). The index stays off until the track under the
 * head is in the buffer, so a slow fetch only lengthens a wait the ROM and OS-65D
 * make anyway. A .65d packs its sectors, but OS-65D writes a sector about 20
 * frames after the last byte it read, so a sector rewrite lands on the sector it
 * replaces rather than where the time says (c1p_tx_slot).
 *
 * The bus side owns the registers and, once a track is loaded, its bytes; core0
 * (c1p_disk.c) loads tracks from the cache and writes dirty blocks back.
 */
#ifndef C1P_DISK_H
#define C1P_DISK_H

#include <stdbool.h>
#include <stdint.h>
#include <string.h>

#include "c1p_inline.h"
#include "fuji_tcache.h"

#define C1P_DRIVES      4 /* A-D: PB5 picks the pair, PA6 the drive in it */
#define C1P_TRACK_BYTES 2304 /* one .65d track */
#define C1P_BLOCK       256
#define C1P_BLOCKS      9
#define C1P_MAX_CYL     80

/* timing, microseconds */
#define C1P_FRAME_US 88     /* start, 8 data, even parity, stop: what the disk holds */
#define C1P_SHORT_US 80     /* the ACIA's 10-bit words: 7E1, 7O1, 8N1 */
#define C1P_SHORT_WORDS 0x2C /* their word-select codes, CR bits 4-2: 2, 3 and 5 */
#define C1P_REV_US   200000
#define C1P_HOLE_US  5496   /* 687 bits, osiemu's 5.5 ms hole */
#define C1P_LEAD_US  176    /* from the hole's end to slot 0, after the ROM's ACIA reset */
#define C1P_DATA_US  (C1P_HOLE_US + C1P_LEAD_US)
#define C1P_SLOTS    2208   /* frames before the next hole */

#define C1P_ANCHOR_SPAN 64  /* how far past the read cursor a rewrite looks for its $76 */
#define C1P_CHORE_BYTES 8

/* PIA port A, inputs active low */
#define C1P_PA_NOT_READY_A 0x01 /* the pair PB5 picks: A or C */
#define C1P_PA_NOT_TRACK0  0x02
#define C1P_PA_NOT_READY_B 0x10 /* B or D */
#define C1P_PA_WRITABLE    0x20
#define C1P_PA_SELECT_A    0x40 /* an output: 1 = drive A or C */
#define C1P_PA_NOT_INDEX   0x80
/* PIA port B, outputs */
#define C1P_PB_READ      0x01 /* 0 = write */
#define C1P_PB_TO_TRACK0 0x04
#define C1P_PB_STEP      0x08 /* steps on 1 -> 0 */
#define C1P_PB_PAIR_AB   0x20 /* 0 = drives C and D */
#define C1P_PB_HEAD_UP   0x80 /* 0 = loaded */
#define C1P_CR_DATA      0x04 /* 0 = the DDR */

/* ACIA */
#define C1P_ACIA_RDRF  0x01
#define C1P_ACIA_TDRE  0x02
#define C1P_ACIA_OVRN  0x20
#define C1P_ACIA_RESET 0x03

#define C1P_SECTOR_MARK 0x76

/* the registers' offsets in the $C0xx page */
#define C1P_REG_PIA  0x00 /* -0x03 */
#define C1P_REG_ACIA 0x10 /* -0x11 */

#define C1P_HEAD(gen, drive, cyl) (((uint32_t)(gen) << 10) | ((uint32_t)(drive) << 8) | (cyl))
#define C1P_HEAD_DRIVE(head)      ((uint8_t)(((head) >> 8) & 3))
#define C1P_HEAD_CYL(head)        ((uint8_t)((head) & 0xFF))
#define C1P_NO_HEAD               0xFFFFFFFFu

typedef struct {
    uint32_t start; /* when this revolution's hole began */
    uint32_t pos;   /* how far into it now is */
} c1p_rev_t;

/* A frame a read of RDR found, for that read's side effects. */
typedef struct {
    bool fresh;
    uint16_t slot;
    uint32_t done;
    uint32_t rev;
} c1p_frame_t;

typedef struct {
    /* ---- bus side ---- */
    uint8_t ora, ddra, cra, orb, ddrb, crb;
    uint8_t port_b; /* what the drives see: ORB, inputs pulled up */
    uint8_t cyl[C1P_DRIVES];
    uint32_t head_key; /* drive and cylinder */
    uint32_t head_gen;
    uint32_t head;     /* atomic: C1P_HEAD() of the track the bus side wants */
    uint8_t acia_cr;
    uint8_t rdr;
    uint32_t rx_after; /* frames done by then are taken */
    c1p_frame_t frame; /* the last RDR peek */
    uint16_t cursor;   /* the slot after the last frame read */
    uint32_t cursor_rev;
    uint8_t tx_frame_us; /* the transmitter's word, as CR sets it */
    bool tx_pending;   /* TDR full until tx_empty_at */
    bool tx_shifting;  /* a frame goes out until tx_free_at */
    uint32_t tx_empty_at, tx_free_at;
    bool burst;        /* frames are going onto the track */
    uint16_t burst_slot;
    uint32_t burst_rev;
    uint16_t anchor, anchor_scan, anchor_end;
    bool anchor_done, anchor_hit;
    uint16_t erase_pos, erase_end;

    /* ---- core0 to bus side ---- */
    uint32_t rev_start; /* atomic */
    uint32_t buf_head;  /* atomic: the head buf holds, or C1P_NO_HEAD */
    uint8_t present;    /* atomic: drives with a disk, or not yet probed */
    uint8_t wprot;      /* atomic: drives whose disk is write-protected */

    /* ---- bus side to core0 ---- */
    uint32_t dirty; /* atomic: blocks of buf written */

    uint8_t buf[C1P_TRACK_BYTES];

    /* ---- core0 ---- */
    bool loaded;
    uint8_t load_drive, load_cyl;
    bool load_ro; /* past the image's end: never written back */
} c1p_disk_t;

/* ---- bus side ---- */

C1P_INLINE c1p_rev_t c1p_rev(const c1p_disk_t *disk, uint32_t now)
{
    uint32_t start = __atomic_load_n(&disk->rev_start, __ATOMIC_ACQUIRE);
    int32_t pos = (int32_t)(now - start);
    while (pos < 0) // core0 moved on after `now` was read
    {
        start -= C1P_REV_US;
        pos += C1P_REV_US;
    }
    while (pos >= C1P_REV_US) // core0 is behind
    {
        start += C1P_REV_US;
        pos -= C1P_REV_US;
    }
    c1p_rev_t rev = {start, (uint32_t)pos};
    return rev;
}

C1P_INLINE uint8_t c1p_selected(const c1p_disk_t *disk)
{
    bool first = !(disk->ddra & C1P_PA_SELECT_A) || (disk->ora & C1P_PA_SELECT_A);
    return (uint8_t)((disk->port_b & C1P_PB_PAIR_AB ? 0 : 2) + (first ? 0 : 1));
}

/* The selected drive has a disk and its track is in buf. */
C1P_INLINE bool c1p_spinning(const c1p_disk_t *disk)
{
    uint32_t head = __atomic_load_n(&disk->head, __ATOMIC_ACQUIRE);
    uint8_t drive = C1P_HEAD_DRIVE(head);
    return (__atomic_load_n(&disk->present, __ATOMIC_ACQUIRE) & (1u << drive)) &&
           __atomic_load_n(&disk->buf_head, __ATOMIC_ACQUIRE) == head;
}

/* Frames reach the ACIA: the head down on a spinning disk, and not writing. */
C1P_INLINE bool c1p_reading(const c1p_disk_t *disk)
{
    return !(disk->port_b & C1P_PB_HEAD_UP) && (disk->port_b & C1P_PB_READ) &&
           c1p_spinning(disk);
}

C1P_INLINE bool c1p_writing(const c1p_disk_t *disk)
{
    uint8_t drive = c1p_selected(disk);
    return !(disk->port_b & (C1P_PB_HEAD_UP | C1P_PB_READ)) && c1p_spinning(disk) &&
           !(__atomic_load_n(&disk->wprot, __ATOMIC_ACQUIRE) & (1u << drive));
}

/* The newest frame finished by now. */
C1P_INLINE c1p_frame_t c1p_last_frame(const c1p_disk_t *disk, uint32_t now)
{
    c1p_rev_t rev = c1p_rev(disk, now);
    c1p_frame_t frame;
    if (rev.pos < C1P_DATA_US + C1P_FRAME_US)
    {
        frame.slot = C1P_SLOTS - 1;
        frame.rev = rev.start - C1P_REV_US;
    }
    else
    {
        uint32_t slot = (rev.pos - C1P_DATA_US) / C1P_FRAME_US - 1;
        frame.slot = (uint16_t)(slot < C1P_SLOTS ? slot : C1P_SLOTS - 1);
        frame.rev = rev.start;
    }
    frame.done = frame.rev + C1P_DATA_US + (uint32_t)(frame.slot + 1) * C1P_FRAME_US;
    frame.fresh = (int32_t)(frame.done - disk->rx_after) > 0;
    return frame;
}

C1P_INLINE uint8_t c1p_port_a(const c1p_disk_t *disk, uint32_t now)
{
    uint8_t present = __atomic_load_n(&disk->present, __ATOMIC_ACQUIRE);
    uint8_t wprot = __atomic_load_n(&disk->wprot, __ATOMIC_ACQUIRE);
    uint8_t drive = c1p_selected(disk);
    uint8_t pins = C1P_PA_SELECT_A;
    if (!(disk->port_b & C1P_PB_PAIR_AB)) // the ready lines are the selected pair's
        present >>= 2;
    if (!(present & 1))
        pins |= C1P_PA_NOT_READY_A;
    if (!(present & 2))
        pins |= C1P_PA_NOT_READY_B;
    if (disk->cyl[drive] != 0)
        pins |= C1P_PA_NOT_TRACK0;
    if (!(wprot & (1u << drive)))
        pins |= C1P_PA_WRITABLE;
    if (!c1p_spinning(disk) || c1p_rev(disk, now).pos >= C1P_HOLE_US)
        pins |= C1P_PA_NOT_INDEX;
    return (uint8_t)((pins & ~disk->ddra) | (disk->ora & disk->ddra));
}

C1P_INLINE uint8_t c1p_acia_status(c1p_disk_t *disk, uint32_t now)
{
    uint8_t status = 0;
    if (!disk->tx_pending || (int32_t)(now - disk->tx_empty_at) >= 0)
        status |= C1P_ACIA_TDRE;
    if ((disk->acia_cr & C1P_ACIA_RESET) == C1P_ACIA_RESET || !c1p_reading(disk))
        return status;
    c1p_frame_t frame = c1p_last_frame(disk, now);
    if (frame.fresh)
    {
        status |= C1P_ACIA_RDRF;
        if (frame.done - disk->rx_after > 2 * C1P_FRAME_US)
            status |= C1P_ACIA_OVRN;
    }
    return status;
}

/* True when the card answers a read of $C0xx register `reg`; *val is what it drives. */
C1P_INLINE bool c1p_disk_peek(c1p_disk_t *disk, uint8_t reg, uint32_t now, uint8_t *val)
{
    switch (reg)
    {
    case C1P_REG_PIA + 0:
        *val = (disk->cra & C1P_CR_DATA) ? c1p_port_a(disk, now) : disk->ddra;
        return true;
    case C1P_REG_PIA + 1:
        *val = disk->cra;
        return true;
    case C1P_REG_PIA + 2:
        *val = (disk->crb & C1P_CR_DATA) ? (uint8_t)(disk->orb & disk->ddrb) : disk->ddrb;
        return true;
    case C1P_REG_PIA + 3:
        *val = disk->crb;
        return true;
    case C1P_REG_ACIA + 0:
        *val = c1p_acia_status(disk, now);
        return true;
    case C1P_REG_ACIA + 1:
        disk->frame = c1p_last_frame(disk, now);
        disk->frame.fresh = disk->frame.fresh && c1p_reading(disk);
        *val = disk->frame.fresh ? disk->buf[disk->frame.slot] : disk->rdr;
        return true;
    default:
        return false;
    }
}

C1P_INLINE void c1p_disk_after_read(c1p_disk_t *disk, uint8_t reg)
{
    if (reg != C1P_REG_ACIA + 1 || !disk->frame.fresh)
        return;
    disk->rdr = disk->buf[disk->frame.slot];
    disk->rx_after = disk->frame.done;
    disk->cursor = (uint16_t)(disk->frame.slot + 1);
    disk->cursor_rev = disk->frame.rev;
    disk->frame.fresh = false;
}

/* A new drive or cylinder: core0 loads its track, and the bus waits for it. */
C1P_INLINE void c1p_publish_head(c1p_disk_t *disk)
{
    uint8_t drive = c1p_selected(disk);
    uint8_t cyl = disk->cyl[drive];
    uint32_t key = ((uint32_t)drive << 8) | cyl;
    if (key == disk->head_key)
        return;
    disk->head_key = key;
    disk->head_gen++;
    disk->burst = false;
    __atomic_store_n(&disk->head, C1P_HEAD(disk->head_gen, drive, cyl), __ATOMIC_RELEASE);
}

/* The write gate closed: a gate held past the index erased the rest of the track. */
C1P_INLINE void c1p_gate_closed(c1p_disk_t *disk, uint32_t now)
{
    if (disk->burst && c1p_rev(disk, now).start != disk->burst_rev)
    {
        disk->erase_pos = (uint16_t)(disk->burst_slot + 1);
        disk->erase_end = C1P_TRACK_BYTES;
    }
    disk->burst = false;
}

/* The write gate opened: find the $76 a sector rewrite will want, by chores. */
C1P_INLINE void c1p_gate_opened(c1p_disk_t *disk)
{
    disk->anchor = disk->cursor;
    disk->anchor_scan = disk->cursor;
    disk->anchor_end = (uint16_t)(disk->cursor + C1P_ANCHOR_SPAN < C1P_TRACK_BYTES
                                      ? disk->cursor + C1P_ANCHOR_SPAN
                                      : C1P_TRACK_BYTES);
    disk->anchor_done = false;
    disk->anchor_hit = false;
}

C1P_INLINE void c1p_port_b_changed(c1p_disk_t *disk, uint8_t before, uint32_t now)
{
    uint8_t after = disk->port_b;
    uint8_t drive = c1p_selected(disk);
    // A drive selected by the same write takes no step: a set-up that makes port B
    // outputs before it writes ORB pulls every line low at once.
    if ((before & C1P_PB_STEP) && !(after & C1P_PB_STEP) &&
        !((before ^ after) & C1P_PB_PAIR_AB))
    {
        if (after & C1P_PB_TO_TRACK0)
        {
            if (disk->cyl[drive] > 0)
                disk->cyl[drive]--;
        }
        else if (disk->cyl[drive] < C1P_MAX_CYL - 1)
            disk->cyl[drive]++;
    }
    if ((before & C1P_PB_READ) && !(after & C1P_PB_READ))
        c1p_gate_opened(disk);
    else if (!(before & C1P_PB_READ) && (after & C1P_PB_READ))
        c1p_gate_closed(disk, now);
    c1p_publish_head(disk);
}

C1P_INLINE void c1p_anchor_step(c1p_disk_t *disk)
{
    if (disk->anchor_scan >= disk->anchor_end)
        disk->anchor_done = true;
    else if (disk->buf[disk->anchor_scan] == C1P_SECTOR_MARK)
    {
        disk->anchor = disk->anchor_scan;
        disk->anchor_done = true;
        disk->anchor_hit = true;
    }
    else
        disk->anchor_scan++;
}

/* Where a frame going out at `pos` into the revolution lands: after the last one of
 * this burst; else at the index when nothing was read since it (a whole track); else
 * on the $76 a sector rewrite replaces; else where the head is, as on a disk. */
C1P_INLINE uint16_t c1p_tx_slot(c1p_disk_t *disk, uint8_t val, c1p_rev_t rev)
{
    if (disk->burst)
        return (uint16_t)(disk->burst_slot + 1);
    if (disk->cursor_rev != rev.start)
        return 0;
    if (val != C1P_SECTOR_MARK)
        return disk->cursor;
    while (!disk->anchor_done) // the chores normally finished this long ago
        c1p_anchor_step(disk);
    if (disk->anchor_hit)
        return disk->anchor;
    uint32_t timed = rev.pos >= C1P_DATA_US ? (rev.pos - C1P_DATA_US) / C1P_FRAME_US : 0;
    return (uint16_t)(timed > disk->cursor ? timed : disk->cursor);
}

C1P_INLINE void c1p_tdr_write(c1p_disk_t *disk, uint8_t val, uint32_t now)
{
    uint32_t start = (disk->tx_shifting && (int32_t)(disk->tx_free_at - now) > 0) ? disk->tx_free_at
                                                                                   : now;
    disk->tx_free_at = start + disk->tx_frame_us;
    disk->tx_empty_at = start;
    disk->tx_shifting = true;
    disk->tx_pending = true;
    if (!c1p_writing(disk))
        return;
    c1p_rev_t rev = c1p_rev(disk, start);
    uint16_t slot = c1p_tx_slot(disk, val, rev);
    if (!disk->burst)
        disk->burst_rev = rev.start;
    disk->burst = true;
    if (slot >= C1P_TRACK_BYTES)
        return;
    disk->burst_slot = slot;
    disk->buf[slot] = val;
    __atomic_fetch_or(&disk->dirty, 1u << (slot / C1P_BLOCK), __ATOMIC_RELEASE);
}

C1P_INLINE void c1p_disk_write(c1p_disk_t *disk, uint8_t reg, uint8_t val, uint32_t now)
{
    uint8_t before = disk->port_b;
    switch (reg)
    {
    case C1P_REG_PIA + 0:
        if (disk->cra & C1P_CR_DATA)
            disk->ora = val;
        else
            disk->ddra = val;
        c1p_publish_head(disk);
        break;
    case C1P_REG_PIA + 1:
        disk->cra = val & 0x3F;
        break;
    case C1P_REG_PIA + 2:
        if (disk->crb & C1P_CR_DATA)
            disk->orb = val;
        else
            disk->ddrb = val;
        disk->port_b = (uint8_t)(disk->orb | ~disk->ddrb);
        c1p_port_b_changed(disk, before, now);
        break;
    case C1P_REG_PIA + 3:
        disk->crb = val & 0x3F;
        break;
    case C1P_REG_ACIA + 0:
        if ((val & C1P_ACIA_RESET) == C1P_ACIA_RESET)
        {
            disk->rx_after = now + C1P_FRAME_US - 1; // only frames that start after it
            disk->tx_pending = false;
            disk->tx_shifting = false;
        }
        disk->acia_cr = val;
        disk->tx_frame_us = (C1P_SHORT_WORDS >> ((val >> 2) & 7)) & 1 ? C1P_SHORT_US : C1P_FRAME_US;
        break;
    case C1P_REG_ACIA + 1:
        c1p_tdr_write(disk, val, now);
        break;
    default:
        break;
    }
}

/* Between cycles, a few bytes at a time: the transmitter's time, the anchor scan
 * and an erase to the index. */
C1P_INLINE void c1p_disk_chore(c1p_disk_t *disk, uint32_t now)
{
    if (disk->tx_pending && (int32_t)(now - disk->tx_empty_at) >= 0)
        disk->tx_pending = false;
    if (disk->tx_shifting && (int32_t)(now - disk->tx_free_at) >= 0)
        disk->tx_shifting = false;
    if ((int32_t)(now - disk->rx_after) > (1 << 30)) // keep the comparison in range
        disk->rx_after = now - (1 << 29);
    for (int idx = 0; idx < C1P_CHORE_BYTES && !disk->anchor_done; idx++)
        c1p_anchor_step(disk);
    if (disk->erase_pos < disk->erase_end)
    {
        uint16_t end = disk->erase_pos + C1P_CHORE_BYTES < disk->erase_end
                           ? (uint16_t)(disk->erase_pos + C1P_CHORE_BYTES)
                           : disk->erase_end;
        if (c1p_spinning(disk))
        {
            volatile uint8_t *track = disk->buf; // a loop, not a memset() call, on core1
            for (uint16_t pos = disk->erase_pos; pos < end; pos++)
                track[pos] = 0;
            __atomic_fetch_or(&disk->dirty, (1u << (disk->erase_pos / C1P_BLOCK)) |
                                                (1u << ((end - 1) / C1P_BLOCK)),
                              __ATOMIC_RELEASE);
            disk->erase_pos = end;
        }
        else
            disk->erase_pos = disk->erase_end; // the head moved on: nothing to erase
    }
}

/* RESET: the PIA's registers clear, so the head lifts and drive A is selected. */
C1P_INLINE void c1p_disk_reset(c1p_disk_t *disk, uint32_t now)
{
    uint8_t before = disk->port_b;
    disk->ora = disk->ddra = disk->cra = 0;
    disk->orb = disk->ddrb = disk->crb = 0;
    disk->port_b = 0xFF;
    c1p_port_b_changed(disk, before, now);
}

/* ---- core0 ---- */

void c1p_disk_init(c1p_disk_t *disk, uint32_t now);
/* Writes dirty blocks back, loads the track under the head, and runs the clock. */
void c1p_disk_service(c1p_disk_t *disk, fuji_tcache_t *cache, uint32_t now);

#endif /* C1P_DISK_H */
