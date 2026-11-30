// See c1p_disk.h. core0 owns the track cache; the bus side owns buf once a track
// is in it, and says which blocks it wrote.
#include "c1p_disk.h"

#define LOAD(ptr)       __atomic_load_n(ptr, __ATOMIC_ACQUIRE)
#define STORE(ptr, val) __atomic_store_n(ptr, val, __ATOMIC_RELEASE)

void c1p_disk_init(c1p_disk_t *disk, uint32_t now)
{
    memset(disk, 0, sizeof(*disk));
    disk->rev_start = now;
    disk->buf_head = C1P_NO_HEAD;
    disk->head_key = 0xFFFFFFFFu;
    disk->rx_after = now;
    disk->anchor_done = true;
    disk->tx_frame_us = C1P_FRAME_US;
    c1p_disk_reset(disk, now);
}

static int track_slot(fuji_tcache_t *cache, uint8_t drive, uint8_t cyl)
{
    int slot = fuji_tcache_find(cache, drive, cyl);
    if (slot < 0)
        slot = fuji_tcache_claim(cache, drive, cyl);
    return slot;
}

// The blocks the bus side wrote go into the cache, which writes them back.
static void store_dirty(c1p_disk_t *disk, fuji_tcache_t *cache)
{
    uint32_t dirty = __atomic_exchange_n(&disk->dirty, 0, __ATOMIC_ACQ_REL);
    if (!dirty || !disk->loaded || disk->load_ro)
        return;
    int slot = track_slot(cache, disk->load_drive, disk->load_cyl);
    if (slot < 0)
    {
        __atomic_fetch_or(&disk->dirty, dirty, __ATOMIC_RELEASE); // try again next time
        return;
    }
    for (uint8_t block = 0; block < C1P_BLOCKS; block++)
        if (dirty & (1u << block))
            fuji_tcache_store(cache, slot, block, disk->buf + block * C1P_BLOCK);
}

// The track under the head into buf, once the cache has all of it.
static void load_track(c1p_disk_t *disk, fuji_tcache_t *cache, uint32_t head)
{
    uint8_t drive = C1P_HEAD_DRIVE(head);
    uint8_t cyl = C1P_HEAD_CYL(head);
    if (drive >= C1P_DRIVES || fuji_tcache_geo(cache, drive) != FUJI_TC_GEO_OK)
        return;
    uint16_t tracks = cache->drv[drive].tracks;
    if (cyl >= tracks)
    {
        memset(disk->buf, 0, sizeof(disk->buf));
        disk->load_ro = true;
    }
    else
    {
        int slot = track_slot(cache, drive, cyl);
        if (slot < 0)
            return;
        fuji_tcache_touch(cache, slot);
        fuji_tcache_want(cache, slot, fuji_tcache_full_mask(C1P_BLOCKS));
        if (fuji_tcache_valid(cache, slot) != fuji_tcache_full_mask(C1P_BLOCKS))
            return;
        memcpy(disk->buf, cache->slot[slot].data, sizeof(disk->buf));
        disk->load_ro = false;
        if (cyl + 1 < tracks && fuji_tcache_find(cache, drive, (uint16_t)(cyl + 1)) < 0)
            fuji_tcache_claim(cache, drive, (uint16_t)(cyl + 1)); // the next track up
    }
    disk->loaded = true;
    disk->load_drive = drive;
    disk->load_cyl = cyl;
    STORE(&disk->buf_head, head);
}

void c1p_disk_service(c1p_disk_t *disk, fuji_tcache_t *cache, uint32_t now)
{
    uint32_t start = disk->rev_start;
    while (now - start >= C1P_REV_US)
        start += C1P_REV_US;
    STORE(&disk->rev_start, start);

    // Written blocks go to their track before a new mount can drop it.
    store_dirty(disk, cache);
    if (fuji_tcache_sync(cache))
    {
        disk->loaded = false;
        STORE(&disk->buf_head, C1P_NO_HEAD);
    }

    uint8_t present = 0, wprot = 0;
    for (uint8_t drive = 0; drive < C1P_DRIVES; drive++)
    {
        if (fuji_tcache_geo(cache, drive) != FUJI_TC_GEO_NONE)
            present |= (uint8_t)(1u << drive);
        if (fuji_tcache_write_protected(cache, drive))
            wprot |= (uint8_t)(1u << drive);
    }
    STORE(&disk->present, present);
    STORE(&disk->wprot, wprot);

    uint32_t head = LOAD(&disk->head);
    if (head == LOAD(&disk->buf_head))
    {
        int slot = fuji_tcache_find(cache, disk->load_drive, disk->load_cyl);
        if (slot >= 0)
            fuji_tcache_touch(cache, slot); // keep it from being the one reused
        return;
    }
    // The head moved, so the bus side has stopped writing: what it wrote last goes
    // to the old track before buf is reused.
    store_dirty(disk, cache);
    disk->loaded = false;
    load_track(disk, cache, head);
}
